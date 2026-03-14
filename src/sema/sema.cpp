#include "mycc/sema/sema.h"

#include <cstdint>
#include <sstream>

namespace mycc::sema {

namespace {

bool isIntegerConstantExpression(const ast::Expr* expr, std::int32_t& out_value) {
    if (expr == nullptr) {
        return false;
    }
    if (expr->kind == ast::ExprKind::IntLiteral) {
        out_value = static_cast<const ast::IntLiteralExpr*>(expr)->value;
        return true;
    }
    if (expr->kind == ast::ExprKind::Unary) {
        const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
        std::int32_t operand = 0;
        if (!isIntegerConstantExpression(unary->operand.get(), operand)) {
            return false;
        }
        if (unary->op == ast::UnaryOp::Negate) {
            out_value = -operand;
            return true;
        }
        if (unary->op == ast::UnaryOp::LogicalNot) {
            out_value = operand == 0 ? 1 : 0;
            return true;
        }
    }
    return false;
}

}  // namespace

SemanticAnalyzer::SemanticAnalyzer(diag::DiagnosticEngine& diagnostics)
    : diagnostics_(diagnostics) {}

void SemanticAnalyzer::analyze(const ast::Program& program) {
    functions_.clear();
    globals_.clear();
    scopes_.clear();
    current_function_.clear();
    loop_depth_ = 0;

    collectGlobalVariables(program);
    collectFunctionSignatures(program);
    analyzeGlobalInitializers(program);

    for (const auto& function : program.functions) {
        analyzeFunction(function);
    }
}

void SemanticAnalyzer::collectGlobalVariables(const ast::Program& program) {
    for (const auto& global : program.globals) {
        if (globals_.find(global.name) != globals_.end()) {
            diagnostics_.reportError(global.location, "duplicate global variable definition '" + global.name + "'");
            continue;
        }
        globals_.emplace(global.name, VariableInfo{global.type, global.location});
    }
}

void SemanticAnalyzer::collectFunctionSignatures(const ast::Program& program) {
    for (const auto& function : program.functions) {
        if (globals_.find(function.name) != globals_.end()) {
            diagnostics_.reportError(function.location,
                                     "function '" + function.name + "' conflicts with a global variable");
        }

        std::vector<ast::Type> parameter_types;
        parameter_types.reserve(function.parameters.size());
        for (const auto& parameter : function.parameters) {
            parameter_types.push_back(decayArray(parameter.type));
        }

        const auto [it, inserted] = functions_.emplace(
            function.name,
            FunctionInfo{function.parameters.size(), std::move(parameter_types), function.location});

        if (!inserted) {
            std::ostringstream message;
            message << "duplicate function definition '" << function.name
                    << "'; previous definition at "
                    << it->second.location.line << ":" << it->second.location.column;
            diagnostics_.reportError(function.location, message.str());
        }
    }
}

void SemanticAnalyzer::analyzeGlobalInitializers(const ast::Program& program) {
    for (const auto& global : program.globals) {
        if (!global.initializer) {
            continue;
        }
        if (global.type.isArray()) {
            diagnostics_.reportError(global.location, "array initializers are not supported in this subset");
            continue;
        }

        ast::Type init_type = decayArray(analyzeExpression(global.initializer.get()));
        ast::Type global_type = decayArray(global.type);
        if (!isError(init_type) && !sameType(init_type, global_type)) {
            diagnostics_.reportError(global.initializer->location,
                                     "initializer type mismatch for global '" + global.name +
                                         "' (expected " + ast::typeToString(global_type) + ", got " +
                                         ast::typeToString(init_type) + ")");
        }

        std::int32_t ignored = 0;
        if (!isIntegerConstantExpression(global.initializer.get(), ignored)) {
            diagnostics_.reportError(global.initializer->location,
                                     "global initializer must be an integer constant expression");
        }
    }
}

void SemanticAnalyzer::analyzeFunction(const ast::Function& function) {
    current_function_ = function.name;
    beginScope();

    for (const auto& param : function.parameters) {
        if (!declareVariable(param.name, decayArray(param.type), param.location)) {
            diagnostics_.reportError(param.location,
                                     "duplicate parameter name '" + param.name + "' in function '" +
                                         function.name + "'");
        }
    }

    if (function.body) {
        for (const auto& statement : function.body->statements) {
            analyzeStatement(statement.get());
        }
    }
    endScope();
}

void SemanticAnalyzer::analyzeStatement(const ast::Stmt* stmt) {
    if (stmt == nullptr) {
        return;
    }

    switch (stmt->kind) {
        case ast::StmtKind::Expr: {
            const auto* expr_stmt = static_cast<const ast::ExprStmt*>(stmt);
            if (expr_stmt->expr) {
                (void)analyzeExpression(expr_stmt->expr.get());
            }
            return;
        }
        case ast::StmtKind::VarDecl: {
            const auto* var_decl = static_cast<const ast::VarDeclStmt*>(stmt);
            if (!declareVariable(var_decl->name, var_decl->type, var_decl->location)) {
                const auto* existing = lookupVariable(var_decl->name);
                std::ostringstream message;
                message << "duplicate variable declaration '" << var_decl->name << "'";
                if (existing != nullptr) {
                    message << "; previous declaration at " << existing->location.line << ":"
                            << existing->location.column;
                }
                diagnostics_.reportError(var_decl->location, message.str());
            }
            if (var_decl->type.isArray() && var_decl->initializer) {
                diagnostics_.reportError(var_decl->location,
                                         "array initializers are not supported in this subset");
            } else if (var_decl->initializer) {
                ast::Type init_type = analyzeExpression(var_decl->initializer.get());
                ast::Type var_type = decayArray(var_decl->type);
                init_type = decayArray(init_type);
                if (!isError(init_type) && !sameType(init_type, var_type)) {
                    diagnostics_.reportError(var_decl->initializer->location,
                                             "initializer type mismatch for variable '" + var_decl->name +
                                                 "' (expected " + ast::typeToString(var_type) + ", got " +
                                                 ast::typeToString(init_type) + ")");
                }
            }
            return;
        }
        case ast::StmtKind::Block: {
            const auto* block = static_cast<const ast::BlockStmt*>(stmt);
            beginScope();
            for (const auto& child : block->statements) {
                analyzeStatement(child.get());
            }
            endScope();
            return;
        }
        case ast::StmtKind::If: {
            const auto* if_stmt = static_cast<const ast::IfStmt*>(stmt);
            const ast::Type cond_type = decayArray(analyzeExpression(if_stmt->condition.get()));
            if (!isError(cond_type) && !isScalar(cond_type)) {
                diagnostics_.reportError(if_stmt->condition->location, "if condition must be scalar");
            }
            analyzeStatement(if_stmt->then_branch.get());
            if (if_stmt->else_branch) {
                analyzeStatement(if_stmt->else_branch.get());
            }
            return;
        }
        case ast::StmtKind::While: {
            const auto* while_stmt = static_cast<const ast::WhileStmt*>(stmt);
            const ast::Type cond_type = decayArray(analyzeExpression(while_stmt->condition.get()));
            if (!isError(cond_type) && !isScalar(cond_type)) {
                diagnostics_.reportError(while_stmt->condition->location, "while condition must be scalar");
            }
            ++loop_depth_;
            analyzeStatement(while_stmt->body.get());
            --loop_depth_;
            return;
        }
        case ast::StmtKind::For: {
            const auto* for_stmt = static_cast<const ast::ForStmt*>(stmt);
            beginScope();
            if (for_stmt->init) {
                analyzeStatement(for_stmt->init.get());
            }
            if (for_stmt->condition) {
                const ast::Type cond_type = decayArray(analyzeExpression(for_stmt->condition.get()));
                if (!isError(cond_type) && !isScalar(cond_type)) {
                    diagnostics_.reportError(for_stmt->condition->location, "for condition must be scalar");
                }
            }
            if (for_stmt->update) {
                (void)analyzeExpression(for_stmt->update.get());
            }
            ++loop_depth_;
            analyzeStatement(for_stmt->body.get());
            --loop_depth_;
            endScope();
            return;
        }
        case ast::StmtKind::Return: {
            const auto* return_stmt = static_cast<const ast::ReturnStmt*>(stmt);
            if (return_stmt->value == nullptr) {
                diagnostics_.reportError(return_stmt->location,
                                         "return statement in function '" + current_function_ +
                                             "' must return an int value");
                return;
            }
            ast::Type value_type = decayArray(analyzeExpression(return_stmt->value.get()));
            if (!isError(value_type) && !sameType(value_type, intType())) {
                diagnostics_.reportError(return_stmt->location,
                                         "return type mismatch: expected int, got " +
                                             ast::typeToString(value_type));
            }
            return;
        }
        case ast::StmtKind::Break: {
            if (loop_depth_ == 0) {
                diagnostics_.reportError(stmt->location, "'break' statement is only valid inside loops");
            }
            return;
        }
        case ast::StmtKind::Continue: {
            if (loop_depth_ == 0) {
                diagnostics_.reportError(stmt->location, "'continue' statement is only valid inside loops");
            }
            return;
        }
    }
}

ast::Type SemanticAnalyzer::analyzeLValue(const ast::Expr* expr, bool allow_array_object) {
    if (expr == nullptr) {
        return errorType();
    }

    if (expr->kind == ast::ExprKind::Variable) {
        const auto* variable = static_cast<const ast::VariableExpr*>(expr);
        const auto* info = lookupVariable(variable->name);
        if (info == nullptr) {
            diagnostics_.reportError(variable->location,
                                     "use of undefined variable '" + variable->name + "'");
            return errorType();
        }
        if (info->type.isArray() && !allow_array_object) {
            diagnostics_.reportError(variable->location, "array variable '" + variable->name + "' is not assignable");
            return errorType();
        }
        return info->type;
    }

    if (expr->kind == ast::ExprKind::Unary) {
        const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
        if (unary->op != ast::UnaryOp::Dereference) {
            diagnostics_.reportError(expr->location, "expression is not assignable");
            return errorType();
        }
        ast::Type operand_type = decayArray(analyzeExpression(unary->operand.get()));
        if (isError(operand_type)) {
            return errorType();
        }
        if (operand_type.pointer_depth <= 0) {
            diagnostics_.reportError(unary->location, "cannot dereference non-pointer expression");
            return errorType();
        }
        --operand_type.pointer_depth;
        return operand_type;
    }

    if (expr->kind == ast::ExprKind::Index) {
        const auto* index = static_cast<const ast::IndexExpr*>(expr);
        ast::Type base_type = decayArray(analyzeExpression(index->base.get()));
        ast::Type index_type = decayArray(analyzeExpression(index->index.get()));
        if (!isError(index_type) && !sameType(index_type, intType())) {
            diagnostics_.reportError(index->index->location, "array subscript must be int");
        }
        if (isError(base_type)) {
            return errorType();
        }
        if (base_type.pointer_depth <= 0) {
            diagnostics_.reportError(index->base->location, "subscripted value is not an array or pointer");
            return errorType();
        }
        --base_type.pointer_depth;
        return base_type;
    }

    diagnostics_.reportError(expr->location, "expression is not assignable");
    return errorType();
}

ast::Type SemanticAnalyzer::analyzeExpression(const ast::Expr* expr) {
    if (expr == nullptr) {
        return errorType();
    }

    switch (expr->kind) {
        case ast::ExprKind::IntLiteral:
            return intType();
        case ast::ExprKind::Variable: {
            const auto* variable = static_cast<const ast::VariableExpr*>(expr);
            const auto* info = lookupVariable(variable->name);
            if (info == nullptr) {
                diagnostics_.reportError(
                    variable->location,
                    "use of undefined variable '" + variable->name + "'");
                return errorType();
            }
            return decayArray(info->type);
        }
        case ast::ExprKind::Unary: {
            const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
            ast::Type operand_type = decayArray(analyzeExpression(unary->operand.get()));
            if (isError(operand_type)) {
                return errorType();
            }

            switch (unary->op) {
                case ast::UnaryOp::Negate:
                case ast::UnaryOp::LogicalNot:
                    if (!sameType(operand_type, intType())) {
                        diagnostics_.reportError(unary->location, "unary operator requires int operand");
                        return errorType();
                    }
                    return intType();
                case ast::UnaryOp::AddressOf: {
                    ast::Type lvalue_type = analyzeLValue(unary->operand.get(), true);
                    if (isError(lvalue_type)) {
                        return errorType();
                    }
                    if (lvalue_type.isArray()) {
                        diagnostics_.reportError(unary->location, "cannot take address of array value in this subset");
                        return errorType();
                    }
                    ++lvalue_type.pointer_depth;
                    return lvalue_type;
                }
                case ast::UnaryOp::Dereference:
                    if (operand_type.pointer_depth <= 0) {
                        diagnostics_.reportError(unary->location, "cannot dereference non-pointer expression");
                        return errorType();
                    }
                    --operand_type.pointer_depth;
                    return operand_type;
            }
            return errorType();
        }
        case ast::ExprKind::Binary: {
            const auto* binary = static_cast<const ast::BinaryExpr*>(expr);
            ast::Type lhs_type = decayArray(analyzeExpression(binary->lhs.get()));
            ast::Type rhs_type = decayArray(analyzeExpression(binary->rhs.get()));
            if (isError(lhs_type) || isError(rhs_type)) {
                return errorType();
            }

            const bool lhs_int = sameType(lhs_type, intType());
            const bool rhs_int = sameType(rhs_type, intType());

            switch (binary->op) {
                case ast::BinaryOp::Add:
                    if (lhs_int && rhs_int) {
                        return intType();
                    }
                    if (lhs_type.pointer_depth > 0 && rhs_int) {
                        return lhs_type;
                    }
                    if (rhs_type.pointer_depth > 0 && lhs_int) {
                        return rhs_type;
                    }
                    diagnostics_.reportError(binary->location, "invalid operands to '+'");
                    return errorType();
                case ast::BinaryOp::Subtract:
                    if (lhs_int && rhs_int) {
                        return intType();
                    }
                    if (lhs_type.pointer_depth > 0 && rhs_int) {
                        return lhs_type;
                    }
                    if (lhs_type.pointer_depth > 0 && rhs_type.pointer_depth > 0 &&
                        sameType(lhs_type, rhs_type)) {
                        return intType();
                    }
                    diagnostics_.reportError(binary->location, "invalid operands to '-'");
                    return errorType();
                case ast::BinaryOp::Multiply:
                case ast::BinaryOp::Divide:
                case ast::BinaryOp::Modulo:
                case ast::BinaryOp::Less:
                case ast::BinaryOp::LessEqual:
                case ast::BinaryOp::Greater:
                case ast::BinaryOp::GreaterEqual:
                    if (!lhs_int || !rhs_int) {
                        diagnostics_.reportError(binary->location, "operator requires int operands");
                        return errorType();
                    }
                    return intType();
                case ast::BinaryOp::Equal:
                case ast::BinaryOp::NotEqual:
                    if (!sameType(lhs_type, rhs_type)) {
                        diagnostics_.reportError(binary->location,
                                                 "comparison operands must have matching types");
                        return errorType();
                    }
                    return intType();
                case ast::BinaryOp::LogicalAnd:
                case ast::BinaryOp::LogicalOr:
                    if (!isScalar(lhs_type) || !isScalar(rhs_type)) {
                        diagnostics_.reportError(binary->location, "logical operator requires scalar operands");
                        return errorType();
                    }
                    return intType();
            }
            return errorType();
        }
        case ast::ExprKind::Assign: {
            const auto* assign = static_cast<const ast::AssignExpr*>(expr);
            ast::Type target_type = decayArray(analyzeLValue(assign->target.get()));
            ast::Type value_type = decayArray(analyzeExpression(assign->value.get()));
            if (isError(target_type) || isError(value_type)) {
                return errorType();
            }
            if (!sameType(target_type, value_type)) {
                diagnostics_.reportError(assign->location,
                                         "assignment type mismatch (lhs is " + ast::typeToString(target_type) +
                                             ", rhs is " + ast::typeToString(value_type) + ")");
                return errorType();
            }
            return target_type;
        }
        case ast::ExprKind::Call: {
            const auto* call = static_cast<const ast::CallExpr*>(expr);
            std::vector<ast::Type> arg_types;
            arg_types.reserve(call->args.size());
            for (const auto& arg : call->args) {
                arg_types.push_back(decayArray(analyzeExpression(arg.get())));
            }

            const auto* function_info = lookupFunction(call->callee);
            if (function_info == nullptr) {
                diagnostics_.reportError(
                    call->location,
                    "call to undefined function '" + call->callee + "'");
                return errorType();
            }

            if (call->args.size() != function_info->arity) {
                std::ostringstream message;
                message << "arity mismatch for call to '" << call->callee
                        << "': expected " << function_info->arity
                        << " argument(s), got " << call->args.size();
                diagnostics_.reportError(call->location, message.str());
                return errorType();
            }

            for (std::size_t i = 0; i < arg_types.size(); ++i) {
                if (!isError(arg_types[i]) && !sameType(arg_types[i], function_info->parameter_types[i])) {
                    diagnostics_.reportError(call->args[i]->location,
                                             "call argument type mismatch for parameter " +
                                                 std::to_string(i + 1) + " of '" + call->callee + "'");
                }
            }

            return intType();
        }
        case ast::ExprKind::Index: {
            return decayArray(analyzeLValue(expr));
        }
    }

    return errorType();
}

bool SemanticAnalyzer::isError(const ast::Type& type) {
    return type.pointer_depth < 0;
}

ast::Type SemanticAnalyzer::errorType() {
    ast::Type type;
    type.pointer_depth = -1;
    return type;
}

ast::Type SemanticAnalyzer::intType() {
    return ast::Type{};
}

bool SemanticAnalyzer::sameType(const ast::Type& lhs, const ast::Type& rhs) {
    return lhs.pointer_depth == rhs.pointer_depth && lhs.array_size == rhs.array_size;
}

bool SemanticAnalyzer::isScalar(const ast::Type& type) {
    return !isError(type) && !type.isArray();
}

ast::Type SemanticAnalyzer::decayArray(ast::Type type) {
    if (type.isArray()) {
        type.array_size.reset();
        ++type.pointer_depth;
    }
    return type;
}

void SemanticAnalyzer::beginScope() {
    scopes_.push_back({});
}

void SemanticAnalyzer::endScope() {
    if (!scopes_.empty()) {
        scopes_.pop_back();
    }
}

bool SemanticAnalyzer::declareVariable(const std::string& name, const ast::Type& type,
                                       diag::SourceLocation location) {
    if (scopes_.empty()) {
        beginScope();
    }

    auto& scope = scopes_.back();
    if (scope.find(name) != scope.end()) {
        return false;
    }

    scope.emplace(name, VariableInfo{type, location});
    return true;
}

const SemanticAnalyzer::VariableInfo* SemanticAnalyzer::lookupVariable(const std::string& name) const {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end()) {
            return &found->second;
        }
    }
    return lookupGlobal(name);
}

const SemanticAnalyzer::VariableInfo* SemanticAnalyzer::lookupGlobal(const std::string& name) const {
    auto it = globals_.find(name);
    if (it == globals_.end()) {
        return nullptr;
    }
    return &it->second;
}

const SemanticAnalyzer::FunctionInfo* SemanticAnalyzer::lookupFunction(const std::string& name) const {
    auto it = functions_.find(name);
    if (it == functions_.end()) {
        return nullptr;
    }
    return &it->second;
}

}  // namespace mycc::sema
