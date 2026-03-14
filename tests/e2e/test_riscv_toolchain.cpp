#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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
    int skipped = 0;
};

constexpr const char* kNullDevice =
#ifdef _WIN32
    "NUL";
#else
    "/dev/null";
#endif

void expect(bool condition, const std::string& message, TestResult& result) {
    if (condition) {
        ++result.passed;
    } else {
        ++result.failed;
        std::cerr << "FAIL: " << message << "\n";
    }
}

void skip(const std::string& message, TestResult& result) {
    ++result.skipped;
    std::cout << "SKIP: " << message << "\n";
}

bool runCommand(const std::string& command) {
    return std::system(command.c_str()) == 0;
}

bool commandExists(const std::string& command_name) {
    const std::string probe = command_name + " --version > " + kNullDevice + " 2>&1";
    return runCommand(probe);
}

bool writeFile(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << contents;
    return static_cast<bool>(out);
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

void testRiscvToolchainValidation(TestResult& result) {
    const std::string source =
        "int main() {\n"
        "  int i = 0;\n"
        "  int sum = 0;\n"
        "  while (i < 5) {\n"
        "    i = i + 1;\n"
        "    if (i == 3) { continue; }\n"
        "    sum = sum + i;\n"
        "  }\n"
        "  if (sum == 12) {\n"
        "    return 0;\n"
        "  }\n"
        "  return 7;\n"
        "}\n";

    mycc::diag::DiagnosticEngine diagnostics;
    std::string assembly;
    const bool compiled = compileToAssembly(source, true, assembly, diagnostics);
    expect(compiled, "toolchain e2e input should compile to assembly", result);
    if (!compiled) {
        std::cerr << diagnostics.formatAll("e2e_input.c", source);
        return;
    }

    const std::filesystem::path temp_dir = std::filesystem::current_path() / "tmp_riscv_e2e";
    std::filesystem::create_directories(temp_dir);

    const std::filesystem::path program_s = temp_dir / "program.s";
    expect(writeFile(program_s, assembly), "should write generated assembly to disk", result);

    if (!commandExists("riscv64-linux-gnu-gcc")) {
        if (commandExists("riscv64-unknown-elf-gcc")) {
            const std::filesystem::path program_o = temp_dir / "program.o";
            const std::string assemble_cmd = "riscv64-unknown-elf-gcc -march=rv32i -mabi=ilp32 -c \"" +
                                             program_s.string() + "\" -o \"" + program_o.string() + "\"";
            expect(runCommand(assemble_cmd), "bare-metal toolchain should assemble generated RV32I code", result);
        } else {
            skip("no RISC-V cross-compiler found (looked for riscv64-linux-gnu-gcc / riscv64-unknown-elf-gcc)",
                 result);
        }
        return;
    }

    const std::string start_source =
        "    .section .text\n"
        "    .globl _start\n"
        "_start:\n"
        "    call main\n"
        "    li a7, 93\n"
        "    ecall\n"
        "1:\n"
        "    j 1b\n";
    const std::filesystem::path start_s = temp_dir / "start.s";
    expect(writeFile(start_s, start_source), "should write Linux _start shim for qemu run", result);

    const std::filesystem::path program_elf = temp_dir / "program.elf";
    const std::string link_cmd = "riscv64-linux-gnu-gcc -march=rv32i -mabi=ilp32 -nostdlib -static \"" +
                                 start_s.string() + "\" \"" + program_s.string() +
                                 "\" -o \"" + program_elf.string() + "\"";
    expect(runCommand(link_cmd), "linux toolchain should link generated assembly into RV32 ELF", result);

    if (!commandExists("qemu-riscv32")) {
        skip("qemu-riscv32 not available; assemble/link validation completed", result);
        return;
    }

    const std::string run_cmd = "qemu-riscv32 \"" + program_elf.string() + "\"";
    expect(runCommand(run_cmd), "qemu-riscv32 should execute generated program with exit code 0", result);
}

}  // namespace

int main() {
    TestResult result;
    testRiscvToolchainValidation(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed
              << ", Skipped: " << result.skipped << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

