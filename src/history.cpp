#include "history.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <readline/history.h>

History::History() {
    const char* home = getenv("HOME");
    if (home) {
        history_file_ = std::string(home) + "/.csh_history";
    } else {
        history_file_ = ".csh_history";
    }
}

void History::load() {
    std::ifstream file(history_file_);
    if (!file.is_open()) return;

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty()) continue;
        entries_.push_back(line);
        // Also feed into readline so up/down arrows work over past sessions.
        add_history(line.c_str());
    }
}

void History::save() {
    std::ofstream file(history_file_, std::ios::trunc);
    if (!file.is_open()) return;

    // Only keep the last 1000 entries to bound file size.
    size_t start = entries_.size() > 1000 ? entries_.size() - 1000 : 0;
    for (size_t i = start; i < entries_.size(); ++i) {
        file << entries_[i] << '\n';
    }
}

void History::add(const std::string& line) {
    if (line.empty()) return;
    // Don't duplicate consecutive identical lines (bash's HISTCONTROL=ignoredups).
    if (!entries_.empty() && entries_.back() == line) return;
    entries_.push_back(line);
}

void History::print() const {
    for (size_t i = 0; i < entries_.size(); ++i) {
        printf("%5zu  %s\n", i + 1, entries_[i].c_str());
    }
}
