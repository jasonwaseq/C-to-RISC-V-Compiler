#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "mycc/ast/ast.h"
#include "mycc/common/diagnostic.h"
#include "mycc/lexer/token.h"

namespace mycc::parser {

class Parser {
public:
    Parser(const std::vector<lexer::Token>& tokens, diag::DiagnosticEngine& diagnostics);

    [[nodiscard]] ast::Program parseProgram();

private:
    struct Declarator {
        std::string name;
        ast::Type type;
        diag::SourceLocation location{};
    };

    [[nodiscard]] bool isAtEnd() const;
    [[nodiscard]] const lexer::Token& peek() const;
    [[nodiscard]] const lexer::Token& previous() const;
    [[nodiscard]] bool check(lexer::TokenKind kind) const;
    [[nodiscard]] bool match(lexer::TokenKind kind);

    const lexer::Token& advance();
    const lexer::Token& consume(lexer::TokenKind kind, const char* message);
    void reportCurrentError(const char* message);
    void synchronizeTopLevel();

    Declarator parseDeclarator(const char* missing_name_message);
    std::optional<std::int32_t> parseArraySuffix(ast::Type& base_type, bool allow_unknown_size);

    ast::Function parseFunctionAfterName(Declarator declarator);
    ast::GlobalVar parseGlobalAfterName(Declarator declarator);

    ast::StmtPtr parseStatement();
    std::unique_ptr<ast::BlockStmt> parseBlock();
    ast::StmtPtr parseIfStatement();
    ast::StmtPtr parseWhileStatement();
    ast::StmtPtr parseForStatement();
    ast::StmtPtr parseReturnStatement();
    ast::StmtPtr parseBreakStatement();
    ast::StmtPtr parseContinueStatement();
    ast::StmtPtr parseVarDeclStatement();
    ast::StmtPtr parseExpressionStatement();

    ast::ExprPtr parseExpression();
    ast::ExprPtr parseAssignment();
    ast::ExprPtr parseLogicalOr();
    ast::ExprPtr parseLogicalAnd();
    ast::ExprPtr parseEquality();
    ast::ExprPtr parseRelational();
    ast::ExprPtr parseAdditive();
    ast::ExprPtr parseMultiplicative();
    ast::ExprPtr parseUnary();
    ast::ExprPtr parsePostfix();
    ast::ExprPtr parsePrimary();

    static ast::BinaryOp tokenToBinaryOp(lexer::TokenKind kind);

    const std::vector<lexer::Token>& tokens_;
    diag::DiagnosticEngine& diagnostics_;
    std::size_t current_ = 0;
};

}  // namespace mycc::parser
