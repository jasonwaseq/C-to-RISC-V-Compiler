#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "mycc/common/diagnostic.h"

namespace mycc::ast {

struct Type {
    int pointer_depth = 0;
    std::optional<std::int32_t> array_size;

    [[nodiscard]] bool isArray() const { return array_size.has_value(); }
    [[nodiscard]] bool isPointerLike() const { return pointer_depth > 0; }
};

[[nodiscard]] std::string typeToString(const Type& type);

enum class UnaryOp {
    Negate,
    LogicalNot,
    AddressOf,
    Dereference
};

enum class BinaryOp {
    Add,
    Subtract,
    Multiply,
    Divide,
    Modulo,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Equal,
    NotEqual,
    LogicalAnd,
    LogicalOr
};

enum class ExprKind {
    IntLiteral,
    Variable,
    Unary,
    Binary,
    Assign,
    Call,
    Index
};

struct Expr {
    Expr(ExprKind kind, diag::SourceLocation location)
        : kind(kind), location(location) {}
    virtual ~Expr() = default;

    ExprKind kind;
    diag::SourceLocation location{};
};

using ExprPtr = std::unique_ptr<Expr>;

struct IntLiteralExpr final : Expr {
    explicit IntLiteralExpr(std::int32_t value, diag::SourceLocation location = {})
        : Expr(ExprKind::IntLiteral, location), value(value) {}

    std::int32_t value;
};

struct VariableExpr final : Expr {
    explicit VariableExpr(std::string name, diag::SourceLocation location = {})
        : Expr(ExprKind::Variable, location), name(std::move(name)) {}

    std::string name;
};

struct UnaryExpr final : Expr {
    UnaryExpr(UnaryOp op, ExprPtr operand, diag::SourceLocation location = {})
        : Expr(ExprKind::Unary, location), op(op), operand(std::move(operand)) {}

    UnaryOp op;
    ExprPtr operand;
};

struct BinaryExpr final : Expr {
    BinaryExpr(BinaryOp op, ExprPtr lhs, ExprPtr rhs, diag::SourceLocation location = {})
        : Expr(ExprKind::Binary, location), op(op), lhs(std::move(lhs)), rhs(std::move(rhs)) {}

    BinaryOp op;
    ExprPtr lhs;
    ExprPtr rhs;
};

struct AssignExpr final : Expr {
    AssignExpr(ExprPtr target, ExprPtr value, diag::SourceLocation location = {})
        : Expr(ExprKind::Assign, location), target(std::move(target)), value(std::move(value)) {}

    ExprPtr target;
    ExprPtr value;
};

struct CallExpr final : Expr {
    CallExpr(std::string callee, std::vector<ExprPtr> args, diag::SourceLocation location = {})
        : Expr(ExprKind::Call, location), callee(std::move(callee)), args(std::move(args)) {}

    std::string callee;
    std::vector<ExprPtr> args;
};

struct IndexExpr final : Expr {
    IndexExpr(ExprPtr base, ExprPtr index, diag::SourceLocation location = {})
        : Expr(ExprKind::Index, location), base(std::move(base)), index(std::move(index)) {}

    ExprPtr base;
    ExprPtr index;
};

enum class StmtKind {
    Expr,
    VarDecl,
    Block,
    If,
    While,
    For,
    Return,
    Break,
    Continue
};

struct Stmt {
    Stmt(StmtKind kind, diag::SourceLocation location)
        : kind(kind), location(location) {}
    virtual ~Stmt() = default;

    StmtKind kind;
    diag::SourceLocation location{};
};

using StmtPtr = std::unique_ptr<Stmt>;

struct ExprStmt final : Stmt {
    explicit ExprStmt(ExprPtr expr, diag::SourceLocation location = {})
        : Stmt(StmtKind::Expr, location), expr(std::move(expr)) {}

    ExprPtr expr;
};

struct VarDeclStmt final : Stmt {
    VarDeclStmt(std::string name, Type type, ExprPtr initializer, diag::SourceLocation location = {})
        : Stmt(StmtKind::VarDecl, location),
          name(std::move(name)),
          type(std::move(type)),
          initializer(std::move(initializer)) {}

    std::string name;
    Type type;
    ExprPtr initializer;
};

struct BlockStmt final : Stmt {
    explicit BlockStmt(diag::SourceLocation location = {})
        : Stmt(StmtKind::Block, location) {}

    std::vector<StmtPtr> statements;
};

struct IfStmt final : Stmt {
    IfStmt(ExprPtr condition, StmtPtr then_branch, StmtPtr else_branch, diag::SourceLocation location = {})
        : Stmt(StmtKind::If, location),
          condition(std::move(condition)),
          then_branch(std::move(then_branch)),
          else_branch(std::move(else_branch)) {}

    ExprPtr condition;
    StmtPtr then_branch;
    StmtPtr else_branch;
};

struct WhileStmt final : Stmt {
    WhileStmt(ExprPtr condition, StmtPtr body, diag::SourceLocation location = {})
        : Stmt(StmtKind::While, location), condition(std::move(condition)), body(std::move(body)) {}

    ExprPtr condition;
    StmtPtr body;
};

struct ForStmt final : Stmt {
    ForStmt(StmtPtr init, ExprPtr condition, ExprPtr update, StmtPtr body, diag::SourceLocation location = {})
        : Stmt(StmtKind::For, location),
          init(std::move(init)),
          condition(std::move(condition)),
          update(std::move(update)),
          body(std::move(body)) {}

    StmtPtr init;
    ExprPtr condition;
    ExprPtr update;
    StmtPtr body;
};

struct ReturnStmt final : Stmt {
    explicit ReturnStmt(ExprPtr value, diag::SourceLocation location = {})
        : Stmt(StmtKind::Return, location), value(std::move(value)) {}

    ExprPtr value;
};

struct BreakStmt final : Stmt {
    explicit BreakStmt(diag::SourceLocation location = {})
        : Stmt(StmtKind::Break, location) {}
};

struct ContinueStmt final : Stmt {
    explicit ContinueStmt(diag::SourceLocation location = {})
        : Stmt(StmtKind::Continue, location) {}
};

struct Parameter {
    std::string name;
    Type type;
    diag::SourceLocation location{};
};

struct Function {
    std::string name;
    std::vector<Parameter> parameters;
    std::unique_ptr<BlockStmt> body;
    diag::SourceLocation location{};
};

struct GlobalVar {
    std::string name;
    Type type;
    ExprPtr initializer;
    diag::SourceLocation location{};
};

struct Program {
    std::vector<GlobalVar> globals;
    std::vector<Function> functions;
};

[[nodiscard]] const char* unaryOpToString(UnaryOp op);
[[nodiscard]] const char* binaryOpToString(BinaryOp op);

}  // namespace mycc::ast
