#pragma once

#include <string_view>
#include <vector>

#include "mycc/common/diagnostic.h"
#include "mycc/lexer/token.h"

namespace mycc::lexer {

class Lexer {
public:
    Lexer(std::string_view source, diag::DiagnosticEngine& diagnostics);

    [[nodiscard]] std::vector<Token> tokenize();

private:
    [[nodiscard]] char current() const;
    [[nodiscard]] char peek(std::size_t lookahead = 1) const;
    [[nodiscard]] bool isAtEnd() const;

    char advance();
    bool match(char expected);

    void skipWhitespace();
    void skipLineComment();
    bool skipBlockComment();

    void lexIdentifierOrKeyword(std::vector<Token>& tokens);
    void lexNumber(std::vector<Token>& tokens);

    void emitSingleCharToken(TokenKind kind, std::vector<Token>& tokens);
    void emitToken(TokenKind kind, std::string lexeme, diag::SourceLocation location,
                   std::vector<Token>& tokens, std::optional<std::int32_t> int_value = std::nullopt);

    std::string_view source_;
    diag::DiagnosticEngine& diagnostics_;
    std::size_t index_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
};

}  // namespace mycc::lexer
