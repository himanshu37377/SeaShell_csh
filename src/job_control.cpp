#include "job_control.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

JobControl::JobControl() = default;

void JobControl::init() {
    terminal_fd_ = STDIN_FILENO;

    // If we're not already the foreground process group, wait until we are.
    // This handles the case where the shell is launched from a pipeline itself.
    while (tcgetpgrp(terminal_fd_) != getpgrp()) {
        kill(-getpgrp(), SIGTTIN);
    }

    shell_pgid_ = getpid();

    // Put the shell in its own process group.
    // EPERM means we're already a pg leader — that's fine.
    if (setpgid(0, 0) < 0 && errno != EPERM) {
        perror("csh: setpgid");
        // Non-fatal: continue without terminal control.
    } else {
        shell_pgid_ = getpid();
    }

    if (tcsetpgrp(terminal_fd_, shell_pgid_) < 0) {
        // Running without a real terminal (e.g., redirected stdin) is OK.
    }

    tcgetattr(terminal_fd_, &shell_tmodes_);
}

// ---------------------------------------------------------------------------
// Terminal ownership transfer
// ---------------------------------------------------------------------------

void JobControl::giveTerminal(pid_t pgid) {
    // Ignore SIGTTOU so we can call tcsetpgrp from a background process context.
    // (The shell is ignoring it globally, but be explicit here.)
    if (tcsetpgrp(terminal_fd_, pgid) < 0 && errno != ENOTTY) {
        // ENOTTY: not a real terminal — silently ignore
    }
}

void JobControl::takeTerminal() {
    // Restore shell's own terminal settings that the child may have changed.
    if (tcsetpgrp(terminal_fd_, shell_pgid_) < 0 && errno != ENOTTY) {
        // ignore
    }
    tcsetattr(terminal_fd_, TCSADRAIN, &shell_tmodes_);
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

Job* JobControl::findByPgid(pid_t pgid) {
    for (auto& [id, job] : jobs_) {
        if (job.pgid == pgid) return &job;
    }
    return nullptr;
}

Job* JobControl::findById(int id) {
    auto it = jobs_.find(id);
    return (it != jobs_.end()) ? &it->second : nullptr;
}

// ---------------------------------------------------------------------------
// Adding jobs
// ---------------------------------------------------------------------------

int JobControl::addJob(pid_t pgid, const std::string& cmd,
                       std::vector<pid_t> pids, bool /*background*/) {
    int jid = next_job_id_++;
    Job job;
    job.id          = jid;
    job.pgid        = pgid;
    job.command_str = cmd;
    job.status      = Job::Status::RUNNING;
    job.pids        = std::move(pids);
    jobs_.emplace(jid, std::move(job));
    return jid;
}

// ---------------------------------------------------------------------------
// Core wait loop shared by waitForeground, foreground, and bg-resume-wait
// ---------------------------------------------------------------------------

void JobControl::waitForPgid(pid_t pgid, const std::vector<pid_t>& pids,
                              int& exit_code_out, bool& stopped_out) {
    int      remaining = static_cast<int>(pids.size());
    pid_t    last_pid  = pids.empty() ? -1 : pids.back();
    int      status    = 0;
    stopped_out   = false;
    exit_code_out = 0;

    while (remaining > 0) {
        pid_t waited = waitpid(-pgid, &status, WUNTRACED | WCONTINUED);
        if (waited < 0) {
            if (errno == EINTR) continue; // signal interrupted us — retry
            if (errno == ECHILD) break;   // all children already reaped
            perror("csh: waitpid");
            break;
        }
        if (waited == 0) break;

        if (WIFSTOPPED(status)) {
            stopped_out = true;
            // All processes in the pgroup are now stopped; stop looping.
            break;
        }
        if (WIFCONTINUED(status)) {
            // Ignore — we only see this if someone sent SIGCONT externally.
            continue;
        }
        if (WIFEXITED(status) || WIFSIGNALED(status)) {
            --remaining;
            // The exit code of the pipeline is the rightmost process.
            if (waited == last_pid) {
                if (WIFEXITED(status))
                    exit_code_out = WEXITSTATUS(status);
                else
                    exit_code_out = 128 + WTERMSIG(status);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Foreground wait
// ---------------------------------------------------------------------------

int JobControl::waitForeground(pid_t pgid, const std::vector<pid_t>& pids,
                                const std::string& cmd_str) {
    giveTerminal(pgid);

    int  exit_code = 0;
    bool stopped   = false;
    waitForPgid(pgid, pids, exit_code, stopped);

    takeTerminal();

    if (stopped) {
        // Move the stopped job into the job table.
        int jid = addJob(pgid, cmd_str, pids, false);
        jobs_[jid].status = Job::Status::STOPPED;
        fprintf(stderr, "\n[%d]+  Stopped                 %s\n",
                jid, cmd_str.c_str());
        // Bash reports 128+SIGTSTP as $? on Ctrl+Z
        exit_code = 128 + SIGTSTP;
    }

    last_status_ = exit_code;
    return exit_code;
}

// ---------------------------------------------------------------------------
// Background job tracking (called after SIGCHLD or before prompt)
// ---------------------------------------------------------------------------

void JobControl::updateJobs() {
    int    status;
    pid_t  pid;

    // Reap all children that have changed state without blocking.
    while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED)) > 0) {
        for (auto& [id, job] : jobs_) {
            auto it = std::find(job.pids.begin(), job.pids.end(), pid);
            if (it == job.pids.end()) continue;

            if (WIFSTOPPED(status)) {
                if (job.status != Job::Status::STOPPED) {
                    job.status = Job::Status::STOPPED;
                    pending_notifications_.push_back(
                        {id, "[" + std::to_string(id) + "]  Stopped   " +
                             job.command_str});
                }
            } else if (WIFCONTINUED(status)) {
                job.status = Job::Status::RUNNING;
            } else if (WIFEXITED(status) || WIFSIGNALED(status)) {
                job.pids.erase(it);
                if (job.pids.empty()) {
                    job.status = Job::Status::DONE;
                    std::string extra;
                    if (WIFSIGNALED(status)) {
                        extra = " (killed by signal " + std::to_string(WTERMSIG(status)) + ")";
                    }
                    pending_notifications_.push_back(
                        {id, "[" + std::to_string(id) + "]  Done      " +
                             job.command_str + extra});
                }
            }
            break;
        }
    }

    // Remove DONE jobs.
    for (auto it = jobs_.begin(); it != jobs_.end(); ) {
        if (it->second.status == Job::Status::DONE)
            it = jobs_.erase(it);
        else
            ++it;
    }
}

void JobControl::printJobNotifications() {
    for (const auto& n : pending_notifications_) {
        fprintf(stderr, "%s\n", n.msg.c_str());
    }
    pending_notifications_.clear();
}

// ---------------------------------------------------------------------------
// jobs builtin
// ---------------------------------------------------------------------------

void JobControl::listJobs() const {
    if (jobs_.empty()) return;
    for (const auto& [id, job] : jobs_) {
        const char* status_str =
            (job.status == Job::Status::RUNNING) ? "Running" :
            (job.status == Job::Status::STOPPED) ? "Stopped" : "Done";
        printf("[%d]  %-8s  %d   %s\n",
               id, status_str, job.pgid, job.command_str.c_str());
    }
}

// ---------------------------------------------------------------------------
// fg builtin
// ---------------------------------------------------------------------------

int JobControl::foreground(int job_id) {
    Job* job = findById(job_id);
    if (!job) {
        // Use highest job id if none given (bash default)
        if (!jobs_.empty()) {
            job = &jobs_.rbegin()->second;
        } else {
            fprintf(stderr, "csh: fg: no current job\n");
            return 1;
        }
    }

    fprintf(stderr, "%s\n", job->command_str.c_str());

    // Resume if stopped.
    if (job->status == Job::Status::STOPPED) {
        if (kill(-job->pgid, SIGCONT) < 0) {
            perror("csh: fg: kill");
            return 1;
        }
        job->status = Job::Status::RUNNING;
    }

    pid_t pgid             = job->pgid;
    std::string cmd_str    = job->command_str;
    std::vector<pid_t> pids = job->pids;
    int jid                = job->id;

    // Remove from table now — waitForeground re-adds it if it stops again.
    jobs_.erase(jid);

    int  exit_code = 0;
    bool stopped   = false;

    giveTerminal(pgid);
    waitForPgid(pgid, pids, exit_code, stopped);
    takeTerminal();

    if (stopped) {
        // Re-insert as stopped.
        Job newjob;
        newjob.id          = jid;
        newjob.pgid        = pgid;
        newjob.command_str = cmd_str;
        newjob.status      = Job::Status::STOPPED;
        newjob.pids        = pids;
        jobs_[jid] = std::move(newjob);
        fprintf(stderr, "\n[%d]+  Stopped                 %s\n",
                jid, cmd_str.c_str());
        exit_code = 128 + SIGTSTP;
    }

    last_status_ = exit_code;
    return exit_code;
}

// ---------------------------------------------------------------------------
// bg builtin
// ---------------------------------------------------------------------------

int JobControl::background(int job_id) {
    Job* job = findById(job_id);
    if (!job) {
        if (!jobs_.empty()) {
            // Pick most recently stopped job.
            job = &jobs_.rbegin()->second;
        } else {
            fprintf(stderr, "csh: bg: no current job\n");
            return 1;
        }
    }

    if (job->status != Job::Status::STOPPED) {
        fprintf(stderr, "csh: bg: job %d already in background\n", job->id);
        return 1;
    }

    fprintf(stderr, "[%d] %s &\n", job->id, job->command_str.c_str());

    if (kill(-job->pgid, SIGCONT) < 0) {
        perror("csh: bg: kill");
        return 1;
    }
    job->status = Job::Status::RUNNING;
    return 0;
}
