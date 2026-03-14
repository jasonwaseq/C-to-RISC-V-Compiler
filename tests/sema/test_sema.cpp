#include <cstdlib>
#include <iostream>
#include <string>

#include "mycc/common/diagnostic.h"
#include "mycc/lexer/lexer.h"
#include "mycc/parser/parser.h"
#include "mycc/sema/sema.h"

namespace {

struct TestResult {
    int passed = 0;
    int failed = 0;
};

void expect(bool condition, const std::string& message, TestResult& result) {
    if (condition) {
        ++result.passed;
    } else {
        ++result.failed;
        std::cerr << "FAIL: " << message << "\n";
    }
}

mycc::diag::DiagnosticEngine analyzeProgram(const std::string& source) {
    mycc::diag::DiagnosticEngine diagnostics;
    mycc::lexer::Lexer lexer(source, diagnostics);
    const auto tokens = lexer.tokenize();
    mycc::parser::Parser parser(tokens, diagnostics);
    auto program = parser.parseProgram();

    if (!diagnostics.hasErrors()) {
        mycc::sema::SemanticAnalyzer analyzer(diagnostics);
        analyzer.analyze(program);
    }

    return diagnostics;
}

bool hasMessageContaining(const mycc::diag::DiagnosticEngine& diagnostics, const std::string& needle) {
    for (const auto& entry : diagnostics.diagnostics()) {
        if (entry.message.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool hasFormattedContaining(const mycc::diag::DiagnosticEngine& diagnostics, const std::string& file_name,
                           const std::string& source, const std::string& needle) {
    return diagnostics.formatAll(file_name, source).find(needle) != std::string::npos;
}

void testValidProgramPasses(TestResult& result) {
    const std::string source =
        "int add(int a, int b) {\n"
        "  return a + b;\n"
        "}\n"
        "int main() {\n"
        "  int x = add(1, 2);\n"
        "  int y = 0;\n"
        "  for (y = 0; y < 3; y = y + 1) {\n"
        "    x = x + y;\n"
        "  }\n"
        "  return x;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(!diagnostics.hasErrors(), "valid program should pass semantic analysis", result);
}

void testUndefinedVariableFails(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x = y + 1;\n"
        "  return x;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "undefined variable should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "undefined variable 'y'"),
           "should report undefined variable name", result);
}

void testDuplicateLocalDeclarationFails(TestResult& result) {
    const std::string source =
        "int main(int a) {\n"
        "  int a = 3;\n"
        "  return a;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "duplicate declaration should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "duplicate variable declaration 'a'"),
           "should report duplicate variable declaration", result);
}

void testUndefinedFunctionFails(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x = missing(1);\n"
        "  return x;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "undefined function call should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "undefined function 'missing'"),
           "should report undefined function", result);
}

void testArityMismatchFails(TestResult& result) {
    const std::string source =
        "int add(int a, int b) { return a + b; }\n"
        "int main() {\n"
        "  return add(1);\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "arity mismatch should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "arity mismatch for call to 'add'"),
           "should report arity mismatch", result);
}

void testDuplicateFunctionDefinitionFails(TestResult& result) {
    const std::string source =
        "int main() { return 0; }\n"
        "int main() { return 1; }\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "duplicate function names should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "duplicate function definition 'main'"),
           "should report duplicate function definition", result);
}

void testReturnWithoutValueFails(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  return;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "return without value should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "must return an int value"),
           "should report missing int return value", result);
}

void testBreakOutsideLoopFails(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  break;\n"
        "  return 0;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "break outside loop should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "'break' statement is only valid inside loops"),
           "should report invalid break usage", result);
    expect(hasFormattedContaining(diagnostics, "test.c", source, "  |   ^"),
           "formatted diagnostics should include a caret marker", result);
}

void testContinueOutsideLoopFails(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  continue;\n"
        "  return 0;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "continue outside loop should fail semantic analysis", result);
    expect(hasMessageContaining(diagnostics, "'continue' statement is only valid inside loops"),
           "should report invalid continue usage", result);
}

void testBreakAndContinueInsideLoopPass(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int i = 0;\n"
        "  int sum = 0;\n"
        "  while (i < 10) {\n"
        "    i = i + 1;\n"
        "    if (i == 3) { continue; }\n"
        "    if (i == 8) { break; }\n"
        "    sum = sum + i;\n"
        "  }\n"
        "  return sum;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(!diagnostics.hasErrors(), "break/continue inside loops should pass semantic analysis", result);
}

void testArrayPointerProgramPasses(TestResult& result) {
    const std::string source =
        "int pick(int* p, int idx) {\n"
        "  return p[idx];\n"
        "}\n"
        "int main() {\n"
        "  int arr[4];\n"
        "  int *p;\n"
        "  arr[0] = 3;\n"
        "  arr[1] = 5;\n"
        "  p = &arr[0];\n"
        "  return pick(p, 1) + *p;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(!diagnostics.hasErrors(), "array/pointer program should pass semantic analysis", result);
}

void testPointerAssignmentMismatchFails(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int *p;\n"
        "  int x = 4;\n"
        "  p = x;\n"
        "  return 0;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "pointer/int assignment mismatch should fail", result);
    expect(hasMessageContaining(diagnostics, "assignment type mismatch"),
           "should report assignment type mismatch", result);
}

void testArrayInitializerRejected(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int arr[3] = 1;\n"
        "  return 0;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "array initializer should be rejected in this subset", result);
    expect(hasMessageContaining(diagnostics, "array initializers are not supported"),
           "should report unsupported array initializer", result);
}

void testArrayObjectAssignmentRejected(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int a[2];\n"
        "  int b[2];\n"
        "  a = b;\n"
        "  return 0;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "array object assignment should be rejected", result);
    expect(hasMessageContaining(diagnostics, "is not assignable"),
           "should report array as non-assignable lvalue", result);
}

void testGlobalVariableProgramPasses(TestResult& result) {
    const std::string source =
        "int g = 9;\n"
        "int arr[2];\n"
        "int main() {\n"
        "  arr[0] = g;\n"
        "  return arr[0];\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(!diagnostics.hasErrors(), "global variable program should pass semantic analysis", result);
}

void testFunctionGlobalNameConflictFails(TestResult& result) {
    const std::string source =
        "int same;\n"
        "int same() { return 0; }\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "function/global name conflict should fail", result);
    expect(hasMessageContaining(diagnostics, "conflicts with a global variable"),
           "should report function/global naming conflict", result);
}

void testGlobalInitializerMustBeConstantFails(TestResult& result) {
    const std::string source =
        "int seed;\n"
        "int g = seed + 1;\n"
        "int main() { return g; }\n";

    const auto diagnostics = analyzeProgram(source);
    expect(diagnostics.hasErrors(), "non-constant global initializer should fail", result);
    expect(hasMessageContaining(diagnostics, "global initializer must be an integer constant expression"),
           "should report constant-initializer requirement", result);
}

void testPointerDifferencePasses(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int arr[4];\n"
        "  int *a = &arr[3];\n"
        "  int *b = &arr[1];\n"
        "  return a - b;\n"
        "}\n";

    const auto diagnostics = analyzeProgram(source);
    expect(!diagnostics.hasErrors(), "pointer subtraction with matching pointer types should pass", result);
}

}  // namespace

int main() {
    TestResult result;

    testValidProgramPasses(result);
    testUndefinedVariableFails(result);
    testDuplicateLocalDeclarationFails(result);
    testUndefinedFunctionFails(result);
    testArityMismatchFails(result);
    testDuplicateFunctionDefinitionFails(result);
    testReturnWithoutValueFails(result);
    testBreakOutsideLoopFails(result);
    testContinueOutsideLoopFails(result);
    testBreakAndContinueInsideLoopPass(result);
    testArrayPointerProgramPasses(result);
    testPointerAssignmentMismatchFails(result);
    testArrayInitializerRejected(result);
    testArrayObjectAssignmentRejected(result);
    testGlobalVariableProgramPasses(result);
    testFunctionGlobalNameConflictFails(result);
    testGlobalInitializerMustBeConstantFails(result);
    testPointerDifferencePasses(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
