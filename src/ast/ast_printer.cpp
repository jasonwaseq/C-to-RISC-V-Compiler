#include "mycc/ast/ast_printer.h"

#include <sstream>
#include <string>

namespace mycc::ast {

namespace {

class AstPrinter final {
public:
    std::string print(const Program& program) {
        out_ << "Program\n";
        for (const auto& global : program.globals) {
            printGlobal(global, 1);
        }
        for (const auto& function : program.functions) {
            printFunction(function, 1);
        }
        return out_.str();
    }

private:
    void indent(int level) {
        for (int i = 0; i < level; ++i) {
            out_ << "  ";
        }
    }

    void printFunction(const Function& function, int level) {
        indent(level);
        out_ << "Function " << function.name << "(";
        for (std::size_t i = 0; i < function.parameters.size(); ++i) {
            out_ << typeToString(function.parameters[i].type) << " " << function.parameters[i].name;
            if (i + 1 < function.parameters.size()) {
                out_ << ", ";
            }
        }
        out_ << ")\n";
        printStmt(function.body.get(), level + 1);
    }

    void printGlobal(const GlobalVar& global, int level) {
        indent(level);
        out_ << "GlobalVar " << typeToString(global.type) << " " << global.name << "\n";
        if (global.initializer) {
            printExpr(global.initializer.get(), level + 1);
        }
    }

    void printStmt(const Stmt* stmt, int level) {
        if (stmt == nullptr) {
            indent(level);
            out_ << "<null-stmt>\n";
            return;
        }

        switch (stmt->kind) {
            case StmtKind::Expr: {
                const auto* expr_stmt = static_cast<const ExprStmt*>(stmt);
                indent(level);
                out_ << "ExprStmt\n";
                if (expr_stmt->expr) {
                    printExpr(expr_stmt->expr.get(), level + 1);
                } else {
                    indent(level + 1);
                    out_ << "<empty>\n";
                }
                return;
            }
            case StmtKind::VarDecl: {
                const auto* var_decl = static_cast<const VarDeclStmt*>(stmt);
                indent(level);
                out_ << "VarDecl " << typeToString(var_decl->type) << " " << var_decl->name << "\n";
                if (var_decl->initializer) {
                    printExpr(var_decl->initializer.get(), level + 1);
                }
                return;
            }
            case StmtKind::Block: {
                const auto* block = static_cast<const BlockStmt*>(stmt);
                indent(level);
                out_ << "Block\n";
                for (const auto& child : block->statements) {
                    printStmt(child.get(), level + 1);
                }
                return;
            }
            case StmtKind::If: {
                const auto* if_stmt = static_cast<const IfStmt*>(stmt);
                indent(level);
                out_ << "If\n";
                indent(level + 1);
                out_ << "Condition\n";
                printExpr(if_stmt->condition.get(), level + 2);
                indent(level + 1);
                out_ << "Then\n";
                printStmt(if_stmt->then_branch.get(), level + 2);
                if (if_stmt->else_branch) {
                    indent(level + 1);
                    out_ << "Else\n";
                    printStmt(if_stmt->else_branch.get(), level + 2);
                }
                return;
            }
            case StmtKind::While: {
                const auto* while_stmt = static_cast<const WhileStmt*>(stmt);
                indent(level);
                out_ << "While\n";
                indent(level + 1);
                out_ << "Condition\n";
                printExpr(while_stmt->condition.get(), level + 2);
                indent(level + 1);
                out_ << "Body\n";
                printStmt(while_stmt->body.get(), level + 2);
                return;
            }
            case StmtKind::For: {
                const auto* for_stmt = static_cast<const ForStmt*>(stmt);
                indent(level);
                out_ << "For\n";
                indent(level + 1);
                out_ << "Init\n";
                if (for_stmt->init) {
                    printStmt(for_stmt->init.get(), level + 2);
                } else {
                    indent(level + 2);
                    out_ << "<empty>\n";
                }
                indent(level + 1);
                out_ << "Condition\n";
                if (for_stmt->condition) {
                    printExpr(for_stmt->condition.get(), level + 2);
                } else {
                    indent(level + 2);
                    out_ << "<empty>\n";
                }
                indent(level + 1);
                out_ << "Update\n";
                if (for_stmt->update) {
                    printExpr(for_stmt->update.get(), level + 2);
                } else {
                    indent(level + 2);
                    out_ << "<empty>\n";
                }
                indent(level + 1);
                out_ << "Body\n";
                printStmt(for_stmt->body.get(), level + 2);
                return;
            }
            case StmtKind::Return: {
                const auto* return_stmt = static_cast<const ReturnStmt*>(stmt);
                indent(level);
                out_ << "Return\n";
                if (return_stmt->value) {
                    printExpr(return_stmt->value.get(), level + 1);
                } else {
                    indent(level + 1);
                    out_ << "<empty>\n";
                }
                return;
            }
            case StmtKind::Break: {
                indent(level);
                out_ << "Break\n";
                return;
            }
            case StmtKind::Continue: {
                indent(level);
                out_ << "Continue\n";
                return;
            }
        }
    }

    void printExpr(const Expr* expr, int level) {
        if (expr == nullptr) {
            indent(level);
            out_ << "<null-expr>\n";
            return;
        }

        switch (expr->kind) {
            case ExprKind::IntLiteral: {
                const auto* literal = static_cast<const IntLiteralExpr*>(expr);
                indent(level);
                out_ << "IntLiteral " << literal->value << "\n";
                return;
            }
            case ExprKind::Variable: {
                const auto* variable = static_cast<const VariableExpr*>(expr);
                indent(level);
                out_ << "Variable " << variable->name << "\n";
                return;
            }
            case ExprKind::Unary: {
                const auto* unary = static_cast<const UnaryExpr*>(expr);
                indent(level);
                out_ << "Unary " << unaryOpToString(unary->op) << "\n";
                printExpr(unary->operand.get(), level + 1);
                return;
            }
            case ExprKind::Binary: {
                const auto* binary = static_cast<const BinaryExpr*>(expr);
                indent(level);
                out_ << "Binary " << binaryOpToString(binary->op) << "\n";
                printExpr(binary->lhs.get(), level + 1);
                printExpr(binary->rhs.get(), level + 1);
                return;
            }
            case ExprKind::Assign: {
                const auto* assign = static_cast<const AssignExpr*>(expr);
                indent(level);
                out_ << "Assign\n";
                indent(level + 1);
                out_ << "Target\n";
                printExpr(assign->target.get(), level + 2);
                indent(level + 1);
                out_ << "Value\n";
                printExpr(assign->value.get(), level + 2);
                return;
            }
            case ExprKind::Call: {
                const auto* call = static_cast<const CallExpr*>(expr);
                indent(level);
                out_ << "Call " << call->callee << "\n";
                for (const auto& arg : call->args) {
                    printExpr(arg.get(), level + 1);
                }
                return;
            }
            case ExprKind::Index: {
                const auto* index = static_cast<const IndexExpr*>(expr);
                indent(level);
                out_ << "Index\n";
                printExpr(index->base.get(), level + 1);
                printExpr(index->index.get(), level + 1);
                return;
            }
        }
    }

    std::ostringstream out_;
};

}  // namespace

std::string printProgram(const Program& program) {
    AstPrinter printer;
    return printer.print(program);
}

}  // namespace mycc::ast
