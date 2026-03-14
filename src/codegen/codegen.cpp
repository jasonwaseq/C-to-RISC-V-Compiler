#include "mycc/codegen/codegen.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mycc::codegen {

namespace {

struct FunctionLayout {
    std::unordered_map<int, int> temp_to_slot;
    std::unordered_map<int, std::string> temp_to_reg;
    std::unordered_map<int, int> stack_object_to_offset;
    std::vector<std::string> pinned_saved_regs;
    int frame_size = 16;
    int outgoing_arg_bytes = 0;
    int reserved_bytes = 8;  // saved ra/s0, plus any pinned callee-saved registers
    int stack_object_bytes = 0;
};

int alignTo(int value, int alignment) {
    return ((value + alignment - 1) / alignment) * alignment;
}

void collectTempFromValue(const ir::Value& value, std::unordered_set<int>& temps) {
    if (value.kind == ir::Value::Kind::Temp) {
        temps.insert(value.temp_id);
    }
}

FunctionLayout buildLayout(const ir::Function& function) {
    std::unordered_set<int> temp_set;
    std::unordered_set<int> address_taken_temps;
    std::unordered_map<int, int> first_pos;
    std::unordered_map<int, int> last_pos;
    int max_stack_call_args = 0;
    constexpr std::size_t kMaxPinnedRegs = 3;
    const std::vector<std::string> available_saved_regs = {"s1", "s2", "s3"};
    int position = 0;

    auto touchTemp = [&](int temp) {
        if (first_pos.find(temp) == first_pos.end()) {
            first_pos[temp] = position;
        }
        last_pos[temp] = position;
    };

    for (int temp : function.parameter_temps) {
        temp_set.insert(temp);
        touchTemp(temp);
    }

    for (const auto& block : function.blocks) {
        for (const auto& inst : block.instructions) {
            std::visit(
                [&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, ir::LoadConstInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                    } else if constexpr (std::is_same_v<T, ir::CopyInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                        collectTempFromValue(op.src, temp_set);
                        if (op.src.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.src.temp_id);
                        }
                    } else if constexpr (std::is_same_v<T, ir::UnaryInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                        collectTempFromValue(op.operand, temp_set);
                        if (op.operand.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.operand.temp_id);
                        }
                    } else if constexpr (std::is_same_v<T, ir::BinaryInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                        collectTempFromValue(op.lhs, temp_set);
                        collectTempFromValue(op.rhs, temp_set);
                        if (op.lhs.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.lhs.temp_id);
                        }
                        if (op.rhs.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.rhs.temp_id);
                        }
                    } else if constexpr (std::is_same_v<T, ir::CallInst>) {
                        if (op.dst.has_value()) {
                            temp_set.insert(op.dst.value());
                            touchTemp(op.dst.value());
                        }
                        for (const auto& arg : op.args) {
                            collectTempFromValue(arg, temp_set);
                            if (arg.kind == ir::Value::Kind::Temp) {
                                touchTemp(arg.temp_id);
                            }
                        }
                        const int stack_args = static_cast<int>(op.args.size()) - 8;
                        if (stack_args > max_stack_call_args) {
                            max_stack_call_args = stack_args;
                        }
                    } else if constexpr (std::is_same_v<T, ir::AddressOfTempInst>) {
                        temp_set.insert(op.dst);
                        temp_set.insert(op.temp_id);
                        address_taken_temps.insert(op.temp_id);
                        touchTemp(op.dst);
                        touchTemp(op.temp_id);
                    } else if constexpr (std::is_same_v<T, ir::AddressOfStackObjectInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                    } else if constexpr (std::is_same_v<T, ir::AddressOfGlobalInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                    } else if constexpr (std::is_same_v<T, ir::LoadInst>) {
                        temp_set.insert(op.dst);
                        touchTemp(op.dst);
                        collectTempFromValue(op.address, temp_set);
                        if (op.address.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.address.temp_id);
                        }
                    } else if constexpr (std::is_same_v<T, ir::StoreInst>) {
                        collectTempFromValue(op.address, temp_set);
                        collectTempFromValue(op.value, temp_set);
                        if (op.address.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.address.temp_id);
                        }
                        if (op.value.kind == ir::Value::Kind::Temp) {
                            touchTemp(op.value.temp_id);
                        }
                    }
                },
                inst);
            ++position;
        }

        if (block.terminator.has_value()) {
            std::visit(
                [&](const auto& term) {
                    using T = std::decay_t<decltype(term)>;
                    if constexpr (std::is_same_v<T, ir::BranchTerminator>) {
                        collectTempFromValue(term.condition, temp_set);
                        if (term.condition.kind == ir::Value::Kind::Temp) {
                            touchTemp(term.condition.temp_id);
                        }
                    } else if constexpr (std::is_same_v<T, ir::ReturnTerminator>) {
                        if (term.value.has_value()) {
                            collectTempFromValue(term.value.value(), temp_set);
                            if (term.value->kind == ir::Value::Kind::Temp) {
                                touchTemp(term.value->temp_id);
                            }
                        }
                    }
                },
                block.terminator.value());
            ++position;
        }
    }

    std::vector<int> temps(temp_set.begin(), temp_set.end());
    std::sort(temps.begin(), temps.end());

    FunctionLayout layout;
    layout.outgoing_arg_bytes = std::max(0, max_stack_call_args) * 4;

    struct Interval {
        int temp = -1;
        int start = 0;
        int end = 0;
    };
    std::vector<Interval> intervals;
    intervals.reserve(temps.size());
    for (int temp : temps) {
        if (address_taken_temps.find(temp) != address_taken_temps.end()) {
            continue;
        }
        const int start = first_pos.count(temp) ? first_pos[temp] : 0;
        const int end = last_pos.count(temp) ? last_pos[temp] : start;
        intervals.push_back(Interval{temp, start, end});
    }
    std::sort(intervals.begin(), intervals.end(), [](const Interval& lhs, const Interval& rhs) {
        if (lhs.start != rhs.start) {
            return lhs.start < rhs.start;
        }
        if (lhs.end != rhs.end) {
            return lhs.end < rhs.end;
        }
        return lhs.temp < rhs.temp;
    });

    struct ActiveInterval {
        int temp = -1;
        int end = 0;
        std::string reg;
    };
    std::vector<ActiveInterval> active;
    std::vector<std::string> free_regs = available_saved_regs;
    if (free_regs.size() > kMaxPinnedRegs) {
        free_regs.resize(kMaxPinnedRegs);
    }

    auto eraseReg = [&](const std::string& reg) {
        auto it = std::find(free_regs.begin(), free_regs.end(), reg);
        if (it != free_regs.end()) {
            free_regs.erase(it);
        }
    };

    for (const auto& interval : intervals) {
        for (std::size_t i = 0; i < active.size();) {
            if (active[i].end < interval.start) {
                free_regs.push_back(active[i].reg);
                active.erase(active.begin() + static_cast<long long>(i));
            } else {
                ++i;
            }
        }

        if (!free_regs.empty()) {
            const std::string reg = free_regs.front();
            free_regs.erase(free_regs.begin());
            layout.temp_to_reg[interval.temp] = reg;
            active.push_back(ActiveInterval{interval.temp, interval.end, reg});
            continue;
        }

        if (active.empty()) {
            continue;
        }
        auto spill_it = std::max_element(active.begin(), active.end(),
                                         [](const ActiveInterval& lhs, const ActiveInterval& rhs) {
                                             return lhs.end < rhs.end;
                                         });
        if (spill_it->end > interval.end) {
            const std::string reg = spill_it->reg;
            layout.temp_to_reg.erase(spill_it->temp);
            *spill_it = ActiveInterval{interval.temp, interval.end, reg};
            layout.temp_to_reg[interval.temp] = reg;
        }
    }

    for (const auto& reg : available_saved_regs) {
        bool used = false;
        for (const auto& [temp, assigned] : layout.temp_to_reg) {
            (void)temp;
            if (assigned == reg) {
                used = true;
                break;
            }
        }
        if (used) {
            layout.pinned_saved_regs.push_back(reg);
            eraseReg(reg);
        }
    }

    int next_slot = 0;
    for (int temp : temps) {
        if (layout.temp_to_reg.find(temp) != layout.temp_to_reg.end()) {
            continue;
        }
        layout.temp_to_slot[temp] = next_slot++;
    }

    layout.reserved_bytes = 8 + static_cast<int>(layout.pinned_saved_regs.size()) * 4;
    int next_object_offset = layout.reserved_bytes;
    for (const auto& object : function.stack_objects) {
        next_object_offset += object.size_bytes;
        layout.stack_object_to_offset[object.id] = -next_object_offset;
    }
    layout.stack_object_bytes = next_object_offset - layout.reserved_bytes;
    const int temp_bytes = static_cast<int>(layout.temp_to_slot.size()) * 4;
    const int min_frame = layout.outgoing_arg_bytes + temp_bytes + layout.reserved_bytes + layout.stack_object_bytes;
    layout.frame_size = alignTo(std::max(min_frame, 16), 16);
    return layout;
}

const char* argRegisterName(int index) {
    static const char* kArgRegs[] = {"a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7"};
    if (index >= 0 && index < 8) {
        return kArgRegs[index];
    }
    return "a0";
}

class AssemblyEmitter final {
public:
    std::string emit(const ir::Program& program) {
        emitGlobals(program);
        out_ << "    .text\n\n";

        for (const auto& function : program.functions) {
            emitFunction(function);
            out_ << "\n";
        }

        emitRuntimeHelpersIfNeeded();
        return out_.str();
    }

private:
    void emitGlobals(const ir::Program& program) {
        if (program.globals.empty()) {
            return;
        }

        out_ << "    .data\n\n";
        for (const auto& global : program.globals) {
            out_ << "    .globl " << global.name << "\n";
            out_ << "    .align 2\n";
            out_ << global.name << ":\n";
            if (global.has_word_initializer) {
                emitLine(".word " + std::to_string(global.word_initializer));
            } else {
                emitLine(".zero " + std::to_string(global.size_bytes));
            }
            out_ << "\n";
        }
    }

    void emitFunction(const ir::Function& function) {
        const FunctionLayout layout = buildLayout(function);
        const std::string epilogue_label = ".L" + function.name + "_epilogue";

        out_ << "    .globl " << function.name << "\n";
        out_ << "    .align 2\n";
        out_ << function.name << ":\n";
        emitLine("addi sp, sp, -" + std::to_string(layout.frame_size));
        emitLine("sw ra, " + std::to_string(layout.frame_size - 4) + "(sp)");
        emitLine("sw s0, " + std::to_string(layout.frame_size - 8) + "(sp)");
        for (std::size_t i = 0; i < layout.pinned_saved_regs.size(); ++i) {
            const int offset = layout.frame_size - 12 - static_cast<int>(i) * 4;
            emitLine("sw " + layout.pinned_saved_regs[i] + ", " + std::to_string(offset) + "(sp)");
        }
        emitLine("addi s0, sp, " + std::to_string(layout.frame_size));

        spillIncomingParameters(function, layout);

        for (const auto& block : function.blocks) {
            out_ << blockLabel(function.name, block.id) << ":\n";
            for (const auto& instruction : block.instructions) {
                emitInstruction(function.name, instruction, layout);
            }

            if (block.terminator.has_value()) {
                emitTerminator(function.name, block.terminator.value(), epilogue_label, layout);
            } else {
                emitLine("j " + epilogue_label);
            }
        }

        out_ << epilogue_label << ":\n";
        emitLine("lw ra, -4(s0)");
        for (std::size_t i = 0; i < layout.pinned_saved_regs.size(); ++i) {
            const int offset = -(12 + static_cast<int>(i) * 4);
            emitLine("lw " + layout.pinned_saved_regs[i] + ", " + std::to_string(offset) + "(s0)");
        }
        emitLine("lw s0, -8(s0)");
        emitLine("addi sp, sp, " + std::to_string(layout.frame_size));
        emitLine("ret");
    }

    void spillIncomingParameters(const ir::Function& function, const FunctionLayout& layout) {
        for (std::size_t i = 0; i < function.parameter_temps.size(); ++i) {
            const int temp_id = function.parameter_temps[i];
            if (i < 8) {
                // Parameter temps may be register-pinned; store through the unified temp sink.
                storeTemp(layout, temp_id, argRegisterName(static_cast<int>(i)));
            } else {
                const int stack_arg_offset = static_cast<int>((i - 8) * 4);
                emitLine("lw t0, " + std::to_string(stack_arg_offset) + "(s0)");
                storeTemp(layout, temp_id, "t0");
            }
        }
    }

    void emitInstruction(const std::string& function_name, const ir::Instruction& instruction,
                         const FunctionLayout& layout) {
        std::visit(
            [&](const auto& inst) {
                using T = std::decay_t<decltype(inst)>;
                if constexpr (std::is_same_v<T, ir::LoadConstInst>) {
                    emitLine("li t0, " + std::to_string(inst.value));
                    storeTemp(layout, inst.dst, "t0");
                } else if constexpr (std::is_same_v<T, ir::CopyInst>) {
                    loadValue(layout, inst.src, "t0");
                    storeTemp(layout, inst.dst, "t0");
                } else if constexpr (std::is_same_v<T, ir::UnaryInst>) {
                    loadValue(layout, inst.operand, "t0");
                    if (inst.op == ir::UnaryOp::Negate) {
                        emitLine("sub t1, x0, t0");
                    } else {
                        emitLine("seqz t1, t0");
                    }
                    storeTemp(layout, inst.dst, "t1");
                } else if constexpr (std::is_same_v<T, ir::BinaryInst>) {
                    loadValue(layout, inst.lhs, "t0");
                    loadValue(layout, inst.rhs, "t1");
                    emitBinaryOp(inst.op);
                    storeTemp(layout, inst.dst, "t2");
                } else if constexpr (std::is_same_v<T, ir::CallInst>) {
                    emitCall(function_name, inst, layout);
                } else if constexpr (std::is_same_v<T, ir::AddressOfTempInst>) {
                    const int offset = tempOffset(layout, inst.temp_id);
                    emitLine("addi t0, s0, " + std::to_string(offset));
                    storeTemp(layout, inst.dst, "t0");
                } else if constexpr (std::is_same_v<T, ir::AddressOfStackObjectInst>) {
                    const int offset = stackObjectOffset(layout, inst.object_id);
                    emitLine("addi t0, s0, " + std::to_string(offset));
                    storeTemp(layout, inst.dst, "t0");
                } else if constexpr (std::is_same_v<T, ir::AddressOfGlobalInst>) {
                    emitLine("la t0, " + inst.global_name);
                    storeTemp(layout, inst.dst, "t0");
                } else if constexpr (std::is_same_v<T, ir::LoadInst>) {
                    loadValue(layout, inst.address, "t0");
                    emitLine("lw t1, 0(t0)");
                    storeTemp(layout, inst.dst, "t1");
                } else if constexpr (std::is_same_v<T, ir::StoreInst>) {
                    loadValue(layout, inst.address, "t0");
                    loadValue(layout, inst.value, "t1");
                    emitLine("sw t1, 0(t0)");
                }
            },
            instruction);
    }

    void emitBinaryOp(ir::BinaryOp op) {
        switch (op) {
            case ir::BinaryOp::Add:
                emitLine("add t2, t0, t1");
                break;
            case ir::BinaryOp::Subtract:
                emitLine("sub t2, t0, t1");
                break;
            case ir::BinaryOp::Multiply:
                use_mul_helper_ = true;
                emitLine("mv a0, t0");
                emitLine("mv a1, t1");
                emitLine("call __mycc_mul");
                emitLine("mv t2, a0");
                break;
            case ir::BinaryOp::Divide:
                use_div_helper_ = true;
                emitLine("mv a0, t0");
                emitLine("mv a1, t1");
                emitLine("call __mycc_div");
                emitLine("mv t2, a0");
                break;
            case ir::BinaryOp::Modulo:
                use_mod_helper_ = true;
                emitLine("mv a0, t0");
                emitLine("mv a1, t1");
                emitLine("call __mycc_mod");
                emitLine("mv t2, a0");
                break;
            case ir::BinaryOp::Less:
                emitLine("slt t2, t0, t1");
                break;
            case ir::BinaryOp::LessEqual:
                emitLine("slt t2, t1, t0");
                emitLine("xori t2, t2, 1");
                break;
            case ir::BinaryOp::Greater:
                emitLine("slt t2, t1, t0");
                break;
            case ir::BinaryOp::GreaterEqual:
                emitLine("slt t2, t0, t1");
                emitLine("xori t2, t2, 1");
                break;
            case ir::BinaryOp::Equal:
                emitLine("xor t2, t0, t1");
                emitLine("seqz t2, t2");
                break;
            case ir::BinaryOp::NotEqual:
                emitLine("xor t2, t0, t1");
                emitLine("snez t2, t2");
                break;
        }
    }

    void emitCall(const std::string& /*function_name*/, const ir::CallInst& call, const FunctionLayout& layout) {
        for (std::size_t i = 0; i < call.args.size(); ++i) {
            if (i < 8) {
                loadValue(layout, call.args[i], argRegisterName(static_cast<int>(i)));
            } else {
                loadValue(layout, call.args[i], "t0");
                const int outgoing_offset = static_cast<int>((i - 8) * 4);
                emitLine("sw t0, " + std::to_string(outgoing_offset) + "(sp)");
            }
        }

        emitLine("call " + call.callee);
        if (call.dst.has_value()) {
            storeTemp(layout, call.dst.value(), "a0");
        }
    }

    void emitTerminator(const std::string& function_name, const ir::Terminator& terminator,
                        const std::string& epilogue_label, const FunctionLayout& layout) {
        std::visit(
            [&](const auto& term) {
                using T = std::decay_t<decltype(term)>;
                if constexpr (std::is_same_v<T, ir::JumpTerminator>) {
                    emitLine("j " + blockLabel(function_name, term.target));
                } else if constexpr (std::is_same_v<T, ir::BranchTerminator>) {
                    loadValue(layout, term.condition, "t0");
                    emitLine("bne t0, x0, " + blockLabel(function_name, term.true_target));
                    emitLine("j " + blockLabel(function_name, term.false_target));
                } else if constexpr (std::is_same_v<T, ir::ReturnTerminator>) {
                    if (term.value.has_value()) {
                        loadValue(layout, term.value.value(), "a0");
                    }
                    emitLine("j " + epilogue_label);
                }
            },
            terminator);
    }

    void loadValue(const FunctionLayout& layout, const ir::Value& value, const std::string& reg) {
        if (value.kind == ir::Value::Kind::Constant) {
            emitLine("li " + reg + ", " + std::to_string(value.constant_value));
            return;
        }

        const auto reg_it = layout.temp_to_reg.find(value.temp_id);
        if (reg_it != layout.temp_to_reg.end()) {
            if (reg_it->second != reg) {
                emitLine("mv " + reg + ", " + reg_it->second);
            }
            return;
        }

        const int offset = tempOffset(layout, value.temp_id);
        emitLine("lw " + reg + ", " + std::to_string(offset) + "(s0)");
    }

    void storeTemp(const FunctionLayout& layout, int temp_id, const std::string& reg) {
        const auto reg_it = layout.temp_to_reg.find(temp_id);
        if (reg_it != layout.temp_to_reg.end()) {
            if (reg_it->second != reg) {
                emitLine("mv " + reg_it->second + ", " + reg);
            }
            return;
        }

        const int offset = tempOffset(layout, temp_id);
        emitLine("sw " + reg + ", " + std::to_string(offset) + "(s0)");
    }

    static std::string blockLabel(const std::string& function_name, int block_id) {
        return ".L" + function_name + "_bb" + std::to_string(block_id);
    }

    static int tempOffset(const FunctionLayout& layout, int temp_id) {
        const auto it = layout.temp_to_slot.find(temp_id);
        if (it == layout.temp_to_slot.end()) {
            return -(layout.reserved_bytes + layout.stack_object_bytes + 4);
        }
        // Stack grows downward. Keep slots below saved ra/s0 and pinned saved registers.
        return -(layout.reserved_bytes + layout.stack_object_bytes + 4 * (it->second + 1));
    }

    static int stackObjectOffset(const FunctionLayout& layout, int object_id) {
        const auto it = layout.stack_object_to_offset.find(object_id);
        if (it == layout.stack_object_to_offset.end()) {
            return -(layout.reserved_bytes + 4);
        }
        return it->second;
    }

    void emitLine(const std::string& line) {
        out_ << "    " << line << "\n";
    }

    void emitRuntimeHelpersIfNeeded() {
        if (use_mul_helper_) {
            emitMulHelper();
            out_ << "\n";
        }
        if (use_div_helper_) {
            emitDivHelper();
            out_ << "\n";
        }
        if (use_mod_helper_) {
            emitModHelper();
            out_ << "\n";
        }
    }

    void emitMulHelper() {
        out_ << "    .align 2\n";
        out_ << "__mycc_mul:\n";
        emitLine("mv t0, a0");
        emitLine("mv t1, a1");
        emitLine("blt t1, x0, .L__mycc_mul_neg");
        emitLine("j .L__mycc_mul_init");
        out_ << ".L__mycc_mul_neg:\n";
        emitLine("sub t0, x0, t0");
        emitLine("sub t1, x0, t1");
        out_ << ".L__mycc_mul_init:\n";
        emitLine("li t2, 0");
        out_ << ".L__mycc_mul_loop:\n";
        emitLine("beq t1, x0, .L__mycc_mul_done");
        emitLine("andi t3, t1, 1");
        emitLine("beq t3, x0, .L__mycc_mul_skip_add");
        emitLine("add t2, t2, t0");
        out_ << ".L__mycc_mul_skip_add:\n";
        emitLine("slli t0, t0, 1");
        emitLine("srli t1, t1, 1");
        emitLine("j .L__mycc_mul_loop");
        out_ << ".L__mycc_mul_done:\n";
        emitLine("mv a0, t2");
        emitLine("ret");
    }

    void emitDivHelper() {
        out_ << "    .align 2\n";
        out_ << "__mycc_div:\n";
        emitLine("beq a1, x0, .L__mycc_div_zero");
        emitLine("mv t0, a0");
        emitLine("mv t1, a1");
        emitLine("li t2, 0");
        emitLine("blt t0, x0, .L__mycc_div_neg_num");
        emitLine("j .L__mycc_div_check_den");
        out_ << ".L__mycc_div_neg_num:\n";
        emitLine("sub t0, x0, t0");
        emitLine("xori t2, t2, 1");
        out_ << ".L__mycc_div_check_den:\n";
        emitLine("blt t1, x0, .L__mycc_div_neg_den");
        emitLine("j .L__mycc_div_init");
        out_ << ".L__mycc_div_neg_den:\n";
        emitLine("sub t1, x0, t1");
        emitLine("xori t2, t2, 1");
        out_ << ".L__mycc_div_init:\n";
        emitLine("li t3, 0");
        emitLine("li t4, 0");
        emitLine("li t5, 31");
        out_ << ".L__mycc_div_loop:\n";
        emitLine("blt t5, x0, .L__mycc_div_done");
        emitLine("srl t6, t0, t5");
        emitLine("andi t6, t6, 1");
        emitLine("slli t4, t4, 1");
        emitLine("or t4, t4, t6");
        emitLine("bltu t4, t1, .L__mycc_div_skip_sub");
        emitLine("sub t4, t4, t1");
        emitLine("li t6, 1");
        emitLine("sll t6, t6, t5");
        emitLine("or t3, t3, t6");
        out_ << ".L__mycc_div_skip_sub:\n";
        emitLine("addi t5, t5, -1");
        emitLine("j .L__mycc_div_loop");
        out_ << ".L__mycc_div_done:\n";
        emitLine("beq t2, x0, .L__mycc_div_ret");
        emitLine("sub t3, x0, t3");
        out_ << ".L__mycc_div_ret:\n";
        emitLine("mv a0, t3");
        emitLine("ret");
        out_ << ".L__mycc_div_zero:\n";
        emitLine("li a0, 0");
        emitLine("ret");
    }

    void emitModHelper() {
        out_ << "    .align 2\n";
        out_ << "__mycc_mod:\n";
        emitLine("beq a1, x0, .L__mycc_mod_zero");
        emitLine("mv t0, a0");
        emitLine("mv t1, a1");
        emitLine("li t2, 0");
        emitLine("blt t0, x0, .L__mycc_mod_neg_num");
        emitLine("j .L__mycc_mod_check_den");
        out_ << ".L__mycc_mod_neg_num:\n";
        emitLine("sub t0, x0, t0");
        emitLine("li t2, 1");
        out_ << ".L__mycc_mod_check_den:\n";
        emitLine("blt t1, x0, .L__mycc_mod_neg_den");
        emitLine("j .L__mycc_mod_init");
        out_ << ".L__mycc_mod_neg_den:\n";
        emitLine("sub t1, x0, t1");
        out_ << ".L__mycc_mod_init:\n";
        emitLine("li t4, 0");
        emitLine("li t5, 31");
        out_ << ".L__mycc_mod_loop:\n";
        emitLine("blt t5, x0, .L__mycc_mod_done");
        emitLine("srl t6, t0, t5");
        emitLine("andi t6, t6, 1");
        emitLine("slli t4, t4, 1");
        emitLine("or t4, t4, t6");
        emitLine("bltu t4, t1, .L__mycc_mod_skip_sub");
        emitLine("sub t4, t4, t1");
        out_ << ".L__mycc_mod_skip_sub:\n";
        emitLine("addi t5, t5, -1");
        emitLine("j .L__mycc_mod_loop");
        out_ << ".L__mycc_mod_done:\n";
        emitLine("beq t2, x0, .L__mycc_mod_ret");
        emitLine("sub t4, x0, t4");
        out_ << ".L__mycc_mod_ret:\n";
        emitLine("mv a0, t4");
        emitLine("ret");
        out_ << ".L__mycc_mod_zero:\n";
        emitLine("li a0, 0");
        emitLine("ret");
    }

    std::ostringstream out_;
    bool use_mul_helper_ = false;
    bool use_div_helper_ = false;
    bool use_mod_helper_ = false;
};

}  // namespace

std::string RiscvCodeGenerator::emitProgram(const ir::Program& program) {
    AssemblyEmitter emitter;
    return emitter.emit(program);
}

}  // namespace mycc::codegen
