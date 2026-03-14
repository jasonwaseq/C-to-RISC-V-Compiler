#include "mycc/lexer/lexer.h"

#include <cctype>
#include <limits>
#include <string>
#include <unordered_map>

namespace mycc::lexer {

namespace {

diag::SourceLocation makeLocation(std::size_t line, std::size_t column, std::size_t offset) {
    return diag::SourceLocation{line, column, offset};
}

}  // namespace

Lexer::Lexer(std::string_view source, diag::DiagnosticEngine& diagnostics)
    : source_(source), diagnostics_(diagnostics) {}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;

    while (!isAtEnd()) {
        skipWhitespace();
        if (isAtEnd()) {
            break;
        }

        const auto location = makeLocation(line_, column_, index_);
        const char c = current();

        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            lexIdentifierOrKeyword(tokens);
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(c))) {
            lexNumber(tokens);
            continue;
        }

        switch (c) {
            case '+':
                emitSingleCharToken(TokenKind::Plus, tokens);
                break;
            case '-':
                emitSingleCharToken(TokenKind::Minus, tokens);
                break;
            case '*':
                emitSingleCharToken(TokenKind::Star, tokens);
                break;
            case '/':
                if (peek() == '/') {
                    skipLineComment();
                } else if (peek() == '*') {
                    if (!skipBlockComment()) {
                        diagnostics_.reportError(location, "unterminated block comment");
                    }
                } else {
                    emitSingleCharToken(TokenKind::Slash, tokens);
                }
                break;
            case '%':
                emitSingleCharToken(TokenKind::Percent, tokens);
                break;
            case '!':
                advance();
                if (match('=')) {
                    emitToken(TokenKind::BangEqual, "!=", location, tokens);
                } else {
                    emitToken(TokenKind::Bang, "!", location, tokens);
                }
                break;
            case '=':
                advance();
                if (match('=')) {
                    emitToken(TokenKind::EqualEqual, "==", location, tokens);
                } else {
                    emitToken(TokenKind::Assign, "=", location, tokens);
                }
                break;
            case '<':
                advance();
                if (match('=')) {
                    emitToken(TokenKind::LessEqual, "<=", location, tokens);
                } else {
                    emitToken(TokenKind::Less, "<", location, tokens);
                }
                break;
            case '>':
                advance();
                if (match('=')) {
                    emitToken(TokenKind::GreaterEqual, ">=", location, tokens);
                } else {
                    emitToken(TokenKind::Greater, ">", location, tokens);
                }
                break;
            case '&':
                advance();
                if (match('&')) {
                    emitToken(TokenKind::AndAnd, "&&", location, tokens);
                } else {
                    emitToken(TokenKind::Ampersand, "&", location, tokens);
                }
                break;
            case '|':
                advance();
                if (match('|')) {
                    emitToken(TokenKind::OrOr, "||", location, tokens);
                } else {
                    diagnostics_.reportError(location, "unexpected '|'; did you mean '||'?");
                }
                break;
            case ';':
                emitSingleCharToken(TokenKind::Semicolon, tokens);
                break;
            case ',':
                emitSingleCharToken(TokenKind::Comma, tokens);
                break;
            case '(':
                emitSingleCharToken(TokenKind::LParen, tokens);
                break;
            case ')':
                emitSingleCharToken(TokenKind::RParen, tokens);
                break;
            case '{':
                emitSingleCharToken(TokenKind::LBrace, tokens);
                break;
            case '}':
                emitSingleCharToken(TokenKind::RBrace, tokens);
                break;
            case '[':
                emitSingleCharToken(TokenKind::LBracket, tokens);
                break;
            case ']':
                emitSingleCharToken(TokenKind::RBracket, tokens);
                break;
            default:
                diagnostics_.reportError(location, std::string("unexpected character '") + c + "'");
                advance();
                break;
        }
    }

    emitToken(TokenKind::EndOfFile, "", makeLocation(line_, column_, index_), tokens);
    return tokens;
}

char Lexer::current() const {
    if (isAtEnd()) {
        return '\0';
    }
    return source_[index_];
}

char Lexer::peek(std::size_t lookahead) const {
    const std::size_t target = index_ + lookahead;
    if (target >= source_.size()) {
        return '\0';
    }
    return source_[target];
}

bool Lexer::isAtEnd() const {
    return index_ >= source_.size();
}

char Lexer::advance() {
    if (isAtEnd()) {
        return '\0';
    }

    const char c = source_[index_++];
    if (c == '\n') {
        ++line_;
        column_ = 1;
    } else {
        ++column_;
    }

    return c;
}

bool Lexer::match(char expected) {
    if (isAtEnd() || source_[index_] != expected) {
        return false;
    }
    advance();
    return true;
}

void Lexer::skipWhitespace() {
    while (!isAtEnd()) {
        const char c = current();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
        } else {
            break;
        }
    }
}

void Lexer::skipLineComment() {
    while (!isAtEnd() && current() != '\n') {
        advance();
    }
}

bool Lexer::skipBlockComment() {
    advance();  // /
    advance();  // *

    while (!isAtEnd()) {
        if (current() == '*' && peek() == '/') {
            advance();
            advance();
            return true;
        }
        advance();
    }

    return false;
}

void Lexer::lexIdentifierOrKeyword(std::vector<Token>& tokens) {
    const auto location = makeLocation(line_, column_, index_);
    const std::size_t start = index_;

    while (!isAtEnd()) {
        const char c = current();
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') {
            break;
        }
        advance();
    }

    const std::string lexeme(source_.substr(start, index_ - start));

    static const std::unordered_map<std::string, TokenKind> kKeywords = {
        {"int", TokenKind::KwInt},
        {"if", TokenKind::KwIf},
        {"else", TokenKind::KwElse},
        {"while", TokenKind::KwWhile},
        {"for", TokenKind::KwFor},
        {"return", TokenKind::KwReturn},
        {"break", TokenKind::KwBreak},
        {"continue", TokenKind::KwContinue},
    };

    auto it = kKeywords.find(lexeme);
    if (it != kKeywords.end()) {
        emitToken(it->second, lexeme, location, tokens);
    } else {
        emitToken(TokenKind::Identifier, lexeme, location, tokens);
    }
}

void Lexer::lexNumber(std::vector<Token>& tokens) {
    const auto location = makeLocation(line_, column_, index_);
    const std::size_t start = index_;

    while (!isAtEnd() && std::isdigit(static_cast<unsigned char>(current()))) {
        advance();
    }

    const std::string lexeme(source_.substr(start, index_ - start));

    long long value = 0;
    for (char c : lexeme) {
        value = value * 10 + static_cast<long long>(c - '0');
        if (value > std::numeric_limits<std::int32_t>::max()) {
            diagnostics_.reportError(location, "integer literal out of 32-bit signed range");
            emitToken(TokenKind::IntLiteral, lexeme, location, tokens, 0);
            return;
        }
    }

    emitToken(TokenKind::IntLiteral, lexeme, location, tokens, static_cast<std::int32_t>(value));
}

void Lexer::emitSingleCharToken(TokenKind kind, std::vector<Token>& tokens) {
    const auto location = makeLocation(line_, column_, index_);
    const char c = advance();
    emitToken(kind, std::string(1, c), location, tokens);
}

void Lexer::emitToken(TokenKind kind, std::string lexeme, diag::SourceLocation location,
                      std::vector<Token>& tokens, std::optional<std::int32_t> int_value) {
    tokens.push_back(Token{kind, std::move(lexeme), location, int_value});
}

}  // namespace mycc::lexer
