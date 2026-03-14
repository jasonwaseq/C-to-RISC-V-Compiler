#include "mycc/ir/ir_printer.h"

#include <sstream>

namespace mycc::ir {

namespace {

std::string valueToString(const Value& value) {
    if (value.kind == Value::Kind::Temp) {
        return "t" + std::to_string(value.temp_id);
    }
    return std::to_string(value.constant_value);
}

class IrPrinter final {
public:
    std::string print(const Program& program) {
        for (const auto& global : program.globals) {
            printGlobal(global);
            out_ << "\n";
        }
        for (const auto& function : program.functions) {
            printFunction(function);
            out_ << "\n";
        }
        return out_.str();
    }

private:
    void printGlobal(const GlobalObject& global) {
        out_ << "global " << global.name << " size=" << global.size_bytes;
        if (global.has_word_initializer) {
            out_ << " init=" << global.word_initializer;
        }
        out_ << "\n";
    }

    void printFunction(const Function& function) {
        out_ << "function " << function.name << "(";
        for (std::size_t i = 0; i < function.parameter_temps.size(); ++i) {
            out_ << "t" << function.parameter_temps[i];
            if (i + 1 < function.parameter_temps.size()) {
                out_ << ", ";
            }
        }
        out_ << ")\n";
        for (const auto& object : function.stack_objects) {
            out_ << "  stackobj s" << object.id << " size=" << object.size_bytes << "\n";
        }

        for (const auto& block : function.blocks) {
            out_ << "  bb" << block.id << ":\n";
            for (const auto& instruction : block.instructions) {
                out_ << "    ";
                printInstruction(instruction);
                out_ << "\n";
            }

            out_ << "    ";
            if (block.terminator.has_value()) {
                printTerminator(block.terminator.value());
            } else {
                out_ << "<no-terminator>";
            }
            out_ << "\n";
        }
    }

    void printInstruction(const Instruction& instruction) {
        std::visit(
            [this](const auto& inst) {
                using T = std::decay_t<decltype(inst)>;
                if constexpr (std::is_same_v<T, LoadConstInst>) {
                    out_ << "t" << inst.dst << " = const " << inst.value;
                } else if constexpr (std::is_same_v<T, CopyInst>) {
                    out_ << "t" << inst.dst << " = copy " << valueToString(inst.src);
                } else if constexpr (std::is_same_v<T, UnaryInst>) {
                    out_ << "t" << inst.dst << " = " << unaryOpToString(inst.op)
                         << " " << valueToString(inst.operand);
                } else if constexpr (std::is_same_v<T, BinaryInst>) {
                    out_ << "t" << inst.dst << " = " << binaryOpToString(inst.op)
                         << " " << valueToString(inst.lhs) << ", " << valueToString(inst.rhs);
                } else if constexpr (std::is_same_v<T, CallInst>) {
                    if (inst.dst.has_value()) {
                        out_ << "t" << inst.dst.value() << " = ";
                    }
                    out_ << "call " << inst.callee << "(";
                    for (std::size_t i = 0; i < inst.args.size(); ++i) {
                        out_ << valueToString(inst.args[i]);
                        if (i + 1 < inst.args.size()) {
                            out_ << ", ";
                        }
                    }
                    out_ << ")";
                } else if constexpr (std::is_same_v<T, AddressOfTempInst>) {
                    out_ << "t" << inst.dst << " = addrof t" << inst.temp_id;
                } else if constexpr (std::is_same_v<T, AddressOfStackObjectInst>) {
                    out_ << "t" << inst.dst << " = addrof s" << inst.object_id;
                } else if constexpr (std::is_same_v<T, AddressOfGlobalInst>) {
                    out_ << "t" << inst.dst << " = addrof @" << inst.global_name;
                } else if constexpr (std::is_same_v<T, LoadInst>) {
                    out_ << "t" << inst.dst << " = load " << valueToString(inst.address);
                } else if constexpr (std::is_same_v<T, StoreInst>) {
                    out_ << "store " << valueToString(inst.address) << ", " << valueToString(inst.value);
                }
            },
            instruction);
    }

    void printTerminator(const Terminator& terminator) {
        std::visit(
            [this](const auto& term) {
                using T = std::decay_t<decltype(term)>;
                if constexpr (std::is_same_v<T, JumpTerminator>) {
                    out_ << "jmp bb" << term.target;
                } else if constexpr (std::is_same_v<T, BranchTerminator>) {
                    out_ << "br " << valueToString(term.condition)
                         << ", bb" << term.true_target
                         << ", bb" << term.false_target;
                } else if constexpr (std::is_same_v<T, ReturnTerminator>) {
                    if (term.value.has_value()) {
                        out_ << "ret " << valueToString(term.value.value());
                    } else {
                        out_ << "ret";
                    }
                }
            },
            terminator);
    }

    std::ostringstream out_;
};

}  // namespace

std::string printProgram(const Program& program) {
    IrPrinter printer;
    return printer.print(program);
}

}  // namespace mycc::ir
