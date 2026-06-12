#pragma once
#include <string>
#include <vector>
#include <sys/types.h>

// Mutable state that expansion needs to read ($?, $$, $!).
struct ShellState {
    int    last_exit   = 0;
    pid_t  shell_pid   = 0;
    pid_t  last_bg_pid = -1;
};

// Expand $VAR / ${VAR} / $? / $$ / $! in a single string.
// Does NOT glob-expand or tilde-expand — use expandWords for that.
std::string expandVariables(const std::string& s, const ShellState& st);

// Full word-list expansion: variable substitution + tilde + glob.
// May return more words than input if globs expand to multiple files.
std::vector<std::string> expandWords(const std::vector<std::string>& words,
                                     const ShellState& st);

// Tilde-only expand for paths (used by cd).
std::string expandTilde(const std::string& path);
