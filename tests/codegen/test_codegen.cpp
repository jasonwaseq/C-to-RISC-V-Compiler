#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_set>

#include "mycc/codegen/codegen.h"
#include "mycc/common/diagnostic.h"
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

std::string trim(const std::string& text) {
    std::size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t')) {
        ++begin;
    }
    std::size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

bool hasDuplicateArgSpillOffset(const std::string& assembly) {
    std::istringstream in(assembly);
    std::string line;
    std::unordered_set<std::string> offsets;

    while (std::getline(in, line)) {
        const std::size_t sw_pos = line.find("sw a");
        if (sw_pos == std::string::npos) {
            continue;
        }
        const std::size_t comma = line.find(',', sw_pos);
        const std::size_t s0_ref = line.find("(s0)", comma == std::string::npos ? sw_pos : comma);
        if (comma == std::string::npos || s0_ref == std::string::npos) {
            continue;
        }
        const std::string offset = trim(line.substr(comma + 1, s0_ref - (comma + 1)));
        if (!offsets.insert(offset).second) {
            return true;
        }
    }
    return false;
}

bool compileToAssembly(const std::string& source, bool optimize_o1, std::string& assembly_out,
                       mycc::diag::DiagnosticEngine& diagnostics) {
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
    auto ir_program = lowerer.lower(ast_program);

    if (optimize_o1) {
        mycc::opt::Optimizer optimizer;
        optimizer.runO1(ir_program);
    }

    mycc::codegen::RiscvCodeGenerator codegen;
    assembly_out = codegen.emitProgram(ir_program);
    return true;
}

void testPrologueAndEpilogue(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x = 3;\n"
        "  return x + 1;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "simple function should compile to assembly", result);
    expect(contains(assembly, "main:"), "assembly should include main label", result);
    expect(contains(assembly, "sw ra"), "assembly should save ra in prologue", result);
    expect(contains(assembly, "lw ra"), "assembly should restore ra in epilogue", result);
    expect(contains(assembly, "ret"), "assembly should end with ret", result);
}

void testBranchLowering(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x = 0;\n"
        "  if (x == 0) {\n"
        "    return 1;\n"
        "  }\n"
        "  return 2;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "if/else function should compile to assembly", result);
    expect(contains(assembly, "bne "), "branch lowering should emit bne", result);
    expect(contains(assembly, "j .Lmain_bb"), "branch lowering should emit jumps to block labels", result);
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
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "function call should compile to assembly", result);
    expect(contains(assembly, "call add"), "call lowering should emit call instruction", result);
    expect(contains(assembly, "li a0, 4"), "first argument should be loaded into a0", result);
    expect(contains(assembly, "li a1, 5"), "second argument should be loaded into a1", result);
}

void testMulDivModHelpers(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int a = 8;\n"
        "  int b = 3;\n"
        "  int m = a * b;\n"
        "  int d = a / b;\n"
        "  int r = a % b;\n"
        "  return m + d + r;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "mul/div/mod program should compile to assembly", result);
    expect(contains(assembly, "call __mycc_mul"), "multiply should call RV32I helper", result);
    expect(contains(assembly, "call __mycc_div"), "divide should call RV32I helper", result);
    expect(contains(assembly, "call __mycc_mod"), "modulo should call RV32I helper", result);
    expect(contains(assembly, "__mycc_mul:"), "mul helper should be emitted", result);
    expect(contains(assembly, "__mycc_div:"), "div helper should be emitted", result);
    expect(contains(assembly, "__mycc_mod:"), "mod helper should be emitted", result);
}

void testO1AffectsAssembly(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  if (1) {\n"
        "    return 9;\n"
        "  }\n"
        "  return 5;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, true, assembly, diagnostics);
    expect(ok, "optimized compile should succeed", result);
    expect(contains(assembly, "li a0, 9"), "optimized assembly should retain constant true path", result);
    expect(!contains(assembly, "li a0, 5"), "optimized assembly should drop unreachable false path", result);
}

void testBreakContinueCodegen(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int i = 0;\n"
        "  int sum = 0;\n"
        "  for (i = 0; i < 10; i = i + 1) {\n"
        "    if (i == 2) { continue; }\n"
        "    if (i == 6) { break; }\n"
        "    sum = sum + i;\n"
        "  }\n"
        "  return sum;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "break/continue for-loop should compile to assembly", result);
    expect(contains(assembly, "bne "), "loop control should contain conditional branches", result);
    expect(contains(assembly, "j .Lmain_bb"), "loop control should emit jumps to loop labels", result);
}

void testPinnedSavedRegisterAllocation(TestResult& result) {
    const std::string source =
        "int main(int a, int b, int c) {\n"
        "  int x = a + b;\n"
        "  int y = x * c;\n"
        "  int z = y + x + b + c;\n"
        "  return z - a;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "register-allocation stress case should compile to assembly", result);
    expect(contains(assembly, "sw s1"), "prologue should preserve pinned s-registers", result);
    expect(contains(assembly, "lw s1"), "epilogue should restore pinned s-registers", result);
}

void testArrayPointerCodegen(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int arr[4];\n"
        "  int *p;\n"
        "  arr[0] = 4;\n"
        "  arr[1] = 7;\n"
        "  p = &arr[0];\n"
        "  arr[2] = p[1] + *p;\n"
        "  return arr[2];\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "array/pointer program should compile to assembly", result);
    expect(contains(assembly, "addi t0, s0, -"), "address-of lowering should use stack-relative addi", result);
    expect(contains(assembly, "lw t1, 0(t0)"), "pointer/array reads should emit load from computed address", result);
    expect(contains(assembly, "sw t1, 0(t0)"), "pointer/array writes should emit store to computed address", result);
}

void testAddressTakenScalarCodegen(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int x = 4;\n"
        "  int *p;\n"
        "  p = &x;\n"
        "  *p = 9;\n"
        "  return x;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "address-taken scalar program should compile to assembly", result);
    expect(contains(assembly, "addi t0, s0, -"), "address of local scalar should materialize stack address", result);
    expect(contains(assembly, "sw t1, 0(t0)"), "store through pointer should use computed address", result);
}

void testGlobalDataEmission(TestResult& result) {
    const std::string source =
        "int counter = 7;\n"
        "int main() {\n"
        "  return counter;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "global-data program should compile to assembly", result);
    expect(contains(assembly, ".data"), "assembly should include data section for globals", result);
    expect(contains(assembly, "counter:"), "assembly should emit global symbol label", result);
    expect(contains(assembly, ".word 7"), "assembly should emit initialized global word", result);
    expect(contains(assembly, "la t0, counter"), "global scalar use should materialize global address", result);
}

void testPointerDifferenceCodegen(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int arr[4];\n"
        "  int *a = &arr[3];\n"
        "  int *b = &arr[1];\n"
        "  return a - b;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "pointer-difference program should compile to assembly", result);
    expect(contains(assembly, "sub t2, t0, t1"), "pointer difference should subtract addresses", result);
    expect(contains(assembly, "call __mycc_div"),
           "pointer difference should divide address delta by 4 in RV32I backend", result);
}

void testParameterSpillNoAlias(TestResult& result) {
    const std::string source =
        "int f(int a, int b, int c, int d, int e, int g, int h, int i, int j) {\n"
        "  int x = a + b + c + d;\n"
        "  int y = e + g + h + i;\n"
        "  return x + y + j;\n"
        "}\n"
        "int main() {\n"
        "  return f(1,2,3,4,5,6,7,8,9);\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool ok = compileToAssembly(source, false, assembly, diagnostics);
    expect(ok, "multi-argument program should compile to assembly", result);
    expect(!hasDuplicateArgSpillOffset(assembly),
           "argument register spills should not alias the same stack offset", result);
}

}  // namespace

int main() {
    TestResult result;

    testPrologueAndEpilogue(result);
    testBranchLowering(result);
    testFunctionCallLowering(result);
    testMulDivModHelpers(result);
    testO1AffectsAssembly(result);
    testBreakContinueCodegen(result);
    testPinnedSavedRegisterAllocation(result);
    testArrayPointerCodegen(result);
    testAddressTakenScalarCodegen(result);
    testGlobalDataEmission(result);
    testPointerDifferenceCodegen(result);
    testParameterSpillNoAlias(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
