#include "mycc/ir/lowering.h"

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <utility>

namespace mycc::ir {

namespace {

class LoweringContext final {
public:
    Program lower(const ast::Program& ast_program) {
        program_.globals.clear();
        program_.functions.clear();
        global_symbols_.clear();

        lowerGlobals(ast_program);
        for (const auto& function : ast_program.functions) {
            lowerFunction(function);
        }
        return std::move(program_);
    }

private:
    struct SymbolInfo {
        enum class Kind {
            ScalarTemp,
            ArrayStackObject,
            GlobalObject
        };

        Kind kind = Kind::ScalarTemp;
        int id = -1;
        ast::Type type{};
    };

    struct LoopTargets {
        int continue_target = -1;
        int break_target = -1;
    };

    static bool isIntType(const ast::Type& type) {
        return type.pointer_depth == 0 && !type.array_size.has_value();
    }

    static bool isPointerType(const ast::Type& type) {
        return type.pointer_depth > 0;
    }

    static ast::Type decayArray(ast::Type type) {
        if (type.array_size.has_value()) {
            type.array_size.reset();
            ++type.pointer_depth;
        }
        return type;
    }

    static std::optional<std::int32_t> evaluateConstExpr(const ast::Expr* expr) {
        if (expr == nullptr) {
            return std::nullopt;
        }
        if (expr->kind == ast::ExprKind::IntLiteral) {
            return static_cast<const ast::IntLiteralExpr*>(expr)->value;
        }
        if (expr->kind == ast::ExprKind::Unary) {
            const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
            const auto operand = evaluateConstExpr(unary->operand.get());
            if (!operand.has_value()) {
                return std::nullopt;
            }
            if (unary->op == ast::UnaryOp::Negate) {
                return -operand.value();
            }
            if (unary->op == ast::UnaryOp::LogicalNot) {
                return operand.value() == 0 ? 1 : 0;
            }
        }
        return std::nullopt;
    }

    void lowerGlobals(const ast::Program& ast_program) {
        for (const auto& global : ast_program.globals) {
            GlobalObject object;
            object.name = global.name;
            if (global.type.array_size.has_value()) {
                object.size_bytes = static_cast<int>(global.type.array_size.value()) * 4;
            } else {
                object.size_bytes = 4;
                if (global.initializer) {
                    const auto init = evaluateConstExpr(global.initializer.get());
                    if (init.has_value()) {
                        object.has_word_initializer = true;
                        object.word_initializer = init.value();
                    }
                }
            }

            const int object_id = static_cast<int>(program_.globals.size());
            program_.globals.push_back(object);
            global_symbols_[global.name] = SymbolInfo{SymbolInfo::Kind::GlobalObject, object_id, global.type};
        }
    }

    void lowerFunction(const ast::Function& ast_function) {
        program_.functions.push_back(Function{});
        current_function_ = &program_.functions.back();
        current_function_->name = ast_function.name;
        current_function_->entry_block = createBlock();
        switchToBlock(current_function_->entry_block);
        next_temp_ = 0;
        scopes_.clear();
        loop_targets_.clear();

        beginScope();
        for (const auto& parameter : ast_function.parameters) {
            const int param_temp = newTemp();
            current_function_->parameter_temps.push_back(param_temp);
            declareVariable(parameter.name,
                            SymbolInfo{SymbolInfo::Kind::ScalarTemp, param_temp, decayArray(parameter.type)});
        }

        if (ast_function.body) {
            for (const auto& statement : ast_function.body->statements) {
                if (isCurrentBlockTerminated()) {
                    switchToBlock(createBlock());
                }
                lowerStatement(statement.get());
            }
        }

        if (!isCurrentBlockTerminated()) {
            setTerminator(ReturnTerminator{Value::constant(0)});
        }

        endScope();
    }

    void lowerStatement(const ast::Stmt* stmt) {
        if (stmt == nullptr) {
            return;
        }

        switch (stmt->kind) {
            case ast::StmtKind::Expr: {
                const auto* expr_stmt = static_cast<const ast::ExprStmt*>(stmt);
                if (expr_stmt->expr) {
                    (void)lowerExpression(expr_stmt->expr.get());
                }
                return;
            }
            case ast::StmtKind::VarDecl: {
                const auto* var_decl = static_cast<const ast::VarDeclStmt*>(stmt);
                if (var_decl->type.isArray()) {
                    const std::int32_t count = var_decl->type.array_size.value_or(1);
                    const int object_id = createStackObject(static_cast<int>(count * 4));
                    declareVariable(var_decl->name,
                                    SymbolInfo{SymbolInfo::Kind::ArrayStackObject, object_id, var_decl->type});
                    return;
                }

                const int variable_temp = newTemp();
                declareVariable(var_decl->name,
                                SymbolInfo{SymbolInfo::Kind::ScalarTemp, variable_temp, var_decl->type});
                if (var_decl->initializer) {
                    const Value init_value = lowerExpression(var_decl->initializer.get());
                    emitInstruction(CopyInst{variable_temp, init_value});
                }
                return;
            }
            case ast::StmtKind::Block: {
                const auto* block = static_cast<const ast::BlockStmt*>(stmt);
                beginScope();
                for (const auto& child : block->statements) {
                    if (isCurrentBlockTerminated()) {
                        switchToBlock(createBlock());
                    }
                    lowerStatement(child.get());
                }
                endScope();
                return;
            }
            case ast::StmtKind::If: {
                const auto* if_stmt = static_cast<const ast::IfStmt*>(stmt);
                const Value cond = lowerExpression(if_stmt->condition.get());
                const int then_block = createBlock();
                const int merge_block = createBlock();
                const int else_block = if_stmt->else_branch ? createBlock() : merge_block;

                setTerminator(BranchTerminator{cond, then_block, else_block});

                switchToBlock(then_block);
                lowerStatement(if_stmt->then_branch.get());
                if (!isCurrentBlockTerminated()) {
                    setTerminator(JumpTerminator{merge_block});
                }

                if (if_stmt->else_branch) {
                    switchToBlock(else_block);
                    lowerStatement(if_stmt->else_branch.get());
                    if (!isCurrentBlockTerminated()) {
                        setTerminator(JumpTerminator{merge_block});
                    }
                }

                switchToBlock(merge_block);
                return;
            }
            case ast::StmtKind::While: {
                const auto* while_stmt = static_cast<const ast::WhileStmt*>(stmt);
                const int cond_block = createBlock();
                const int body_block = createBlock();
                const int exit_block = createBlock();

                setTerminator(JumpTerminator{cond_block});

                switchToBlock(cond_block);
                const Value cond = lowerExpression(while_stmt->condition.get());
                setTerminator(BranchTerminator{cond, body_block, exit_block});

                loop_targets_.push_back(LoopTargets{cond_block, exit_block});
                switchToBlock(body_block);
                lowerStatement(while_stmt->body.get());
                if (!isCurrentBlockTerminated()) {
                    setTerminator(JumpTerminator{cond_block});
                }
                loop_targets_.pop_back();

                switchToBlock(exit_block);
                return;
            }
            case ast::StmtKind::For: {
                const auto* for_stmt = static_cast<const ast::ForStmt*>(stmt);
                beginScope();
                if (for_stmt->init) {
                    lowerStatement(for_stmt->init.get());
                }

                const int cond_block = createBlock();
                const int body_block = createBlock();
                const int update_block = createBlock();
                const int exit_block = createBlock();

                if (!isCurrentBlockTerminated()) {
                    setTerminator(JumpTerminator{cond_block});
                }

                switchToBlock(cond_block);
                const Value cond = for_stmt->condition ? lowerExpression(for_stmt->condition.get())
                                                       : Value::constant(1);
                setTerminator(BranchTerminator{cond, body_block, exit_block});

                loop_targets_.push_back(LoopTargets{update_block, exit_block});
                switchToBlock(body_block);
                lowerStatement(for_stmt->body.get());
                if (!isCurrentBlockTerminated()) {
                    setTerminator(JumpTerminator{update_block});
                }
                loop_targets_.pop_back();

                switchToBlock(update_block);
                if (for_stmt->update) {
                    (void)lowerExpression(for_stmt->update.get());
                }
                if (!isCurrentBlockTerminated()) {
                    setTerminator(JumpTerminator{cond_block});
                }

                switchToBlock(exit_block);
                endScope();
                return;
            }
            case ast::StmtKind::Return: {
                const auto* return_stmt = static_cast<const ast::ReturnStmt*>(stmt);
                const Value return_value = return_stmt->value ? lowerExpression(return_stmt->value.get())
                                                              : Value::constant(0);
                setTerminator(ReturnTerminator{return_value});
                return;
            }
            case ast::StmtKind::Break: {
                if (!loop_targets_.empty()) {
                    setTerminator(JumpTerminator{loop_targets_.back().break_target});
                }
                return;
            }
            case ast::StmtKind::Continue: {
                if (!loop_targets_.empty()) {
                    setTerminator(JumpTerminator{loop_targets_.back().continue_target});
                }
                return;
            }
        }
    }

    Value lowerExpression(const ast::Expr* expr) {
        switch (expr->kind) {
            case ast::ExprKind::IntLiteral: {
                const auto* literal = static_cast<const ast::IntLiteralExpr*>(expr);
                return Value::constant(literal->value);
            }
            case ast::ExprKind::Variable: {
                const auto* variable = static_cast<const ast::VariableExpr*>(expr);
                const auto* symbol = lookupVariable(variable->name);
                if (symbol == nullptr) {
                    return Value::constant(0);
                }

                if (symbol->kind == SymbolInfo::Kind::ScalarTemp) {
                    return Value::temp(symbol->id);
                }
                if (symbol->kind == SymbolInfo::Kind::ArrayStackObject) {
                    const int dst = newTemp();
                    emitInstruction(AddressOfStackObjectInst{dst, symbol->id});
                    return Value::temp(dst);
                }

                if (symbol->type.isArray()) {
                    const int dst = newTemp();
                    emitInstruction(AddressOfGlobalInst{dst, program_.globals[symbol->id].name});
                    return Value::temp(dst);
                }

                const int addr = newTemp();
                emitInstruction(AddressOfGlobalInst{addr, program_.globals[symbol->id].name});
                const int dst = newTemp();
                emitInstruction(LoadInst{dst, Value::temp(addr)});
                return Value::temp(dst);
            }
            case ast::ExprKind::Unary: {
                const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
                if (unary->op == ast::UnaryOp::AddressOf) {
                    return lowerAddress(unary->operand.get());
                }
                if (unary->op == ast::UnaryOp::Dereference) {
                    const Value addr = lowerExpression(unary->operand.get());
                    const int dst = newTemp();
                    emitInstruction(LoadInst{dst, addr});
                    return Value::temp(dst);
                }

                const Value operand = lowerExpression(unary->operand.get());
                const int dst = newTemp();
                const auto ir_op = unary->op == ast::UnaryOp::Negate ? UnaryOp::Negate : UnaryOp::LogicalNot;
                emitInstruction(UnaryInst{dst, ir_op, operand});
                return Value::temp(dst);
            }
            case ast::ExprKind::Binary: {
                const auto* binary = static_cast<const ast::BinaryExpr*>(expr);
                if (binary->op == ast::BinaryOp::LogicalAnd) {
                    return lowerLogicalAnd(binary);
                }
                if (binary->op == ast::BinaryOp::LogicalOr) {
                    return lowerLogicalOr(binary);
                }

                const ast::Type lhs_type = decayArray(expressionType(binary->lhs.get()));
                const ast::Type rhs_type = decayArray(expressionType(binary->rhs.get()));
                const Value lhs = lowerExpression(binary->lhs.get());
                const Value rhs = lowerExpression(binary->rhs.get());

                if (binary->op == ast::BinaryOp::Add) {
                    if (isPointerType(lhs_type) && isIntType(rhs_type)) {
                        return emitBinaryValue(BinaryOp::Add, lhs, scaleIndexByWord(rhs));
                    }
                    if (isPointerType(rhs_type) && isIntType(lhs_type)) {
                        return emitBinaryValue(BinaryOp::Add, rhs, scaleIndexByWord(lhs));
                    }
                }
                if (binary->op == ast::BinaryOp::Subtract) {
                    if (isPointerType(lhs_type) && isIntType(rhs_type)) {
                        return emitBinaryValue(BinaryOp::Subtract, lhs, scaleIndexByWord(rhs));
                    }
                    if (isPointerType(lhs_type) && isPointerType(rhs_type)) {
                        const Value byte_diff = emitBinaryValue(BinaryOp::Subtract, lhs, rhs);
                        return emitBinaryValue(BinaryOp::Divide, byte_diff, Value::constant(4));
                    }
                }

                return emitBinaryValue(mapBinaryOp(binary->op), lhs, rhs);
            }
            case ast::ExprKind::Assign: {
                const auto* assign = static_cast<const ast::AssignExpr*>(expr);
                const Value rhs_value = lowerExpression(assign->value.get());

                if (assign->target->kind == ast::ExprKind::Variable) {
                    const auto* variable = static_cast<const ast::VariableExpr*>(assign->target.get());
                    const auto* symbol = lookupVariable(variable->name);
                    if (symbol != nullptr && symbol->kind == SymbolInfo::Kind::ScalarTemp) {
                        emitInstruction(CopyInst{symbol->id, rhs_value});
                        return Value::temp(symbol->id);
                    }
                }

                const Value address = lowerAddress(assign->target.get());
                emitInstruction(StoreInst{address, rhs_value});
                return rhs_value;
            }
            case ast::ExprKind::Call: {
                const auto* call = static_cast<const ast::CallExpr*>(expr);
                std::vector<Value> args;
                args.reserve(call->args.size());
                for (const auto& arg : call->args) {
                    args.push_back(lowerExpression(arg.get()));
                }

                const int dst = newTemp();
                emitInstruction(CallInst{dst, call->callee, std::move(args)});
                return Value::temp(dst);
            }
            case ast::ExprKind::Index: {
                const Value address = lowerAddress(expr);
                const int dst = newTemp();
                emitInstruction(LoadInst{dst, address});
                return Value::temp(dst);
            }
        }

        return Value::constant(0);
    }

    Value lowerAddress(const ast::Expr* expr) {
        if (expr->kind == ast::ExprKind::Variable) {
            const auto* variable = static_cast<const ast::VariableExpr*>(expr);
            const auto* symbol = lookupVariable(variable->name);
            if (symbol == nullptr) {
                return Value::constant(0);
            }

            const int dst = newTemp();
            if (symbol->kind == SymbolInfo::Kind::ScalarTemp) {
                emitInstruction(AddressOfTempInst{dst, symbol->id});
            } else if (symbol->kind == SymbolInfo::Kind::ArrayStackObject) {
                emitInstruction(AddressOfStackObjectInst{dst, symbol->id});
            } else {
                emitInstruction(AddressOfGlobalInst{dst, program_.globals[symbol->id].name});
            }
            return Value::temp(dst);
        }

        if (expr->kind == ast::ExprKind::Unary) {
            const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
            if (unary->op == ast::UnaryOp::Dereference) {
                return lowerExpression(unary->operand.get());
            }
        }

        if (expr->kind == ast::ExprKind::Index) {
            const auto* index_expr = static_cast<const ast::IndexExpr*>(expr);
            const Value base = lowerExpression(index_expr->base.get());
            const Value index = lowerExpression(index_expr->index.get());
            const Value scaled = scaleIndexByWord(index);
            return emitBinaryValue(BinaryOp::Add, base, scaled);
        }

        return Value::constant(0);
    }

    ast::Type lvalueType(const ast::Expr* expr) const {
        if (expr == nullptr) {
            return ast::Type{};
        }
        if (expr->kind == ast::ExprKind::Variable) {
            const auto* variable = static_cast<const ast::VariableExpr*>(expr);
            const auto* symbol = lookupVariable(variable->name);
            return symbol ? symbol->type : ast::Type{};
        }
        if (expr->kind == ast::ExprKind::Unary) {
            const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
            if (unary->op == ast::UnaryOp::Dereference) {
                ast::Type type = decayArray(expressionType(unary->operand.get()));
                if (type.pointer_depth > 0) {
                    --type.pointer_depth;
                }
                return type;
            }
        }
        if (expr->kind == ast::ExprKind::Index) {
            const auto* index = static_cast<const ast::IndexExpr*>(expr);
            ast::Type base = decayArray(expressionType(index->base.get()));
            if (base.pointer_depth > 0) {
                --base.pointer_depth;
            }
            return base;
        }
        return ast::Type{};
    }

    ast::Type expressionType(const ast::Expr* expr) const {
        if (expr == nullptr) {
            return ast::Type{};
        }

        switch (expr->kind) {
            case ast::ExprKind::IntLiteral:
                return ast::Type{};
            case ast::ExprKind::Variable: {
                const auto* variable = static_cast<const ast::VariableExpr*>(expr);
                const auto* symbol = lookupVariable(variable->name);
                if (symbol == nullptr) {
                    return ast::Type{};
                }
                return decayArray(symbol->type);
            }
            case ast::ExprKind::Unary: {
                const auto* unary = static_cast<const ast::UnaryExpr*>(expr);
                if (unary->op == ast::UnaryOp::AddressOf) {
                    ast::Type type = lvalueType(unary->operand.get());
                    ++type.pointer_depth;
                    type.array_size.reset();
                    return type;
                }
                if (unary->op == ast::UnaryOp::Dereference) {
                    ast::Type type = decayArray(expressionType(unary->operand.get()));
                    if (type.pointer_depth > 0) {
                        --type.pointer_depth;
                    }
                    return type;
                }
                return ast::Type{};
            }
            case ast::ExprKind::Binary: {
                const auto* binary = static_cast<const ast::BinaryExpr*>(expr);
                ast::Type lhs = decayArray(expressionType(binary->lhs.get()));
                ast::Type rhs = decayArray(expressionType(binary->rhs.get()));
                if (binary->op == ast::BinaryOp::Add) {
                    if (isPointerType(lhs) && isIntType(rhs)) {
                        return lhs;
                    }
                    if (isPointerType(rhs) && isIntType(lhs)) {
                        return rhs;
                    }
                    return ast::Type{};
                }
                if (binary->op == ast::BinaryOp::Subtract) {
                    if (isPointerType(lhs) && isIntType(rhs)) {
                        return lhs;
                    }
                    if (isPointerType(lhs) && isPointerType(rhs)) {
                        return ast::Type{};
                    }
                    return ast::Type{};
                }
                return ast::Type{};
            }
            case ast::ExprKind::Assign:
                return decayArray(lvalueType(static_cast<const ast::AssignExpr*>(expr)->target.get()));
            case ast::ExprKind::Call:
                return ast::Type{};
            case ast::ExprKind::Index:
                return decayArray(lvalueType(expr));
        }
        return ast::Type{};
    }

    Value scaleIndexByWord(const Value& index) {
        if (index.kind == Value::Kind::Constant) {
            return Value::constant(index.constant_value * 4);
        }

        const Value doubled = emitBinaryValue(BinaryOp::Add, index, index);
        return emitBinaryValue(BinaryOp::Add, doubled, doubled);
    }

    Value emitBinaryValue(BinaryOp op, const Value& lhs, const Value& rhs) {
        const int dst = newTemp();
        emitInstruction(BinaryInst{dst, op, lhs, rhs});
        return Value::temp(dst);
    }

    Value lowerLogicalAnd(const ast::BinaryExpr* expr) {
        const int result_temp = newTemp();
        const int rhs_block = createBlock();
        const int lhs_false_block = createBlock();
        const int rhs_true_block = createBlock();
        const int rhs_false_block = createBlock();
        const int merge_block = createBlock();

        const Value lhs = lowerExpression(expr->lhs.get());
        setTerminator(BranchTerminator{lhs, rhs_block, lhs_false_block});

        switchToBlock(lhs_false_block);
        emitInstruction(LoadConstInst{result_temp, 0});
        setTerminator(JumpTerminator{merge_block});

        switchToBlock(rhs_block);
        const Value rhs = lowerExpression(expr->rhs.get());
        setTerminator(BranchTerminator{rhs, rhs_true_block, rhs_false_block});

        switchToBlock(rhs_true_block);
        emitInstruction(LoadConstInst{result_temp, 1});
        setTerminator(JumpTerminator{merge_block});

        switchToBlock(rhs_false_block);
        emitInstruction(LoadConstInst{result_temp, 0});
        setTerminator(JumpTerminator{merge_block});

        switchToBlock(merge_block);
        return Value::temp(result_temp);
    }

    Value lowerLogicalOr(const ast::BinaryExpr* expr) {
        const int result_temp = newTemp();
        const int lhs_true_block = createBlock();
        const int rhs_block = createBlock();
        const int rhs_true_block = createBlock();
        const int rhs_false_block = createBlock();
        const int merge_block = createBlock();

        const Value lhs = lowerExpression(expr->lhs.get());
        setTerminator(BranchTerminator{lhs, lhs_true_block, rhs_block});

        switchToBlock(lhs_true_block);
        emitInstruction(LoadConstInst{result_temp, 1});
        setTerminator(JumpTerminator{merge_block});

        switchToBlock(rhs_block);
        const Value rhs = lowerExpression(expr->rhs.get());
        setTerminator(BranchTerminator{rhs, rhs_true_block, rhs_false_block});

        switchToBlock(rhs_true_block);
        emitInstruction(LoadConstInst{result_temp, 1});
        setTerminator(JumpTerminator{merge_block});

        switchToBlock(rhs_false_block);
        emitInstruction(LoadConstInst{result_temp, 0});
        setTerminator(JumpTerminator{merge_block});

        switchToBlock(merge_block);
        return Value::temp(result_temp);
    }

    static BinaryOp mapBinaryOp(ast::BinaryOp op) {
        switch (op) {
            case ast::BinaryOp::Add: return BinaryOp::Add;
            case ast::BinaryOp::Subtract: return BinaryOp::Subtract;
            case ast::BinaryOp::Multiply: return BinaryOp::Multiply;
            case ast::BinaryOp::Divide: return BinaryOp::Divide;
            case ast::BinaryOp::Modulo: return BinaryOp::Modulo;
            case ast::BinaryOp::Less: return BinaryOp::Less;
            case ast::BinaryOp::LessEqual: return BinaryOp::LessEqual;
            case ast::BinaryOp::Greater: return BinaryOp::Greater;
            case ast::BinaryOp::GreaterEqual: return BinaryOp::GreaterEqual;
            case ast::BinaryOp::Equal: return BinaryOp::Equal;
            case ast::BinaryOp::NotEqual: return BinaryOp::NotEqual;
            case ast::BinaryOp::LogicalAnd:
            case ast::BinaryOp::LogicalOr:
                return BinaryOp::Add;
        }
        return BinaryOp::Add;
    }

    void beginScope() {
        scopes_.push_back({});
    }

    void endScope() {
        if (!scopes_.empty()) {
            scopes_.pop_back();
        }
    }

    void declareVariable(const std::string& name, const SymbolInfo& info) {
        if (scopes_.empty()) {
            beginScope();
        }
        scopes_.back()[name] = info;
    }

    const SymbolInfo* lookupVariable(const std::string& name) const {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            const auto found = it->find(name);
            if (found != it->end()) {
                return &found->second;
            }
        }
        auto global = global_symbols_.find(name);
        if (global == global_symbols_.end()) {
            return nullptr;
        }
        return &global->second;
    }

    int newTemp() {
        return next_temp_++;
    }

    int createStackObject(int size_bytes) {
        const int id = static_cast<int>(current_function_->stack_objects.size());
        current_function_->stack_objects.push_back(StackObject{id, size_bytes});
        return id;
    }

    int createBlock() {
        const int id = static_cast<int>(current_function_->blocks.size());
        current_function_->blocks.push_back(BasicBlock{id, {}, std::nullopt});
        return id;
    }

    void switchToBlock(int block_id) {
        current_block_ = block_id;
    }

    BasicBlock& currentBlock() {
        return current_function_->blocks[current_block_];
    }

    [[nodiscard]] bool isCurrentBlockTerminated() const {
        return current_function_->blocks[current_block_].terminator.has_value();
    }

    void emitInstruction(Instruction instruction) {
        currentBlock().instructions.push_back(std::move(instruction));
    }

    void setTerminator(Terminator terminator) {
        if (!currentBlock().terminator.has_value()) {
            currentBlock().terminator = std::move(terminator);
        }
    }

    Program program_;
    std::unordered_map<std::string, SymbolInfo> global_symbols_;
    Function* current_function_ = nullptr;
    int current_block_ = -1;
    int next_temp_ = 0;
    std::vector<std::unordered_map<std::string, SymbolInfo>> scopes_;
    std::vector<LoopTargets> loop_targets_;
};

}  // namespace

Program IrLowerer::lower(const ast::Program& ast_program) {
    LoweringContext context;
    return context.lower(ast_program);
}

}  // namespace mycc::ir

