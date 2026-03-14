#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "mycc/common/diagnostic.h"
#include "mycc/ast/ast_printer.h"
#include "mycc/lexer/lexer.h"
#include "mycc/lexer/token.h"
#include "mycc/parser/parser.h"
#include "mycc/sema/sema.h"
#include "mycc/ir/lowering.h"
#include "mycc/ir/ir_printer.h"
#include "mycc/opt/optimizer.h"
#include "mycc/codegen/codegen.h"

namespace {

struct Options {
    std::string input_path;
    std::string output_path;
    bool dump_tokens = false;
    bool dump_ast = false;
    bool dump_ir = false;
    bool optimize_o1 = false;
};

void printUsage(const char* program_name) {
    std::cerr << "Usage: " << program_name
              << " <input.c> [-o <output.s>] [--dump-tokens] [--dump-ast] [--dump-ir] [--O1]\n";
}

bool parseOptions(int argc, char** argv, Options& options) {
    if (argc < 2) {
        return false;
    }

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];

        if (arg == "--dump-tokens") {
            options.dump_tokens = true;
            continue;
        }
        if (arg == "--dump-ast") {
            options.dump_ast = true;
            continue;
        }
        if (arg == "--dump-ir") {
            options.dump_ir = true;
            continue;
        }
        if (arg == "--O1") {
            options.optimize_o1 = true;
            continue;
        }

        if (arg == "-o") {
            if (i + 1 >= argc) {
                return false;
            }
            options.output_path = argv[++i];
            continue;
        }

        if (!arg.empty() && arg[0] == '-') {
            return false;
        }

        if (!options.input_path.empty()) {
            return false;
        }
        options.input_path = arg;
    }

    return !options.input_path.empty();
}

bool readFile(const std::string& path, std::string& content) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    content = buffer.str();
    return true;
}

bool writeFile(const std::string& path, const std::string& content) {
    std::ofstream out(path);
    if (!out) {
        return false;
    }
    out << content;
    return static_cast<bool>(out);
}

void printTokens(const std::vector<mycc::lexer::Token>& tokens) {
    for (const auto& token : tokens) {
        std::cout << token.location.line << ":" << token.location.column << " ";
        std::cout << mycc::lexer::tokenKindToString(token.kind);
        if (!token.lexeme.empty()) {
            std::cout << " \"" << token.lexeme << "\"";
        }
        if (token.int_value.has_value()) {
            std::cout << " value=" << token.int_value.value();
        }
        std::cout << "\n";
    }
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        printUsage(argv[0]);
        return 1;
    }

    std::string source;
    if (!readFile(options.input_path, source)) {
        std::cerr << "error: unable to read input file: " << options.input_path << "\n";
        return 1;
    }

    mycc::diag::DiagnosticEngine diagnostics;
    mycc::lexer::Lexer lexer(source, diagnostics);
    const auto tokens = lexer.tokenize();

    if (diagnostics.hasErrors()) {
        std::cerr << diagnostics.formatAll(options.input_path, source);
        return 1;
    }

    if (options.dump_tokens) {
        printTokens(tokens);
    }

    mycc::parser::Parser parser(tokens, diagnostics);
    mycc::ast::Program program = parser.parseProgram();

    if (diagnostics.hasErrors()) {
        std::cerr << diagnostics.formatAll(options.input_path, source);
        return 1;
    }

    mycc::sema::SemanticAnalyzer semantic_analyzer(diagnostics);
    semantic_analyzer.analyze(program);

    if (diagnostics.hasErrors()) {
        std::cerr << diagnostics.formatAll(options.input_path, source);
        return 1;
    }

    if (options.dump_ast) {
        std::cout << mycc::ast::printProgram(program);
    }

    mycc::ir::IrLowerer ir_lowerer;
    mycc::ir::Program ir_program = ir_lowerer.lower(program);

    if (options.optimize_o1) {
        mycc::opt::Optimizer optimizer;
        (void)optimizer.runO1(ir_program);
    }

    if (options.dump_ir) {
        std::cout << mycc::ir::printProgram(ir_program);
    }

    if (!options.output_path.empty()) {
        mycc::codegen::RiscvCodeGenerator codegen;
        const std::string assembly = codegen.emitProgram(ir_program);
        if (!writeFile(options.output_path, assembly)) {
            std::cerr << "error: unable to write output file: " << options.output_path << "\n";
            return 1;
        }
    }

    if (options.dump_ir || options.dump_ast) {
        return 0;
    }

    if (options.dump_tokens) {
        return 0;
    }

    if (!options.output_path.empty()) {
        std::cout << "Compilation successful: wrote RV32I assembly to " << options.output_path << "\n";
    } else {
        std::cout << "Compilation successful: no output file requested (use -o <output.s>).\n";
    }
    return 0;
}
