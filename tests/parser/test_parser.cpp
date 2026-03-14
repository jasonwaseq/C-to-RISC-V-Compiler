#include <cstdlib>
#include <iostream>
#include <string>

#include "mycc/ast/ast_printer.h"
#include "mycc/common/diagnostic.h"
#include "mycc/lexer/lexer.h"
#include "mycc/parser/parser.h"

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

mycc::ast::Program parseProgram(const std::string& source, mycc::diag::DiagnosticEngine& diagnostics) {
    mycc::lexer::Lexer lexer(source, diagnostics);
    const auto tokens = lexer.tokenize();
    mycc::parser::Parser parser(tokens, diagnostics);
    return parser.parseProgram();
}

void testExpressionPrecedence(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    auto program = parseProgram("int main(){return 1 + 2 * 3;}", diagnostics);

    expect(!diagnostics.hasErrors(), "precedence program should parse cleanly", result);
    const std::string dump = mycc::ast::printProgram(program);
    const auto add_pos = dump.find("Binary Add");
    const auto mul_pos = dump.find("Binary Multiply");
    expect(add_pos != std::string::npos, "AST should include add operation", result);
    expect(mul_pos != std::string::npos, "AST should include multiply operation", result);
    expect(add_pos < mul_pos, "multiply should be nested under add in AST print order", result);
}

void testControlFlowAndCalls(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const std::string source =
        "int add(int a, int b) { return a + b; }\n"
        "int main() {\n"
        "  int i = 0;\n"
        "  int acc = 0;\n"
        "  for (i = 0; i < 3; i = i + 1) {\n"
        "    if (i % 2 == 0) { acc = add(acc, i); } else { acc = acc + 1; }\n"
        "  }\n"
        "  return acc;\n"
        "}\n";

    auto program = parseProgram(source, diagnostics);
    expect(!diagnostics.hasErrors(), "control-flow program should parse cleanly", result);
    expect(program.functions.size() == 2, "should parse two function definitions", result);

    const std::string dump = mycc::ast::printProgram(program);
    expect(dump.find("For") != std::string::npos, "AST should include for statement", result);
    expect(dump.find("If") != std::string::npos, "AST should include if statement", result);
    expect(dump.find("Call add") != std::string::npos, "AST should include add call", result);
}

void testAssignmentAssociativity(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const std::string source =
        "int main() {\n"
        "  int a;\n"
        "  int b;\n"
        "  a = b = 3;\n"
        "  return a;\n"
        "}\n";

    auto program = parseProgram(source, diagnostics);
    expect(!diagnostics.hasErrors(), "assignment chain should parse cleanly", result);

    const std::string dump = mycc::ast::printProgram(program);
    const auto assign_pos = dump.find("Assign");
    const auto variable_a_pos = dump.find("Variable a");
    const auto variable_b_pos = dump.find("Variable b");
    const auto inner_assign_pos = dump.find("Assign", assign_pos + 1);
    const auto value_pos = dump.find("Value");
    expect(assign_pos != std::string::npos, "outer assignment should exist", result);
    expect(inner_assign_pos != std::string::npos, "assignment should contain inner assignment", result);
    expect(variable_a_pos != std::string::npos, "outer assignment should target variable a", result);
    expect(variable_b_pos != std::string::npos, "inner assignment should target variable b", result);
    expect(variable_a_pos < variable_b_pos, "assignment should be right-associative", result);
    expect(value_pos != std::string::npos, "assignment print should include value section", result);
}

void testSyntaxErrorMissingSemicolon(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const std::string source =
        "int main() {\n"
        "  int x\n"
        "  return x;\n"
        "}\n";

    auto program = parseProgram(source, diagnostics);
    (void)program;
    expect(diagnostics.hasErrors(), "missing semicolon should report parse error", result);
    expect(!diagnostics.diagnostics().empty(), "diagnostics list should not be empty", result);
}

void testBreakContinueParse(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const std::string source =
        "int main() {\n"
        "  int i = 0;\n"
        "  while (i < 10) {\n"
        "    i = i + 1;\n"
        "    if (i == 3) { continue; }\n"
        "    if (i == 8) { break; }\n"
        "  }\n"
        "  return i;\n"
        "}\n";

    auto program = parseProgram(source, diagnostics);
    expect(!diagnostics.hasErrors(), "break/continue program should parse cleanly", result);
    const std::string dump = mycc::ast::printProgram(program);
    expect(dump.find("Continue") != std::string::npos, "AST should include continue statement", result);
    expect(dump.find("Break") != std::string::npos, "AST should include break statement", result);
}

void testArrayPointerSyntaxParses(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const std::string source =
        "int main() {\n"
        "  int *p;\n"
        "  int arr[4];\n"
        "  p = &arr[0];\n"
        "  arr[1] = 9;\n"
        "  return *p;\n"
        "}\n";

    auto program = parseProgram(source, diagnostics);
    expect(!diagnostics.hasErrors(), "array/pointer syntax should parse cleanly", result);

    const std::string dump = mycc::ast::printProgram(program);
    expect(dump.find("VarDecl int* p") != std::string::npos, "AST should include pointer declaration", result);
    expect(dump.find("VarDecl int[4] arr") != std::string::npos, "AST should include array declaration", result);
    expect(dump.find("Unary AddressOf") != std::string::npos, "AST should include address-of expression", result);
    expect(dump.find("Unary Dereference") != std::string::npos, "AST should include dereference expression", result);
    expect(dump.find("Index") != std::string::npos, "AST should include index expression", result);
}

void testGlobalDeclarationsParse(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const std::string source =
        "int g = 5;\n"
        "int data[3];\n"
        "int main() {\n"
        "  data[0] = g;\n"
        "  return data[0];\n"
        "}\n";

    auto program = parseProgram(source, diagnostics);
    expect(!diagnostics.hasErrors(), "globals should parse cleanly", result);
    expect(program.globals.size() == 2, "should parse two global declarations", result);
    expect(program.functions.size() == 1, "should parse one function", result);

    const std::string dump = mycc::ast::printProgram(program);
    expect(dump.find("GlobalVar int g") != std::string::npos, "AST should include scalar global", result);
    expect(dump.find("GlobalVar int[3] data") != std::string::npos, "AST should include array global", result);
}

}  // namespace

int main() {
    TestResult result;

    testExpressionPrecedence(result);
    testControlFlowAndCalls(result);
    testAssignmentAssociativity(result);
    testSyntaxErrorMissingSemicolon(result);
    testBreakContinueParse(result);
    testArrayPointerSyntaxParses(result);
    testGlobalDeclarationsParse(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
