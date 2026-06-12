#pragma once
#include <signal.h>

class JobControl;

// Set when SIGCHLD fires; main loop calls updateJobs() and resets this.
extern volatile sig_atomic_t g_sigchld_received;

// Pointer used by the SIGCHLD handler to reach the job table.
// Set in main() before setupParent() is called.
extern JobControl* g_job_control;

class SignalHandler {
public:
    explicit SignalHandler(JobControl& jc);

    // Install all signal handlers for the parent shell process.
    void setupParent();

    // Reset all signals to SIG_DFL — call in child after fork(), before exec().
    static void setupChild();
};
