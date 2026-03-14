#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "mycc/ast/ast.h"
#include "mycc/common/diagnostic.h"

namespace mycc::sema {

class SemanticAnalyzer {
public:
    explicit SemanticAnalyzer(diag::DiagnosticEngine& diagnostics);

    void analyze(const ast::Program& program);

private:
    struct FunctionInfo {
        std::size_t arity = 0;
        std::vector<ast::Type> parameter_types;
        diag::SourceLocation location{};
    };

    struct VariableInfo {
        ast::Type type{};
        diag::SourceLocation location{};
    };

    void collectFunctionSignatures(const ast::Program& program);
    void collectGlobalVariables(const ast::Program& program);
    void analyzeGlobalInitializers(const ast::Program& program);
    void analyzeFunction(const ast::Function& function);
    void analyzeStatement(const ast::Stmt* stmt);
    ast::Type analyzeLValue(const ast::Expr* expr, bool allow_array_object = false);
    ast::Type analyzeExpression(const ast::Expr* expr);

    static bool isError(const ast::Type& type);
    static ast::Type errorType();
    static ast::Type intType();
    static bool sameType(const ast::Type& lhs, const ast::Type& rhs);
    static bool isScalar(const ast::Type& type);
    static ast::Type decayArray(ast::Type type);

    void beginScope();
    void endScope();
    bool declareVariable(const std::string& name, const ast::Type& type, diag::SourceLocation location);
    const VariableInfo* lookupVariable(const std::string& name) const;
    const VariableInfo* lookupGlobal(const std::string& name) const;
    const FunctionInfo* lookupFunction(const std::string& name) const;

    diag::DiagnosticEngine& diagnostics_;
    std::unordered_map<std::string, FunctionInfo> functions_;
    std::unordered_map<std::string, VariableInfo> globals_;
    std::vector<std::unordered_map<std::string, VariableInfo>> scopes_;
    std::string current_function_;
    std::size_t loop_depth_ = 0;
};

}  // namespace mycc::sema
