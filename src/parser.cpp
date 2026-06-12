#include "parser.h"
#include <stdexcept>

Parser::Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

const Token& Parser::current() const {
    return tokens_[pos_];
}

void Parser::advance() {
    if (!atEnd()) ++pos_;
}

bool Parser::atEnd() const {
    return current().type == Token::Type::EOF_TOKEN;
}

bool Parser::at(Token::Type t) const {
    return current().type == t;
}

// command := WORD (WORD | redirect)*
Command Parser::parseCommand() {
    Command cmd;

    while (!atEnd()) {
        Token::Type t = current().type;

        if (t == Token::Type::PIPE      || t == Token::Type::BACKGROUND ||
            t == Token::Type::SEMICOLON || t == Token::Type::AND        ||
            t == Token::Type::OR        || t == Token::Type::EOF_TOKEN) {
            break;
        }

        if (t == Token::Type::WORD) {
            cmd.argv.push_back(current().value);
            advance();
        } else if (t == Token::Type::REDIRECT_IN) {
            advance();
            if (atEnd() || !at(Token::Type::WORD))
                throw std::runtime_error("expected filename after '<'");
            cmd.stdin_file = current().value;
            advance();
        } else if (t == Token::Type::REDIRECT_OUT) {
            advance();
            if (atEnd() || !at(Token::Type::WORD))
                throw std::runtime_error("expected filename after '>'");
            cmd.stdout_file   = current().value;
            cmd.append_stdout = false;
            advance();
        } else if (t == Token::Type::REDIRECT_APPEND) {
            advance();
            if (atEnd() || !at(Token::Type::WORD))
                throw std::runtime_error("expected filename after '>>'");
            cmd.stdout_file   = current().value;
            cmd.append_stdout = true;
            advance();
        } else if (t == Token::Type::REDIRECT_ERR) {
            advance();
            if (atEnd() || !at(Token::Type::WORD))
                throw std::runtime_error("expected filename after '2>'");
            cmd.stderr_file = current().value;
            advance();
        } else if (t == Token::Type::REDIRECT_ERR_APPEND) {
            advance();
            if (atEnd() || !at(Token::Type::WORD))
                throw std::runtime_error("expected filename after '2>>'");
            cmd.stderr_file = current().value;
            advance();
        } else if (t == Token::Type::REDIRECT_ERR_OUT) {
            // 2>&1 — no filename follows; stderr goes to wherever stdout points
            cmd.stderr_to_stdout = true;
            advance();
        } else {
            // Unexpected token mid-command; stop building this command.
            break;
        }
    }

    return cmd;
}

// pipeline := command ('|' command)*  ['&']
Pipeline Parser::parsePipeline() {
    Pipeline pl;
    pl.commands.push_back(parseCommand());

    while (at(Token::Type::PIPE)) {
        advance(); // consume |
        pl.commands.push_back(parseCommand());
    }

    // Background flag at end of pipeline
    if (at(Token::Type::BACKGROUND)) {
        pl.background = true;
        advance();
    }

    return pl;
}

// statement_list := pipeline ((&&|||||;) pipeline)*
CommandList Parser::parse() {
    CommandList list;

    while (!atEnd()) {
        // Skip leading semicolons
        while (at(Token::Type::SEMICOLON)) advance();
        if (atEnd()) break;

        Statement stmt;
        stmt.pipeline = parsePipeline();

        // Ignore empty commands (e.g. trailing semicolons, only-background token)
        if (stmt.pipeline.commands.empty() ||
            stmt.pipeline.commands[0].argv.empty()) {
            continue;
        }

        if (at(Token::Type::AND)) {
            stmt.connector = Statement::Connector::AND;
            advance();
        } else if (at(Token::Type::OR)) {
            stmt.connector = Statement::Connector::OR;
            advance();
        } else if (at(Token::Type::SEMICOLON)) {
            stmt.connector = Statement::Connector::NONE;
            advance();
        } else {
            stmt.connector = Statement::Connector::NONE;
        }

        list.push_back(std::move(stmt));
    }

    return list;
}
