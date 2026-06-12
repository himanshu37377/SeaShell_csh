#pragma once
#include "parser.h"
#include <stdexcept>
#include <string>
#include <vector>

class JobControl;
class History;

// Thrown by the exit builtin to cleanly terminate the REPL.
class ExitException : public std::exception {
public:
    explicit ExitException(int code) : code_(code) {}
    int code() const noexcept { return code_; }
    const char* what() const noexcept override { return "exit"; }
private:
    int code_;
};

class Builtins {
public:
    Builtins(JobControl& jc, History& hist);

    bool isBuiltin(const std::string& name) const;

    // Execute a builtin command in the current process.
    // Returns the exit code (0 = success).
    // May throw ExitException.
    int execute(const Command& cmd);

private:
    JobControl& jc_;
    History&    hist_;

    int cmdCd      (const std::vector<std::string>& args);
    int cmdPwd     (const std::vector<std::string>& args);
    int cmdExit    (const std::vector<std::string>& args);
    int cmdExport  (const std::vector<std::string>& args);
    int cmdUnset   (const std::vector<std::string>& args);
    int cmdEcho    (const std::vector<std::string>& args);
    int cmdHelp    (const std::vector<std::string>& args);
    int cmdJobs    (const std::vector<std::string>& args);
    int cmdFg      (const std::vector<std::string>& args);
    int cmdBg      (const std::vector<std::string>& args);
    int cmdHistory (const std::vector<std::string>& args);
    int cmdTrue    (const std::vector<std::string>& args);
    int cmdFalse   (const std::vector<std::string>& args);
};
