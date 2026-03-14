#include "mycc/parser/parser.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace mycc::parser {

namespace {

bool isAssignmentTarget(const ast::Expr* expr) {
    if (expr == nullptr) {
        return false;
    }
    if (expr->kind == ast::ExprKind::Variable || expr->kind == ast::ExprKind::Index) {
        return true;
    }
    if (expr->kind == ast::ExprKind::Unary) {
        const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
        return unary->op == ast::UnaryOp::Dereference;
    }
    return false;
}

}  // namespace

Parser::Parser(const std::vector<lexer::Token>& tokens, diag::DiagnosticEngine& diagnostics)
    : tokens_(tokens), diagnostics_(diagnostics) {}

ast::Program Parser::parseProgram() {
    ast::Program program;

    while (!isAtEnd()) {
        if (!match(lexer::TokenKind::KwInt)) {
            reportCurrentError("expected top-level declaration starting with 'int'");
            synchronizeTopLevel();
            continue;
        }

        Declarator declarator = parseDeclarator("expected declaration name");
        if (match(lexer::TokenKind::LParen)) {
            program.functions.push_back(parseFunctionAfterName(std::move(declarator)));
        } else {
            program.globals.push_back(parseGlobalAfterName(std::move(declarator)));
        }
    }

    return program;
}

bool Parser::isAtEnd() const {
    return peek().kind == lexer::TokenKind::EndOfFile;
}

const lexer::Token& Parser::peek() const {
    return tokens_[current_];
}

const lexer::Token& Parser::previous() const {
    return tokens_[current_ - 1];
}

bool Parser::check(lexer::TokenKind kind) const {
    return !isAtEnd() && peek().kind == kind;
}

bool Parser::match(lexer::TokenKind kind) {
    if (!check(kind)) {
        return false;
    }
    advance();
    return true;
}

const lexer::Token& Parser::advance() {
    if (!isAtEnd()) {
        ++current_;
    }
    return previous();
}

const lexer::Token& Parser::consume(lexer::TokenKind kind, const char* message) {
    if (check(kind)) {
        return advance();
    }

    reportCurrentError(message);
    if (!isAtEnd()) {
        return advance();
    }
    return peek();
}

void Parser::reportCurrentError(const char* message) {
    diagnostics_.reportError(peek().location, message);
}

void Parser::synchronizeTopLevel() {
    if (!isAtEnd()) {
        advance();
    }

    while (!isAtEnd()) {
        if (previous().kind == lexer::TokenKind::Semicolon || previous().kind == lexer::TokenKind::RBrace) {
            return;
        }
        if (check(lexer::TokenKind::KwInt)) {
            return;
        }
        advance();
    }
}

Parser::Declarator Parser::parseDeclarator(const char* missing_name_message) {
    ast::Type type{};
    while (match(lexer::TokenKind::Star)) {
        ++type.pointer_depth;
    }

    const auto& name_token = consume(lexer::TokenKind::Identifier, missing_name_message);
    const std::string name = name_token.kind == lexer::TokenKind::Identifier ? name_token.lexeme : "<error-name>";
    return Declarator{name, type, name_token.location};
}

std::optional<std::int32_t> Parser::parseArraySuffix(ast::Type& base_type, bool allow_unknown_size) {
    if (!match(lexer::TokenKind::LBracket)) {
        return std::nullopt;
    }

    if (base_type.pointer_depth > 0) {
        diagnostics_.reportError(previous().location, "arrays of pointers are not supported in this subset");
    }

    std::optional<std::int32_t> parsed_size;
    if (check(lexer::TokenKind::RBracket)) {
        if (!allow_unknown_size) {
            diagnostics_.reportError(peek().location, "expected constant integer array size");
        }
        consume(lexer::TokenKind::RBracket, "expected ']' after array size");
        return parsed_size;
    }

    if (!check(lexer::TokenKind::IntLiteral)) {
        diagnostics_.reportError(peek().location, "expected constant integer array size");
        (void)parseExpression();
        consume(lexer::TokenKind::RBracket, "expected ']' after array size");
        return parsed_size;
    }

    const auto size_token = advance();
    const std::int32_t size = size_token.int_value.value_or(0);
    if (size <= 0) {
        diagnostics_.reportError(size_token.location, "array size must be a positive integer");
    } else {
        base_type.array_size = size;
        parsed_size = size;
    }

    consume(lexer::TokenKind::RBracket, "expected ']' after array size");
    return parsed_size;
}

ast::Function Parser::parseFunctionAfterName(Declarator declarator) {
    if (declarator.type.pointer_depth != 0 || declarator.type.isArray()) {
        diagnostics_.reportError(declarator.location, "function return type must be 'int' in this subset");
    }

    std::vector<ast::Parameter> parameters;
    if (!check(lexer::TokenKind::RParen)) {
        do {
            consume(lexer::TokenKind::KwInt, "expected 'int' before parameter name");
            Declarator param_decl = parseDeclarator("expected parameter name");
            if (check(lexer::TokenKind::LBracket)) {
                (void)parseArraySuffix(param_decl.type, true);
                ++param_decl.type.pointer_depth;
                param_decl.type.array_size.reset();
            }
            parameters.push_back(ast::Parameter{std::move(param_decl.name), param_decl.type, param_decl.location});
        } while (match(lexer::TokenKind::Comma));
    }

    consume(lexer::TokenKind::RParen, "expected ')' after parameter list");
    std::unique_ptr<ast::BlockStmt> body = parseBlock();
    if (!body) {
        body = std::make_unique<ast::BlockStmt>();
    }

    return ast::Function{std::move(declarator.name), std::move(parameters), std::move(body), declarator.location};
}

ast::GlobalVar Parser::parseGlobalAfterName(Declarator declarator) {
    if (check(lexer::TokenKind::LBracket)) {
        (void)parseArraySuffix(declarator.type, false);
    }

    ast::ExprPtr initializer = nullptr;
    if (match(lexer::TokenKind::Assign)) {
        initializer = parseExpression();
    }

    consume(lexer::TokenKind::Semicolon, "expected ';' after global declaration");
    return ast::GlobalVar{std::move(declarator.name), declarator.type, std::move(initializer), declarator.location};
}

ast::StmtPtr Parser::parseStatement() {
    if (check(lexer::TokenKind::LBrace)) {
        return parseBlock();
    }
    if (match(lexer::TokenKind::KwIf)) {
        return parseIfStatement();
    }
    if (match(lexer::TokenKind::KwWhile)) {
        return parseWhileStatement();
    }
    if (match(lexer::TokenKind::KwFor)) {
        return parseForStatement();
    }
    if (match(lexer::TokenKind::KwReturn)) {
        return parseReturnStatement();
    }
    if (match(lexer::TokenKind::KwBreak)) {
        return parseBreakStatement();
    }
    if (match(lexer::TokenKind::KwContinue)) {
        return parseContinueStatement();
    }
    if (match(lexer::TokenKind::KwInt)) {
        return parseVarDeclStatement();
    }
    if (match(lexer::TokenKind::Semicolon)) {
        return std::make_unique<ast::ExprStmt>(nullptr, previous().location);
    }
    return parseExpressionStatement();
}

std::unique_ptr<ast::BlockStmt> Parser::parseBlock() {
    const auto& lbrace = consume(lexer::TokenKind::LBrace, "expected '{' to start block");

    auto block = std::make_unique<ast::BlockStmt>(lbrace.location);
    while (!check(lexer::TokenKind::RBrace) && !isAtEnd()) {
        block->statements.push_back(parseStatement());
    }

    consume(lexer::TokenKind::RBrace, "expected '}' to close block");
    return block;
}

ast::StmtPtr Parser::parseIfStatement() {
    const auto if_location = previous().location;
    consume(lexer::TokenKind::LParen, "expected '(' after 'if'");
    ast::ExprPtr condition = parseExpression();
    consume(lexer::TokenKind::RParen, "expected ')' after if condition");
    ast::StmtPtr then_branch = parseStatement();
    ast::StmtPtr else_branch = nullptr;
    if (match(lexer::TokenKind::KwElse)) {
        else_branch = parseStatement();
    }

    return std::make_unique<ast::IfStmt>(std::move(condition), std::move(then_branch), std::move(else_branch),
                                         if_location);
}

ast::StmtPtr Parser::parseWhileStatement() {
    const auto while_location = previous().location;
    consume(lexer::TokenKind::LParen, "expected '(' after 'while'");
    ast::ExprPtr condition = parseExpression();
    consume(lexer::TokenKind::RParen, "expected ')' after while condition");
    ast::StmtPtr body = parseStatement();
    return std::make_unique<ast::WhileStmt>(std::move(condition), std::move(body), while_location);
}

ast::StmtPtr Parser::parseForStatement() {
    const auto for_location = previous().location;
    consume(lexer::TokenKind::LParen, "expected '(' after 'for'");

    ast::StmtPtr init = nullptr;
    if (match(lexer::TokenKind::Semicolon)) {
        init = nullptr;
    } else if (match(lexer::TokenKind::KwInt)) {
        init = parseVarDeclStatement();
    } else {
        ast::ExprPtr init_expr = parseExpression();
        const auto init_location = init_expr ? init_expr->location : for_location;
        consume(lexer::TokenKind::Semicolon, "expected ';' after for-loop initializer");
        init = std::make_unique<ast::ExprStmt>(std::move(init_expr), init_location);
    }

    ast::ExprPtr condition = nullptr;
    if (!check(lexer::TokenKind::Semicolon)) {
        condition = parseExpression();
    }
    consume(lexer::TokenKind::Semicolon, "expected ';' after for-loop condition");

    ast::ExprPtr update = nullptr;
    if (!check(lexer::TokenKind::RParen)) {
        update = parseExpression();
    }
    consume(lexer::TokenKind::RParen, "expected ')' after for-loop update");

    ast::StmtPtr body = parseStatement();
    return std::make_unique<ast::ForStmt>(std::move(init), std::move(condition), std::move(update), std::move(body),
                                          for_location);
}

ast::StmtPtr Parser::parseReturnStatement() {
    const auto return_location = previous().location;
    ast::ExprPtr value = nullptr;
    if (!check(lexer::TokenKind::Semicolon)) {
        value = parseExpression();
    }
    consume(lexer::TokenKind::Semicolon, "expected ';' after return statement");
    return std::make_unique<ast::ReturnStmt>(std::move(value), return_location);
}

ast::StmtPtr Parser::parseBreakStatement() {
    const auto break_location = previous().location;
    consume(lexer::TokenKind::Semicolon, "expected ';' after break statement");
    return std::make_unique<ast::BreakStmt>(break_location);
}

ast::StmtPtr Parser::parseContinueStatement() {
    const auto continue_location = previous().location;
    consume(lexer::TokenKind::Semicolon, "expected ';' after continue statement");
    return std::make_unique<ast::ContinueStmt>(continue_location);
}

ast::StmtPtr Parser::parseVarDeclStatement() {
    Declarator declarator = parseDeclarator("expected variable name");
    if (check(lexer::TokenKind::LBracket)) {
        (void)parseArraySuffix(declarator.type, false);
    }

    ast::ExprPtr initializer = nullptr;
    if (match(lexer::TokenKind::Assign)) {
        initializer = parseExpression();
    }

    consume(lexer::TokenKind::Semicolon, "expected ';' after variable declaration");
    return std::make_unique<ast::VarDeclStmt>(std::move(declarator.name), declarator.type, std::move(initializer),
                                              declarator.location);
}

ast::StmtPtr Parser::parseExpressionStatement() {
    ast::ExprPtr expr = parseExpression();
    const auto expr_location = expr ? expr->location : peek().location;
    consume(lexer::TokenKind::Semicolon, "expected ';' after expression");
    return std::make_unique<ast::ExprStmt>(std::move(expr), expr_location);
}

ast::ExprPtr Parser::parseExpression() {
    return parseAssignment();
}

ast::ExprPtr Parser::parseAssignment() {
    ast::ExprPtr lhs = parseLogicalOr();

    if (!match(lexer::TokenKind::Assign)) {
        return lhs;
    }

    const lexer::Token equals_token = previous();
    ast::ExprPtr rhs = parseAssignment();

    if (!isAssignmentTarget(lhs.get())) {
        diagnostics_.reportError(equals_token.location, "invalid assignment target");
    }
    return std::make_unique<ast::AssignExpr>(std::move(lhs), std::move(rhs), equals_token.location);
}

ast::ExprPtr Parser::parseLogicalOr() {
    ast::ExprPtr expr = parseLogicalAnd();
    while (match(lexer::TokenKind::OrOr)) {
        const auto op_location = previous().location;
        ast::ExprPtr rhs = parseLogicalAnd();
        expr = std::make_unique<ast::BinaryExpr>(ast::BinaryOp::LogicalOr, std::move(expr), std::move(rhs),
                                                 op_location);
    }
    return expr;
}

ast::ExprPtr Parser::parseLogicalAnd() {
    ast::ExprPtr expr = parseEquality();
    while (match(lexer::TokenKind::AndAnd)) {
        const auto op_location = previous().location;
        ast::ExprPtr rhs = parseEquality();
        expr = std::make_unique<ast::BinaryExpr>(ast::BinaryOp::LogicalAnd, std::move(expr), std::move(rhs),
                                                 op_location);
    }
    return expr;
}

ast::ExprPtr Parser::parseEquality() {
    ast::ExprPtr expr = parseRelational();
    while (match(lexer::TokenKind::EqualEqual) || match(lexer::TokenKind::BangEqual)) {
        const auto op = tokenToBinaryOp(previous().kind);
        const auto op_location = previous().location;
        ast::ExprPtr rhs = parseRelational();
        expr = std::make_unique<ast::BinaryExpr>(op, std::move(expr), std::move(rhs), op_location);
    }
    return expr;
}

ast::ExprPtr Parser::parseRelational() {
    ast::ExprPtr expr = parseAdditive();
    while (match(lexer::TokenKind::Less) || match(lexer::TokenKind::LessEqual) ||
           match(lexer::TokenKind::Greater) || match(lexer::TokenKind::GreaterEqual)) {
        const auto op = tokenToBinaryOp(previous().kind);
        const auto op_location = previous().location;
        ast::ExprPtr rhs = parseAdditive();
        expr = std::make_unique<ast::BinaryExpr>(op, std::move(expr), std::move(rhs), op_location);
    }
    return expr;
}

ast::ExprPtr Parser::parseAdditive() {
    ast::ExprPtr expr = parseMultiplicative();
    while (match(lexer::TokenKind::Plus) || match(lexer::TokenKind::Minus)) {
        const auto op = tokenToBinaryOp(previous().kind);
        const auto op_location = previous().location;
        ast::ExprPtr rhs = parseMultiplicative();
        expr = std::make_unique<ast::BinaryExpr>(op, std::move(expr), std::move(rhs), op_location);
    }
    return expr;
}

ast::ExprPtr Parser::parseMultiplicative() {
    ast::ExprPtr expr = parseUnary();
    while (match(lexer::TokenKind::Star) || match(lexer::TokenKind::Slash) || match(lexer::TokenKind::Percent)) {
        const auto op = tokenToBinaryOp(previous().kind);
        const auto op_location = previous().location;
        ast::ExprPtr rhs = parseUnary();
        expr = std::make_unique<ast::BinaryExpr>(op, std::move(expr), std::move(rhs), op_location);
    }
    return expr;
}

ast::ExprPtr Parser::parseUnary() {
    if (match(lexer::TokenKind::Minus)) {
        const auto op_location = previous().location;
        ast::ExprPtr operand = parseUnary();
        return std::make_unique<ast::UnaryExpr>(ast::UnaryOp::Negate, std::move(operand), op_location);
    }
    if (match(lexer::TokenKind::Bang)) {
        const auto op_location = previous().location;
        ast::ExprPtr operand = parseUnary();
        return std::make_unique<ast::UnaryExpr>(ast::UnaryOp::LogicalNot, std::move(operand), op_location);
    }
    if (match(lexer::TokenKind::Star)) {
        const auto op_location = previous().location;
        ast::ExprPtr operand = parseUnary();
        return std::make_unique<ast::UnaryExpr>(ast::UnaryOp::Dereference, std::move(operand), op_location);
    }
    if (match(lexer::TokenKind::Ampersand)) {
        const auto op_location = previous().location;
        ast::ExprPtr operand = parseUnary();
        return std::make_unique<ast::UnaryExpr>(ast::UnaryOp::AddressOf, std::move(operand), op_location);
    }
    return parsePostfix();
}

ast::ExprPtr Parser::parsePostfix() {
    ast::ExprPtr expr = parsePrimary();

    while (match(lexer::TokenKind::LParen)) {
        const auto call_location = previous().location;
        std::vector<ast::ExprPtr> args;
        if (!check(lexer::TokenKind::RParen)) {
            do {
                args.push_back(parseExpression());
            } while (match(lexer::TokenKind::Comma));
        }
        consume(lexer::TokenKind::RParen, "expected ')' after function call arguments");

        if (expr->kind != ast::ExprKind::Variable) {
            diagnostics_.reportError(previous().location, "invalid function call target");
            expr = std::make_unique<ast::CallExpr>("<invalid-callee>", std::move(args), call_location);
            continue;
        }

        const auto* callee = static_cast<const ast::VariableExpr*>(expr.get());
        expr = std::make_unique<ast::CallExpr>(callee->name, std::move(args), callee->location);
    }

    while (match(lexer::TokenKind::LBracket)) {
        const auto bracket_location = previous().location;
        ast::ExprPtr index = parseExpression();
        consume(lexer::TokenKind::RBracket, "expected ']' after array index");
        expr = std::make_unique<ast::IndexExpr>(std::move(expr), std::move(index), bracket_location);
    }

    return expr;
}

ast::ExprPtr Parser::parsePrimary() {
    if (match(lexer::TokenKind::IntLiteral)) {
        return std::make_unique<ast::IntLiteralExpr>(previous().int_value.value_or(0), previous().location);
    }

    if (match(lexer::TokenKind::Identifier)) {
        return std::make_unique<ast::VariableExpr>(previous().lexeme, previous().location);
    }

    if (match(lexer::TokenKind::LParen)) {
        ast::ExprPtr expr = parseExpression();
        consume(lexer::TokenKind::RParen, "expected ')' after expression");
        return expr;
    }

    reportCurrentError("expected expression");
    if (!isAtEnd()) {
        advance();
    }
    return std::make_unique<ast::IntLiteralExpr>(0, peek().location);
}

ast::BinaryOp Parser::tokenToBinaryOp(lexer::TokenKind kind) {
    switch (kind) {
        case lexer::TokenKind::Plus: return ast::BinaryOp::Add;
        case lexer::TokenKind::Minus: return ast::BinaryOp::Subtract;
        case lexer::TokenKind::Star: return ast::BinaryOp::Multiply;
        case lexer::TokenKind::Slash: return ast::BinaryOp::Divide;
        case lexer::TokenKind::Percent: return ast::BinaryOp::Modulo;
        case lexer::TokenKind::Less: return ast::BinaryOp::Less;
        case lexer::TokenKind::LessEqual: return ast::BinaryOp::LessEqual;
        case lexer::TokenKind::Greater: return ast::BinaryOp::Greater;
        case lexer::TokenKind::GreaterEqual: return ast::BinaryOp::GreaterEqual;
        case lexer::TokenKind::EqualEqual: return ast::BinaryOp::Equal;
        case lexer::TokenKind::BangEqual: return ast::BinaryOp::NotEqual;
        case lexer::TokenKind::AndAnd: return ast::BinaryOp::LogicalAnd;
        case lexer::TokenKind::OrOr: return ast::BinaryOp::LogicalOr;
        default: return ast::BinaryOp::Add;
    }
}

}  // namespace mycc::parser
