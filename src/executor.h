#pragma once
#include "parser.h"
#include "expand.h"
#include <string>

class JobControl;
class Builtins;

// RAII wrapper for file descriptors — prevents fd leaks under all exit paths.
class FileDescriptor {
public:
    explicit FileDescriptor(int fd = -1) noexcept : fd_(fd) {}
    ~FileDescriptor() noexcept { reset(); }

    FileDescriptor(const FileDescriptor&)            = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    FileDescriptor(FileDescriptor&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
    FileDescriptor& operator=(FileDescriptor&& o) noexcept {
        if (this != &o) { reset(); fd_ = o.fd_; o.fd_ = -1; }
        return *this;
    }

    int  get()     const noexcept { return fd_; }
    bool valid()   const noexcept { return fd_ >= 0; }
    int  release() noexcept { int f = fd_; fd_ = -1; return f; }
    void reset()   noexcept;

private:
    int fd_;
};

class Executor {
public:
    Executor(JobControl& jc, Builtins& builtins);

    // Execute a full command list, honouring && / || / ; connectors.
    // Returns the exit code of the last executed pipeline.
    int execute(const CommandList& list);

private:
    JobControl& jc_;
    Builtins&   builtins_;
    ShellState  state_;

    int executePipeline(const Pipeline& pl);

    // Run a builtin in the parent process with optional redirections.
    int executeBuiltinWithRedirects(const Command& cmd);

    // Set up file redirections in the current (child) process.
    // Calls _exit(1) on failure — intended for use after fork().
    void setupRedirectsInChild(const Command& cmd);

    // Apply redirections and save/restore fds — for builtins in parent.
    // Returns false if a redirect fails.
    bool applyRedirects(const Command& cmd,
                        int& saved_in, int& saved_out, int& saved_err);
    void restoreRedirects(int saved_in, int saved_out, int saved_err);

    // Build a null-terminated argv for execvp.
    static std::vector<char*> toArgv(const std::vector<std::string>& words);

    // Reconstruct display string from a pipeline (used for job table).
    static std::string pipelineStr(const Pipeline& pl);
};
