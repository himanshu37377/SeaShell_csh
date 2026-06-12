#pragma once
#include <string>
#include <vector>

class History {
public:
    History();
    ~History() = default;

    void load();  // Load ~/.csh_history into readline and entries_
    void save();  // Persist entries_ back to ~/.csh_history

    void add(const std::string& line);
    void print() const;

    const std::vector<std::string>& entries() const { return entries_; }

private:
    std::vector<std::string> entries_;
    std::string              history_file_;
};
