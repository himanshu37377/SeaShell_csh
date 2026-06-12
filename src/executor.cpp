#include "executor.h"
#include "builtins.h"
#include "job_control.h"
#include "signals.h"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// FileDescriptor RAII
// ---------------------------------------------------------------------------

void FileDescriptor::reset() noexcept {
    if (fd_ >= 0) {
        close(fd_);
        fd_ = -1;
    }
}

// ---------------------------------------------------------------------------
// Executor
// ---------------------------------------------------------------------------

Executor::Executor(JobControl& jc, Builtins& builtins)
    : jc_(jc), builtins_(builtins) {
    state_.shell_pid = getpid();
}

// ---------------------------------------------------------------------------
// execute — process CommandList with &&/||/; logic
// ---------------------------------------------------------------------------

int Executor::execute(const CommandList& list) {
    int last = 0;

    // prev_connector is the logical operator that PRECEDES the current statement
    // and thus controls whether we run it.
    // connector stored in a Statement connects it to the NEXT statement.
    auto prev = Statement::Connector::NONE;

    for (const auto& stmt : list) {
        bool should_run = true;

        // AND (&&): run this pipeline only when the previous one SUCCEEDED.
        if (prev == Statement::Connector::AND && last != 0) should_run = false;

        // OR (||): run this pipeline only when the previous one FAILED.
        if (prev == Statement::Connector::OR  && last == 0) should_run = false;

        if (should_run) {
            last = executePipeline(stmt.pipeline);
            state_.last_exit = last;
            jc_.setLastStatus(last);
        }

        // Carry this statement's connector forward as the gate for the next one.
        prev = stmt.connector;
    }

    return last;
}

// ---------------------------------------------------------------------------
// Utility: build display string for the job table / notifications
// ---------------------------------------------------------------------------

std::string Executor::pipelineStr(const Pipeline& pl) {
    std::string s;
    for (size_t i = 0; i < pl.commands.size(); ++i) {
        if (i) s += " | ";
        for (size_t j = 0; j < pl.commands[i].argv.size(); ++j) {
            if (j) s += ' ';
            s += pl.commands[i].argv[j];
        }
    }
    if (pl.background) s += " &";
    return s;
}

// ---------------------------------------------------------------------------
// Utility: null-terminated argv for execvp
// ---------------------------------------------------------------------------

std::vector<char*> Executor::toArgv(const std::vector<std::string>& words) {
    std::vector<char*> argv;
    argv.reserve(words.size() + 1);
    for (const auto& w : words)
        argv.push_back(const_cast<char*>(w.c_str()));
    argv.push_back(nullptr);
    return argv;
}

// ---------------------------------------------------------------------------
// Redirect helpers
// ---------------------------------------------------------------------------

void Executor::setupRedirectsInChild(const Command& cmd) {
    auto open_or_die = [](const char* path, int flags, mode_t mode = 0644) -> int {
        int fd = open(path, flags, mode);
        if (fd < 0) {
            fprintf(stderr, "csh: %s: %s\n", path, strerror(errno));
            _exit(1);
        }
        return fd;
    };

    if (!cmd.stdin_file.empty()) {
        int fd = open_or_die(cmd.stdin_file.c_str(), O_RDONLY);
        if (dup2(fd, STDIN_FILENO) < 0) { perror("csh: dup2"); _exit(1); }
        close(fd);
    }

    if (!cmd.stdout_file.empty()) {
        int flags = O_WRONLY | O_CREAT | (cmd.append_stdout ? O_APPEND : O_TRUNC);
        int fd = open_or_die(cmd.stdout_file.c_str(), flags);
        if (dup2(fd, STDOUT_FILENO) < 0) { perror("csh: dup2"); _exit(1); }
        close(fd);
    }

    if (!cmd.stderr_file.empty()) {
        int fd = open_or_die(cmd.stderr_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC);
        if (dup2(fd, STDERR_FILENO) < 0) { perror("csh: dup2"); _exit(1); }
        close(fd);
    }

    // 2>&1 must come after stdout is fully set up.
    if (cmd.stderr_to_stdout) {
        if (dup2(STDOUT_FILENO, STDERR_FILENO) < 0) {
            perror("csh: dup2");
            _exit(1);
        }
    }
}

// Save current fds, apply redirections; return false on any open() failure.
bool Executor::applyRedirects(const Command& cmd,
                               int& saved_in, int& saved_out, int& saved_err) {
    saved_in = saved_out = saved_err = -1;

    auto do_redirect = [&](int target_fd, const char* path, int flags,
                            int& saved) -> bool {
        saved = dup(target_fd);
        int fd = open(path, flags, 0644);
        if (fd < 0) {
            fprintf(stderr, "csh: %s: %s\n", path, strerror(errno));
            return false;
        }
        dup2(fd, target_fd);
        close(fd);
        return true;
    };

    if (!cmd.stdin_file.empty()) {
        if (!do_redirect(STDIN_FILENO, cmd.stdin_file.c_str(), O_RDONLY, saved_in))
            return false;
    }
    if (!cmd.stdout_file.empty()) {
        int flags = O_WRONLY | O_CREAT | (cmd.append_stdout ? O_APPEND : O_TRUNC);
        if (!do_redirect(STDOUT_FILENO, cmd.stdout_file.c_str(), flags, saved_out))
            return false;
    }
    if (!cmd.stderr_file.empty()) {
        if (!do_redirect(STDERR_FILENO, cmd.stderr_file.c_str(),
                         O_WRONLY | O_CREAT | O_TRUNC, saved_err))
            return false;
    }
    if (cmd.stderr_to_stdout) {
        saved_err = dup(STDERR_FILENO);
        dup2(STDOUT_FILENO, STDERR_FILENO);
    }
    return true;
}

void Executor::restoreRedirects(int saved_in, int saved_out, int saved_err) {
    if (saved_in  >= 0) { dup2(saved_in,  STDIN_FILENO);  close(saved_in);  }
    if (saved_out >= 0) { dup2(saved_out, STDOUT_FILENO); close(saved_out); }
    if (saved_err >= 0) { dup2(saved_err, STDERR_FILENO); close(saved_err); }
}

// ---------------------------------------------------------------------------
// Execute a builtin in the parent with temporary redirections.
// ---------------------------------------------------------------------------

int Executor::executeBuiltinWithRedirects(const Command& cmd) {
    int saved_in = -1, saved_out = -1, saved_err = -1;
    bool ok = applyRedirects(cmd, saved_in, saved_out, saved_err);
    int ret = 1;
    try {
        ret = ok ? builtins_.execute(cmd) : 1;
    } catch (...) {
        // Restore fds before re-throwing (e.g. ExitException from "exit > /dev/null").
        restoreRedirects(saved_in, saved_out, saved_err);
        throw;
    }
    restoreRedirects(saved_in, saved_out, saved_err);
    return ret;
}

// ---------------------------------------------------------------------------
// Core: execute a single pipeline
// ---------------------------------------------------------------------------

int Executor::executePipeline(const Pipeline& pl_raw) {
    // Expand variables / tildes / globs in every command's argv.
    Pipeline pl = pl_raw;
    for (auto& cmd : pl.commands) {
        if (!cmd.argv.empty()) {
            cmd.argv = expandWords(cmd.argv, state_);
        }
    }

    if (pl.commands.empty()) return 0;

    // Lone builtin with no piping: run in the parent process.
    if (pl.commands.size() == 1 && !pl.background) {
        const Command& cmd = pl.commands[0];
        if (!cmd.argv.empty() && builtins_.isBuiltin(cmd.argv[0])) {
            return executeBuiltinWithRedirects(cmd);
        }
    }

    size_t n = pl.commands.size();

    // -----------------------------------------------------------------------
    // Create n-1 pipes.
    // Each pipe[i] connects commands[i].stdout → commands[i+1].stdin.
    //
    //   cmd0 --w0--> [pipe0] --r0--> cmd1 --w1--> [pipe1] --r1--> cmd2
    // -----------------------------------------------------------------------
    std::vector<std::array<int,2>> pipes(n - 1);
    size_t pipes_created = 0;
    for (size_t i = 0; i < n - 1; ++i) {
        if (pipe(pipes[i].data()) < 0) {
            perror("csh: pipe");
            // Close only the pipes we actually opened — pipes[i+1..] are uninitialised.
            for (size_t j = 0; j < pipes_created; ++j) {
                close(pipes[j][0]);
                close(pipes[j][1]);
            }
            return 1;
        }
        ++pipes_created;
    }

    pid_t              pgid = 0;
    std::vector<pid_t> pids;
    pids.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        const Command& cmd = pl.commands[i];

        pid_t pid = fork();
        if (pid < 0) {
            perror("csh: fork");
            // Close remaining pipes before returning.
            for (auto& p : pipes) { close(p[0]); close(p[1]); }
            return 1;
        }

        if (pid == 0) {
            // ----------------------------------------------------------------
            // Child process
            // ----------------------------------------------------------------
            SignalHandler::setupChild();

            // Every pipeline gets its own process group.
            // First child becomes the pg leader; subsequent children join.
            pid_t my_pgid = (pgid == 0) ? getpid() : pgid;
            setpgid(0, my_pgid);

            // Connect to previous pipe's read end (stdin) if no file redirect.
            if (i > 0 && cmd.stdin_file.empty()) {
                if (dup2(pipes[i-1][0], STDIN_FILENO) < 0) {
                    perror("csh: dup2 stdin");
                    _exit(1);
                }
            }

            // Connect to next pipe's write end (stdout) if no file redirect.
            if (i < n - 1 && cmd.stdout_file.empty()) {
                if (dup2(pipes[i][1], STDOUT_FILENO) < 0) {
                    perror("csh: dup2 stdout");
                    _exit(1);
                }
            }

            // Close ALL pipe fds — we've already dup'd what we need.
            // Failing to do this causes readers to hang waiting for EOF.
            for (auto& p : pipes) { close(p[0]); close(p[1]); }

            // Apply any explicit file redirections (overrides pipe connections).
            setupRedirectsInChild(cmd);

            // If this command is a builtin running inside a pipeline subshell:
            if (!cmd.argv.empty() && builtins_.isBuiltin(cmd.argv[0])) {
                int bret = 0;
                try { bret = builtins_.execute(cmd); }
                catch (const ExitException& ex) { _exit(ex.code()); }
                _exit(bret);
            }

            // External command
            if (cmd.argv.empty()) _exit(0);
            auto argv_c = toArgv(cmd.argv);
            execvp(argv_c[0], argv_c.data());
            // execvp only returns on failure; save errno before fprintf can clobber it.
            int exec_errno = errno;
            fprintf(stderr, "csh: %s: %s\n", cmd.argv[0].c_str(), strerror(exec_errno));
            _exit(exec_errno == ENOENT ? 127 : 126);
        }

        // --------------------------------------------------------------------
        // Parent: set the process group (mirrors what child does to avoid race).
        // --------------------------------------------------------------------
        if (pgid == 0) pgid = pid;
        setpgid(pid, pgid); // EPERM if child beat us here — that's fine
        pids.push_back(pid);
    }

    // Close ALL pipe fds in the parent.
    // If we skip this, write-ends remain open → readers never get EOF.
    for (auto& p : pipes) { close(p[0]); close(p[1]); }

    if (pl.background) {
        std::string cmd_str = pipelineStr(pl);
        int jid = jc_.addJob(pgid, cmd_str, pids, true);
        fprintf(stderr, "[%d] %d\n", jid, pgid);
        state_.last_bg_pid = pgid;
        return 0;
    }

    // Foreground: hand over the terminal and wait.
    int ret = jc_.waitForeground(pgid, pids, pipelineStr(pl));
    state_.last_exit = ret;
    return ret;
}
