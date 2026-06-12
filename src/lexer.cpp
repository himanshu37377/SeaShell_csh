#include "lexer.h"
#include <cctype>
#include <stdexcept>

Lexer::Lexer(std::string input) : input_(std::move(input)) {}

char Lexer::current() const {
    return atEnd() ? '\0' : input_[pos_];
}

char Lexer::peek(size_t offset) const {
    size_t p = pos_ + offset;
    return (p < input_.size()) ? input_[p] : '\0';
}

void Lexer::advance() {
    if (!atEnd()) ++pos_;
}

bool Lexer::atEnd() const {
    return pos_ >= input_.size();
}

void Lexer::skipWhitespace() {
    while (!atEnd() && (current() == ' ' || current() == '\t'))
        advance();
}

// Double-quoted string: $VAR and \escapes are honored; literal otherwise.
std::string Lexer::readDoubleQuoted() {
    advance(); // consume opening "
    std::string result;
    while (!atEnd() && current() != '"') {
        if (current() == '\\') {
            advance();
            if (atEnd()) break;
            switch (current()) {
                case 'n':  result += '\n'; break;
                case 't':  result += '\t'; break;
                case '\\': result += '\\'; break;
                case '"':  result += '"';  break;
                case '$':  result += '$';  break;
                case '`':  result += '`';  break;
                default:   result += '\\'; result += current(); break;
            }
        } else {
            result += current();
        }
        advance();
    }
    if (!atEnd()) advance(); // consume closing "
    return result;
}

// Single-quoted string: everything is literal, no escapes.
std::string Lexer::readSingleQuoted() {
    advance(); // consume opening '
    std::string result;
    while (!atEnd() && current() != '\'') {
        result += current();
        advance();
    }
    if (!atEnd()) advance(); // consume closing '
    return result;
}

Token Lexer::readWord() {
    std::string value;
    while (!atEnd()) {
        char c = current();
        // Word-breaking characters
        if (c == ' ' || c == '\t' || c == '\n') break;
        if (c == '|' || c == '&' || c == ';' || c == '<' || c == '>') break;
        if (c == '(' || c == ')') break;

        if (c == '"') {
            value += readDoubleQuoted();
        } else if (c == '\'') {
            value += readSingleQuoted();
        } else if (c == '\\') {
            advance();
            if (!atEnd()) {
                switch (current()) {
                    case 'n':  value += '\n'; break;
                    case 't':  value += '\t'; break;
                    default:   value += current(); break;
                }
                advance();
            }
        } else {
            value += c;
            advance();
        }
    }
    return {Token::Type::WORD, value};
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;

    while (true) {
        skipWhitespace();

        if (atEnd()) {
            tokens.push_back({Token::Type::EOF_TOKEN, ""});
            break;
        }

        // Skip shell comments
        if (current() == '#') {
            while (!atEnd() && current() != '\n') advance();
            continue;
        }

        char c = current();

        // Detect "2>" "2>>" "2>&1" before attempting to read a plain word.
        // A digit immediately followed by > or < is a file-descriptor redirect.
        if (std::isdigit(c) && (peek() == '>' || peek() == '<')) {
            std::string fd_str;
            while (!atEnd() && std::isdigit(current())) {
                fd_str += current();
                advance();
            }
            char redir = current();
            advance(); // consume > or <

            if (redir == '>') {
                if (!atEnd() && current() == '>') {
                    advance();
                    tokens.push_back({Token::Type::REDIRECT_ERR_APPEND, fd_str + ">>"});
                } else if (!atEnd() && current() == '&') {
                    advance();
                    std::string target;
                    while (!atEnd() && std::isdigit(current())) {
                        target += current();
                        advance();
                    }
                    // Only 2>&1 is the "merge stderr to stdout" form we support
                    if (fd_str == "2" && target == "1") {
                        tokens.push_back({Token::Type::REDIRECT_ERR_OUT, "2>&1"});
                    } else {
                        // Generic fd redirect — treat as stderr redirect to file for now
                        tokens.push_back({Token::Type::REDIRECT_ERR, fd_str + ">&" + target});
                    }
                } else {
                    tokens.push_back({Token::Type::REDIRECT_ERR, fd_str + ">"});
                }
            } else { // <
                tokens.push_back({Token::Type::REDIRECT_IN, fd_str + "<"});
            }
            continue;
        }

        switch (c) {
            case '&':
                advance();
                if (!atEnd() && current() == '&') {
                    advance();
                    tokens.push_back({Token::Type::AND, "&&"});
                } else {
                    tokens.push_back({Token::Type::BACKGROUND, "&"});
                }
                break;

            case '|':
                advance();
                if (!atEnd() && current() == '|') {
                    advance();
                    tokens.push_back({Token::Type::OR, "||"});
                } else {
                    tokens.push_back({Token::Type::PIPE, "|"});
                }
                break;

            case ';':
                advance();
                tokens.push_back({Token::Type::SEMICOLON, ";"});
                break;

            case '<':
                advance();
                tokens.push_back({Token::Type::REDIRECT_IN, "<"});
                break;

            case '>':
                advance();
                if (!atEnd() && current() == '>') {
                    advance();
                    tokens.push_back({Token::Type::REDIRECT_APPEND, ">>"});
                } else {
                    tokens.push_back({Token::Type::REDIRECT_OUT, ">"});
                }
                break;

            case '(':
            case ')':
                // Subshell grouping is not supported; skip to avoid infinite loop.
                advance();
                break;

            default: {
                Token word = readWord();
                if (!word.value.empty()) {
                    tokens.push_back(word);
                } else {
                    // Unrecognised character — skip it so we don't spin forever.
                    advance();
                }
                break;
            }
        }
    }

    return tokens;
}
