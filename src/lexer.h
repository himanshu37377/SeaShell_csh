#pragma once
#include <string>
#include <vector>

struct Token {
    enum class Type {
        WORD,
        PIPE,                // |
        REDIRECT_IN,         // <
        REDIRECT_OUT,        // >
        REDIRECT_APPEND,     // >>
        REDIRECT_ERR,        // 2>
        REDIRECT_ERR_APPEND, // 2>>
        REDIRECT_ERR_OUT,    // 2>&1
        BACKGROUND,          // &
        SEMICOLON,           // ;
        AND,                 // &&
        OR,                  // ||
        EOF_TOKEN
    };
    Type type;
    std::string value;
};

class Lexer {
public:
    explicit Lexer(std::string input);
    std::vector<Token> tokenize();

private:
    std::string input_;
    size_t pos_{0};

    char current() const;
    char peek(size_t offset = 1) const;
    void advance();
    bool atEnd() const;
    void skipWhitespace();

    Token readWord();
    std::string readDoubleQuoted();
    std::string readSingleQuoted();
};
