#pragma once
#include "lexer.h"
#include <string>
#include <vector>

// One command in a pipeline: argv + all redirect info.
struct Command {
    std::vector<std::string> argv;
    std::string stdin_file;       // "" means inherit pipe/terminal
    std::string stdout_file;      // "" means inherit pipe/terminal
    std::string stderr_file;      // "" means inherit
    bool append_stdout = false;   // >> vs >
    bool stderr_to_stdout = false; // 2>&1
};

// A sequence of commands joined by |.
struct Pipeline {
    std::vector<Command> commands;
    bool background = false;
};

// A pipeline plus the logical connector to the statement that follows it.
struct Statement {
    enum class Connector {
        NONE,      // end of list, or ;
        AND,       // &&
        OR         // ||
    };
    Pipeline    pipeline;
    Connector   connector{Connector::NONE};
};

// A full command line: pipelines joined by ; && ||
using CommandList = std::vector<Statement>;

class Parser {
public:
    explicit Parser(std::vector<Token> tokens);
    CommandList parse();

private:
    std::vector<Token> tokens_;
    size_t pos_{0};

    const Token& current() const;
    void advance();
    bool atEnd() const;
    bool at(Token::Type t) const;

    Pipeline parsePipeline();
    Command  parseCommand();
};
