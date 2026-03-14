#include <cstdlib>
#include <iostream>
#include <string>

#include "mycc/common/diagnostic.h"
#include "mycc/ir/ir_printer.h"
#include "mycc/ir/lowering.h"
#include "mycc/lexer/lexer.h"
#include "mycc/opt/optimizer.h"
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

bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

bool compileToIr(const std::string& source, mycc::ir::Program& out_ir, mycc::diag::DiagnosticEngine& diagnostics) {
    mycc::lexer::Lexer lexer(source, diagnostics);
    const auto tokens = lexer.tokenize();
    if (diagnostics.hasErrors()) {
        return false;
    }

    mycc::parser::Parser parser(tokens, diagnostics);
    auto ast_program = parser.parseProgram();
    if (diagnostics.hasErrors()) {
        return false;
    }

    mycc::sema::SemanticAnalyzer sema(diagnostics);
    sema.analyze(ast_program);
    if (diagnostics.hasErrors()) {
        return false;
    }

    mycc::ir::IrLowerer lowerer;
    out_ir = lowerer.lower(ast_program);
    return true;
}

void testConstantFoldingAndPropagation(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x;\n"
        "  x = (2 + 3) * 4;\n"
        "  return x;\n"
        "}\n";

    mycc::ir::Program ir_program;
    mycc::diag::DiagnosticEngine diagnostics;
    const bool ok = compileToIr(source, ir_program, diagnostics);
    expect(ok, "source should compile to IR before optimization", result);

    mycc::opt::Optimizer optimizer;
    optimizer.runO1(ir_program);
    const std::string ir_text = mycc::ir::printProgram(ir_program);

    expect(!contains(ir_text, " mul "), "O1 should fold multiply from constant expression", result);
    expect(!contains(ir_text, " add "), "O1 should fold add from constant expression", result);
    expect(contains(ir_text, "ret 20"), "O1 should propagate constant into return", result);
}

void testDeadCodeElimination(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x;\n"
        "  x = 42;\n"
        "  x = x + 1;\n"
        "  return 0;\n"
        "}\n";

    mycc::ir::Program ir_program;
    mycc::diag::DiagnosticEngine diagnostics;
    const bool ok = compileToIr(source, ir_program, diagnostics);
    expect(ok, "source should compile to IR before DCE test", result);

    mycc::opt::Optimizer optimizer;
    optimizer.runO1(ir_program);
    const std::string ir_text = mycc::ir::printProgram(ir_program);

    expect(!contains(ir_text, " add "), "dead arithmetic should be removed", result);
    expect(contains(ir_text, "ret 0"), "return should stay intact after DCE", result);
}

void testUnreachableBlockCleanup(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  if (1) {\n"
        "    return 7;\n"
        "  } else {\n"
        "    return 3;\n"
        "  }\n"
        "}\n";

    mycc::ir::Program ir_program;
    mycc::diag::DiagnosticEngine diagnostics;
    const bool ok = compileToIr(source, ir_program, diagnostics);
    expect(ok, "source should compile to IR before CFG cleanup test", result);

    mycc::opt::Optimizer optimizer;
    optimizer.runO1(ir_program);
    const std::string ir_text = mycc::ir::printProgram(ir_program);

    expect(!contains(ir_text, "br "), "constant branch should simplify to jump/straight-line return", result);
    expect(contains(ir_text, "ret 7"), "true-path return should remain", result);
    expect(!contains(ir_text, "ret 3"), "unreachable false-path return should be removed", result);
}

void testCallSideEffectsPreserved(TestResult& result) {
    const std::string source =
        "int touch(int a) {\n"
        "  return a + 1;\n"
        "}\n"
        "int main() {\n"
        "  int x;\n"
        "  x = touch(3);\n"
        "  return 0;\n"
        "}\n";

    mycc::ir::Program ir_program;
    mycc::diag::DiagnosticEngine diagnostics;
    const bool ok = compileToIr(source, ir_program, diagnostics);
    expect(ok, "source should compile to IR before call-side-effect test", result);

    mycc::opt::Optimizer optimizer;
    optimizer.runO1(ir_program);
    const std::string ir_text = mycc::ir::printProgram(ir_program);

    expect(contains(ir_text, "call touch(3)"), "calls should be preserved by DCE", result);
}

}  // namespace

int main() {
    TestResult result;

    testConstantFoldingAndPropagation(result);
    testDeadCodeElimination(result);
    testUnreachableBlockCleanup(result);
    testCallSideEffectsPreserved(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
