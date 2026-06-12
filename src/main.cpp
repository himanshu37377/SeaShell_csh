#include "builtins.h"
#include "executor.h"
#include "history.h"
#include "job_control.h"
#include "lexer.h"
#include "parser.h"
#include "signals.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <readline/history.h>
#include <readline/readline.h>
#include <string>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Build a coloured prompt:  "csh:~/dir$ "
// ---------------------------------------------------------------------------
static std::string buildPrompt() {
    char buf[4096];
    if (getcwd(buf, sizeof(buf)) == nullptr) {
        return "csh> ";
    }

    std::string cwd = buf;
    const char* home = getenv("HOME");
    if (home && cwd.rfind(home, 0) == 0) {
        cwd = "~" + cwd.substr(strlen(home));
    }

    // \001..\002 wrap non-printing sequences so readline measures width correctly.
    return "\001\033[1;32m\002csh\001\033[0m\002:\001\033[1;34m\002" +
           cwd + "\001\033[0m\002$ ";
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------
int main() {
    // ----- Job control & signals -------------------------------------------
    JobControl job_control;
    job_control.init();

    g_job_control = &job_control;

    SignalHandler sig_handler(job_control);
    sig_handler.setupParent();

    // ----- Subsystems -------------------------------------------------------
    History  history;
    history.load();

    Builtins builtins(job_control, history);
    Executor executor(job_control, builtins);

    // ----- Readline setup ---------------------------------------------------
    rl_readline_name = "csh";
    // Let readline handle Ctrl+C gracefully (clear the current line).
    rl_catch_signals = 0;

    // ----- REPL -------------------------------------------------------------
    while (true) {
        // Reap background jobs and print any Done/Stopped notifications.
        if (g_sigchld_received) {
            g_sigchld_received = 0;
            job_control.updateJobs();
        }
        job_control.printJobNotifications();

        std::string prompt = buildPrompt();
        char* raw = readline(prompt.c_str());

        if (!raw) {
            // Ctrl+D — exit cleanly.
            printf("\n");
            break;
        }

        std::string line(raw);
        free(raw);

        if (line.empty()) continue;

        // Feed into both readline's history (for up/down arrows) and ours.
        add_history(line.c_str());
        history.add(line);

        // ---- Lex -----------------------------------------------------------
        std::vector<Token> tokens;
        try {
            Lexer lexer(line);
            tokens = lexer.tokenize();
        } catch (const std::exception& ex) {
            fprintf(stderr, "csh: lexer: %s\n", ex.what());
            continue;
        }

        // ---- Parse ---------------------------------------------------------
        CommandList commands;
        try {
            Parser parser(std::move(tokens));
            commands = parser.parse();
        } catch (const std::exception& ex) {
            fprintf(stderr, "csh: parse error: %s\n", ex.what());
            continue;
        }

        if (commands.empty()) continue;

        // ---- Execute -------------------------------------------------------
        try {
            executor.execute(commands);
        } catch (const ExitException& ex) {
            history.save();
            return ex.code();
        }
    }

    history.save();
    return 0;
}
