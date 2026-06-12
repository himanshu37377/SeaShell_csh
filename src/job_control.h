#pragma once
#include <map>
#include <string>
#include <vector>
#include <sys/types.h>
#include <termios.h>

struct Job {
    int    id;
    pid_t  pgid;
    std::string command_str;
    enum class Status { RUNNING, STOPPED, DONE };
    Status status{Status::RUNNING};
    std::vector<pid_t> pids; // all processes in the pipeline
};

class JobControl {
public:
    JobControl();

    // Must be called once at shell startup.
    void init();

    // Register a new background or just-stopped job. Returns the job id.
    int addJob(pid_t pgid, const std::string& cmd,
               std::vector<pid_t> pids, bool background);

    // Block and wait for a foreground pipeline to finish or stop.
    // On stop, the job is inserted into the table and the message is printed.
    // Returns the exit/signal status code (as bash would set $?).
    int waitForeground(pid_t pgid, const std::vector<pid_t>& pids,
                       const std::string& cmd_str);

    // Non-blocking poll of all background jobs — called after each command.
    void updateJobs();

    // Print and clear "Done/Stopped" notifications accumulated since last call.
    void printJobNotifications();

    // Builtin: jobs
    void listJobs() const;

    // Builtin: fg [job_id]  — returns exit code of the resumed job
    int foreground(int job_id);

    // Builtin: bg [job_id]
    int background(int job_id);

    // Accessors
    pid_t shellPgid()   const { return shell_pgid_; }
    int   terminalFd()  const { return terminal_fd_; }
    int   lastStatus()  const { return last_status_; }
    void  setLastStatus(int s) { last_status_ = s; }

private:
    std::map<int, Job> jobs_;
    int   next_job_id_{1};
    pid_t shell_pgid_{0};
    int   terminal_fd_{-1};
    struct termios shell_tmodes_{};
    int   last_status_{0};

    // Notifications pending for printJobNotifications()
    struct Notification { int id; std::string msg; };
    std::vector<Notification> pending_notifications_;

    Job* findByPgid(pid_t pgid);
    Job* findById(int id);
    void waitForPgid(pid_t pgid, const std::vector<pid_t>& pids,
                     int& exit_code_out, bool& stopped_out);
    void giveTerminal(pid_t pgid);
    void takeTerminal();
};
