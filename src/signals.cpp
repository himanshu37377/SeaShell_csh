#include "signals.h"
#include "job_control.h"
#include <unistd.h>

volatile sig_atomic_t g_sigchld_received = 0;
JobControl*           g_job_control      = nullptr;

// ---------------------------------------------------------------------------
// SIGCHLD handler — only sets a flag; reaping happens in the main loop.
// Using only async-signal-safe operations (assignment to sig_atomic_t).
// ---------------------------------------------------------------------------
static void sigchld_handler(int /*sig*/) {
    g_sigchld_received = 1;
}

SignalHandler::SignalHandler(JobControl& /*jc*/) {}

void SignalHandler::setupParent() {
    struct sigaction sa{};
    sigemptyset(&sa.sa_mask);

    // Ignore Ctrl+C and Ctrl+Z in the shell — only children should get them.
    sa.sa_handler = SIG_IGN;
    sa.sa_flags   = 0;
    sigaction(SIGINT,  &sa, nullptr);
    sigaction(SIGTSTP, &sa, nullptr);
    sigaction(SIGQUIT, &sa, nullptr);

    // Ignore terminal I/O signals so background tcsetpgrp calls don't stop us.
    sigaction(SIGTTOU, &sa, nullptr);
    sigaction(SIGTTIN, &sa, nullptr);

    // SIGCHLD: set flag and restart interrupted syscalls.
    sa.sa_handler = sigchld_handler;
    sa.sa_flags   = SA_RESTART; // don't let waitpid/read return EINTR on SIGCHLD
    sigaction(SIGCHLD, &sa, nullptr);
}

void SignalHandler::setupChild() {
    // Restore every signal we touched to its default disposition.
    // This is called after fork() but before exec() in each child.
    struct sigaction sa{};
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = SIG_DFL;
    sa.sa_flags   = 0;

    sigaction(SIGINT,  &sa, nullptr);
    sigaction(SIGTSTP, &sa, nullptr);
    sigaction(SIGQUIT, &sa, nullptr);
    sigaction(SIGTTOU, &sa, nullptr);
    sigaction(SIGTTIN, &sa, nullptr);
    sigaction(SIGCHLD, &sa, nullptr);
    sigaction(SIGPIPE, &sa, nullptr);
}
