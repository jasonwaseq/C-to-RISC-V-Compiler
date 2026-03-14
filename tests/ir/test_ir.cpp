#include <cstdlib>
#include <iostream>
#include <string>

#include "mycc/common/diagnostic.h"
#include "mycc/ir/ir_printer.h"
#include "mycc/ir/lowering.h"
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

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

std::size_t countOccurrences(const std::string& text, const std::string& needle) {
    if (needle.empty()) {
        return 0;
    }

    std::size_t count = 0;
    std::size_t offset = 0;
    while (true) {
        const std::size_t pos = text.find(needle, offset);
        if (pos == std::string::npos) {
            break;
        }
        ++count;
        offset = pos + needle.size();
    }
    return count;
}

bool buildIrText(const std::string& source, std::string& ir_text, mycc::diag::DiagnosticEngine& diagnostics) {
    mycc::lexer::Lexer lexer(source, diagnostics);
    const auto tokens = lexer.tokenize();
    if (diagnostics.hasErrors()) {
        return false;
    }

    mycc::parser::Parser parser(tokens, diagnostics);
    auto program = parser.parseProgram();
    if (diagnostics.hasErrors()) {
        return false;
    }

    mycc::sema::SemanticAnalyzer sema(diagnostics);
    sema.analyze(program);
    if (diagnostics.hasErrors()) {
        return false;
    }

    mycc::ir::IrLowerer lowerer;
    auto ir_program = lowerer.lower(program);
    ir_text = mycc::ir::printProgram(ir_program);
    return true;
}

void testArithmeticLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x;\n"
        "  x = 1 + 2 * 3;\n"
        "  return x;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "arithmetic source should lower to IR", result);
    expect(contains(ir_text, "mul"), "IR should contain multiply instruction", result);
    expect(contains(ir_text, "add"), "IR should contain add instruction", result);
    expect(contains(ir_text, "ret "), "IR should contain return terminator", result);
}

void testControlFlowLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int i = 0;\n"
        "  int sum = 0;\n"
        "  while (i < 4) {\n"
        "    if (i % 2 == 0) {\n"
        "      sum = sum + i;\n"
        "    }\n"
        "    i = i + 1;\n"
        "  }\n"
        "  return sum;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "control-flow source should lower to IR", result);
    expect(contains(ir_text, "br "), "IR should contain branch terminators", result);
    expect(contains(ir_text, "jmp "), "IR should contain jump terminators", result);
    expect(countOccurrences(ir_text, "bb") >= 6, "control flow should create multiple basic blocks", result);
}

void testShortCircuitLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int a = 1;\n"
        "  int b = 0;\n"
        "  if (a && b || a) {\n"
        "    return 1;\n"
        "  }\n"
        "  return 0;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "short-circuit source should lower to IR", result);
    expect(contains(ir_text, "const 1"), "short-circuit lowering should materialize true constant", result);
    expect(contains(ir_text, "const 0"), "short-circuit lowering should materialize false constant", result);
    expect(countOccurrences(ir_text, "br ") >= 3, "short-circuit lowering should emit multiple branches", result);
}

void testFunctionCallLowering(TestResult& result) {
    const std::string source =
        "int add(int a, int b) {\n"
        "  return a + b;\n"
        "}\n"
        "int main() {\n"
        "  return add(4, 5);\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "function-call source should lower to IR", result);
    expect(contains(ir_text, "function add("), "IR should contain add function", result);
    expect(contains(ir_text, "call add("), "IR should contain call instruction", result);
}

void testBreakContinueLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int i = 0;\n"
        "  int sum = 0;\n"
        "  while (i < 6) {\n"
        "    i = i + 1;\n"
        "    if (i == 2) { continue; }\n"
        "    if (i == 5) { break; }\n"
        "    sum = sum + i;\n"
        "  }\n"
        "  return sum;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "break/continue source should lower to IR", result);
    expect(contains(ir_text, "br "), "break/continue lowering should emit branch terminators", result);
    expect(countOccurrences(ir_text, "jmp bb") >= 4,
           "break/continue lowering should emit several jumps", result);
}

void testArrayPointerLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int arr[4];\n"
        "  int *p;\n"
        "  arr[0] = 11;\n"
        "  p = &arr[0];\n"
        "  arr[1] = *p + 2;\n"
        "  return arr[1];\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "array/pointer source should lower to IR", result);
    expect(contains(ir_text, "stackobj s"), "IR should include stack object for local array", result);
    expect(contains(ir_text, "addrof s"), "IR should include address-of stack object instruction", result);
    expect(contains(ir_text, "load "), "IR should include load instruction", result);
    expect(contains(ir_text, "store "), "IR should include store instruction", result);
}

void testGlobalLowering(TestResult& result) {
    const std::string source =
        "int g = 5;\n"
        "int main() {\n"
        "  return g;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "global-variable source should lower to IR", result);
    expect(contains(ir_text, "global g size=4 init=5"), "IR should print global object metadata", result);
    expect(contains(ir_text, "addrof @g"), "IR should use global address-of instruction", result);
    expect(contains(ir_text, "load "), "IR should load global scalar value", result);
}

void testPointerDifferenceLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int arr[4];\n"
        "  int *a = &arr[3];\n"
        "  int *b = &arr[1];\n"
        "  return a - b;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string ir_text;
    const bool ok = buildIrText(source, ir_text, diagnostics);
    expect(ok, "pointer-difference source should lower to IR", result);
    expect(contains(ir_text, "sub"), "pointer difference should emit subtraction in IR", result);
    expect(contains(ir_text, "div"), "pointer difference should divide byte delta by word size", result);
}

}  // namespace

int main() {
    TestResult result;

    testArithmeticLowering(result);
    testControlFlowLowering(result);
    testShortCircuitLowering(result);
    testFunctionCallLowering(result);
    testBreakContinueLowering(result);
    testArrayPointerLowering(result);
    testGlobalLowering(result);
    testPointerDifferenceLowering(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
