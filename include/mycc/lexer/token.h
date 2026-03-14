#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "mycc/common/diagnostic.h"

namespace mycc::lexer {

enum class TokenKind {
    EndOfFile,

    Identifier,
    IntLiteral,

    KwInt,
    KwIf,
    KwElse,
    KwWhile,
    KwFor,
    KwReturn,
    KwBreak,
    KwContinue,

    Plus,        // +
    Minus,       // -
    Star,        // *
    Slash,       // /
    Percent,     // %
    Bang,        // !
    Assign,      // =
    Less,        // <
    LessEqual,   // <=
    Greater,     // >
    GreaterEqual,// >=
    EqualEqual,  // ==
    BangEqual,   // !=
    Ampersand,   // &
    AndAnd,      // &&
    OrOr,        // ||

    Semicolon,   // ;
    Comma,       // ,
    LParen,      // (
    RParen,      // )
    LBrace,      // {
    RBrace,      // }
    LBracket,    // [
    RBracket     // ]
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    std::string lexeme;
    diag::SourceLocation location{};
    std::optional<std::int32_t> int_value;
};

[[nodiscard]] const char* tokenKindToString(TokenKind kind);

}  // namespace mycc::lexer
