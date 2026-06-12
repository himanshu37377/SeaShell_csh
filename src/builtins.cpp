#include "builtins.h"
#include "expand.h"
#include "job_control.h"
#include "history.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pwd.h>
#include <unistd.h>

static const char* BUILTINS[] = {
    "cd", "pwd", "exit", "export", "unset",
    "echo", "help", "jobs", "fg", "bg",
    "history", "true", "false", nullptr
};

Builtins::Builtins(JobControl& jc, History& hist) : jc_(jc), hist_(hist) {}

bool Builtins::isBuiltin(const std::string& name) const {
    for (int i = 0; BUILTINS[i]; ++i) {
        if (name == BUILTINS[i]) return true;
    }
    return false;
}

int Builtins::execute(const Command& cmd) {
    if (cmd.argv.empty()) return 0;
    const auto& args = cmd.argv;
    const std::string& name = args[0];

    if (name == "cd")      return cmdCd(args);
    if (name == "pwd")     return cmdPwd(args);
    if (name == "exit")    return cmdExit(args);
    if (name == "export")  return cmdExport(args);
    if (name == "unset")   return cmdUnset(args);
    if (name == "echo")    return cmdEcho(args);
    if (name == "help")    return cmdHelp(args);
    if (name == "jobs")    return cmdJobs(args);
    if (name == "fg")      return cmdFg(args);
    if (name == "bg")      return cmdBg(args);
    if (name == "history") return cmdHistory(args);
    if (name == "true")    return cmdTrue(args);
    if (name == "false")   return cmdFalse(args);

    fprintf(stderr, "csh: %s: not a builtin\n", name.c_str());
    return 1;
}

// ---------------------------------------------------------------------------
// cd
// ---------------------------------------------------------------------------
int Builtins::cmdCd(const std::vector<std::string>& args) {
    std::string target;

    if (args.size() < 2 || args[1] == "~") {
        const char* home = getenv("HOME");
        if (!home) {
            struct passwd* pw = getpwuid(getuid());
            if (pw) home = pw->pw_dir;
        }
        if (!home) { fprintf(stderr, "csh: cd: HOME not set\n"); return 1; }
        target = home;
    } else if (args[1] == "-") {
        const char* oldpwd = getenv("OLDPWD");
        if (!oldpwd) { fprintf(stderr, "csh: cd: OLDPWD not set\n"); return 1; }
        target = oldpwd;
        printf("%s\n", target.c_str()); // bash prints directory on cd -
    } else {
        target = expandTilde(args[1]);
    }

    char curbuf[PATH_MAX];
    if (getcwd(curbuf, sizeof(curbuf)) != nullptr) {
        setenv("OLDPWD", curbuf, 1);
    }

    if (chdir(target.c_str()) < 0) {
        fprintf(stderr, "csh: cd: %s: %s\n", target.c_str(), strerror(errno));
        return 1;
    }

    char newbuf[PATH_MAX];
    if (getcwd(newbuf, sizeof(newbuf)) != nullptr) {
        setenv("PWD", newbuf, 1);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// pwd
// ---------------------------------------------------------------------------
int Builtins::cmdPwd(const std::vector<std::string>& /*args*/) {
    char buf[PATH_MAX];
    if (getcwd(buf, sizeof(buf)) == nullptr) {
        perror("csh: pwd");
        return 1;
    }
    printf("%s\n", buf);
    return 0;
}

// ---------------------------------------------------------------------------
// exit
// ---------------------------------------------------------------------------
int Builtins::cmdExit(const std::vector<std::string>& args) {
    int code = jc_.lastStatus(); // default: last command's exit code
    if (args.size() > 1) {
        try { code = std::stoi(args[1]); }
        catch (...) { fprintf(stderr, "csh: exit: %s: numeric argument required\n",
                              args[1].c_str()); }
    }
    throw ExitException(code);
}

// ---------------------------------------------------------------------------
// export VAR=value  or  export VAR  (marks for export — already in environ)
// ---------------------------------------------------------------------------
int Builtins::cmdExport(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        // Print all exported variables.
        extern char** environ;
        for (char** e = environ; *e; ++e)
            printf("export %s\n", *e);
        return 0;
    }
    int ret = 0;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        size_t eq = arg.find('=');
        if (eq == std::string::npos) {
            // export VAR (already in env, just making it exported — no-op on Linux)
        } else {
            std::string var = arg.substr(0, eq);
            std::string val = arg.substr(eq + 1);
            if (setenv(var.c_str(), val.c_str(), 1) < 0) {
                perror("csh: export");
                ret = 1;
            }
        }
    }
    return ret;
}

// ---------------------------------------------------------------------------
// unset VAR
// ---------------------------------------------------------------------------
int Builtins::cmdUnset(const std::vector<std::string>& args) {
    int ret = 0;
    for (size_t i = 1; i < args.size(); ++i) {
        if (unsetenv(args[i].c_str()) < 0) {
            perror("csh: unset");
            ret = 1;
        }
    }
    return ret;
}

// ---------------------------------------------------------------------------
// echo — no -e by default; -n suppresses trailing newline
// ---------------------------------------------------------------------------
int Builtins::cmdEcho(const std::vector<std::string>& args) {
    bool newline = true;
    size_t start = 1;
    if (args.size() > 1 && args[1] == "-n") {
        newline = false;
        start = 2;
    }
    for (size_t i = start; i < args.size(); ++i) {
        if (i > start) putchar(' ');
        fputs(args[i].c_str(), stdout);
    }
    if (newline) putchar('\n');
    return 0;
}

// ---------------------------------------------------------------------------
// help
// ---------------------------------------------------------------------------
int Builtins::cmdHelp(const std::vector<std::string>& /*args*/) {
    puts("csh — custom shell built-ins:");
    puts("  cd [dir]         Change directory (supports ~, -, ~user)");
    puts("  pwd              Print working directory");
    puts("  exit [code]      Exit shell with optional exit code");
    puts("  export VAR=val   Set and export environment variable");
    puts("  unset VAR        Remove environment variable");
    puts("  echo [-n] args   Print arguments");
    puts("  jobs             List background/stopped jobs");
    puts("  fg [job]         Bring job to foreground");
    puts("  bg [job]         Resume stopped job in background");
    puts("  history          Show command history");
    puts("  help             Show this help");
    puts("  true / false     Return exit code 0 / 1");
    return 0;
}

// ---------------------------------------------------------------------------
// jobs
// ---------------------------------------------------------------------------
int Builtins::cmdJobs(const std::vector<std::string>& /*args*/) {
    jc_.listJobs();
    return 0;
}

// ---------------------------------------------------------------------------
// fg [%job_id | job_id]
// ---------------------------------------------------------------------------
int Builtins::cmdFg(const std::vector<std::string>& args) {
    int job_id = -1;
    if (args.size() > 1) {
        const std::string& spec = args[1];
        try {
            // Accept both "1" and "%1"
            job_id = std::stoi(spec[0] == '%' ? spec.substr(1) : spec);
        } catch (...) {
            fprintf(stderr, "csh: fg: %s: invalid job id\n", spec.c_str());
            return 1;
        }
    }
    return jc_.foreground(job_id);
}

// ---------------------------------------------------------------------------
// bg [%job_id | job_id]
// ---------------------------------------------------------------------------
int Builtins::cmdBg(const std::vector<std::string>& args) {
    int job_id = -1;
    if (args.size() > 1) {
        const std::string& spec = args[1];
        try {
            job_id = std::stoi(spec[0] == '%' ? spec.substr(1) : spec);
        } catch (...) {
            fprintf(stderr, "csh: bg: %s: invalid job id\n", spec.c_str());
            return 1;
        }
    }
    return jc_.background(job_id);
}

// ---------------------------------------------------------------------------
// history
// ---------------------------------------------------------------------------
int Builtins::cmdHistory(const std::vector<std::string>& /*args*/) {
    hist_.print();
    return 0;
}

int Builtins::cmdTrue(const std::vector<std::string>& /*args*/)  { return 0; }
int Builtins::cmdFalse(const std::vector<std::string>& /*args*/) { return 1; }
