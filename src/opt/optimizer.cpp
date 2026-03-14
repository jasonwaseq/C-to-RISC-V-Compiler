#include "mycc/opt/optimizer.h"

#include <algorithm>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mycc::opt {

namespace {

using TempSet = std::unordered_set<int>;

std::vector<int> collectSuccessors(const ir::BasicBlock& block) {
    if (!block.terminator.has_value()) {
        return {};
    }

    return std::visit(
        [](const auto& term) -> std::vector<int> {
            using T = std::decay_t<decltype(term)>;
            if constexpr (std::is_same_v<T, ir::JumpTerminator>) {
                return {term.target};
            } else if constexpr (std::is_same_v<T, ir::BranchTerminator>) {
                return {term.true_target, term.false_target};
            } else {
                return {};
            }
        },
        block.terminator.value());
}

void addValueUse(const ir::Value& value, TempSet& uses) {
    if (value.kind == ir::Value::Kind::Temp) {
        uses.insert(value.temp_id);
    }
}

TempSet instructionUses(const ir::Instruction& instruction) {
    TempSet uses;
    std::visit(
        [&uses](const auto& inst) {
            using T = std::decay_t<decltype(inst)>;
            if constexpr (std::is_same_v<T, ir::CopyInst>) {
                addValueUse(inst.src, uses);
            } else if constexpr (std::is_same_v<T, ir::UnaryInst>) {
                addValueUse(inst.operand, uses);
            } else if constexpr (std::is_same_v<T, ir::BinaryInst>) {
                addValueUse(inst.lhs, uses);
                addValueUse(inst.rhs, uses);
            } else if constexpr (std::is_same_v<T, ir::CallInst>) {
                for (const auto& arg : inst.args) {
                    addValueUse(arg, uses);
                }
            } else if constexpr (std::is_same_v<T, ir::LoadInst>) {
                addValueUse(inst.address, uses);
            } else if constexpr (std::is_same_v<T, ir::StoreInst>) {
                addValueUse(inst.address, uses);
                addValueUse(inst.value, uses);
            }
        },
        instruction);
    return uses;
}

std::optional<int> instructionDst(const ir::Instruction& instruction) {
    return std::visit(
        [](const auto& inst) -> std::optional<int> {
            using T = std::decay_t<decltype(inst)>;
            if constexpr (std::is_same_v<T, ir::LoadConstInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::CopyInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::UnaryInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::BinaryInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::CallInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::AddressOfTempInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::AddressOfStackObjectInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::AddressOfGlobalInst>) {
                return inst.dst;
            } else if constexpr (std::is_same_v<T, ir::LoadInst>) {
                return inst.dst;
            } else {
                return std::nullopt;
            }
        },
        instruction);
}

bool hasSideEffects(const ir::Instruction& instruction) {
    return std::holds_alternative<ir::CallInst>(instruction) || std::holds_alternative<ir::StoreInst>(instruction);
}

TempSet terminatorUses(const ir::Terminator& terminator) {
    TempSet uses;
    std::visit(
        [&uses](const auto& term) {
            using T = std::decay_t<decltype(term)>;
            if constexpr (std::is_same_v<T, ir::BranchTerminator>) {
                addValueUse(term.condition, uses);
            } else if constexpr (std::is_same_v<T, ir::ReturnTerminator>) {
                if (term.value.has_value()) {
                    addValueUse(term.value.value(), uses);
                }
            }
        },
        terminator);
    return uses;
}

ir::Value evaluateUnary(ir::UnaryOp op, const ir::Value& operand) {
    if (operand.kind != ir::Value::Kind::Constant) {
        return ir::Value::constant(0);
    }

    if (op == ir::UnaryOp::Negate) {
        return ir::Value::constant(-operand.constant_value);
    }
    return ir::Value::constant(operand.constant_value == 0 ? 1 : 0);
}

std::optional<ir::Value> evaluateBinary(ir::BinaryOp op, const ir::Value& lhs, const ir::Value& rhs) {
    if (lhs.kind != ir::Value::Kind::Constant || rhs.kind != ir::Value::Kind::Constant) {
        return std::nullopt;
    }

    const std::int32_t a = lhs.constant_value;
    const std::int32_t b = rhs.constant_value;
    switch (op) {
        case ir::BinaryOp::Add: return ir::Value::constant(a + b);
        case ir::BinaryOp::Subtract: return ir::Value::constant(a - b);
        case ir::BinaryOp::Multiply: return ir::Value::constant(a * b);
        case ir::BinaryOp::Divide:
            if (b == 0) return std::nullopt;
            return ir::Value::constant(a / b);
        case ir::BinaryOp::Modulo:
            if (b == 0) return std::nullopt;
            return ir::Value::constant(a % b);
        case ir::BinaryOp::Less: return ir::Value::constant(a < b ? 1 : 0);
        case ir::BinaryOp::LessEqual: return ir::Value::constant(a <= b ? 1 : 0);
        case ir::BinaryOp::Greater: return ir::Value::constant(a > b ? 1 : 0);
        case ir::BinaryOp::GreaterEqual: return ir::Value::constant(a >= b ? 1 : 0);
        case ir::BinaryOp::Equal: return ir::Value::constant(a == b ? 1 : 0);
        case ir::BinaryOp::NotEqual: return ir::Value::constant(a != b ? 1 : 0);
    }

    return std::nullopt;
}

bool runConstantFolding(ir::Function& function) {
    bool changed = false;

    for (auto& block : function.blocks) {
        for (auto& instruction : block.instructions) {
            if (auto* unary = std::get_if<ir::UnaryInst>(&instruction)) {
                if (unary->operand.kind == ir::Value::Kind::Constant) {
                    const ir::Value folded = evaluateUnary(unary->op, unary->operand);
                    instruction = ir::LoadConstInst{unary->dst, folded.constant_value};
                    changed = true;
                }
                continue;
            }

            if (auto* binary = std::get_if<ir::BinaryInst>(&instruction)) {
                const auto folded = evaluateBinary(binary->op, binary->lhs, binary->rhs);
                if (folded.has_value()) {
                    instruction = ir::LoadConstInst{binary->dst, folded->constant_value};
                    changed = true;
                }
                continue;
            }

            if (auto* copy = std::get_if<ir::CopyInst>(&instruction)) {
                if (copy->src.kind == ir::Value::Kind::Constant) {
                    instruction = ir::LoadConstInst{copy->dst, copy->src.constant_value};
                    changed = true;
                }
            }
        }

        if (block.terminator.has_value()) {
            auto* branch = std::get_if<ir::BranchTerminator>(&block.terminator.value());
            if (branch != nullptr && branch->condition.kind == ir::Value::Kind::Constant) {
                const int target = branch->condition.constant_value != 0 ? branch->true_target : branch->false_target;
                block.terminator = ir::JumpTerminator{target};
                changed = true;
            }
        }
    }

    return changed;
}

bool runAlgebraicSimplification(ir::Function& function) {
    bool changed = false;

    auto isConst = [](const ir::Value& value, std::int32_t constant) -> bool {
        return value.kind == ir::Value::Kind::Constant && value.constant_value == constant;
    };

    for (auto& block : function.blocks) {
        for (auto& instruction : block.instructions) {
            auto* binary = std::get_if<ir::BinaryInst>(&instruction);
            if (binary == nullptr) {
                continue;
            }

            switch (binary->op) {
                case ir::BinaryOp::Add:
                    if (isConst(binary->lhs, 0)) {
                        instruction = ir::CopyInst{binary->dst, binary->rhs};
                        changed = true;
                    } else if (isConst(binary->rhs, 0)) {
                        instruction = ir::CopyInst{binary->dst, binary->lhs};
                        changed = true;
                    }
                    break;
                case ir::BinaryOp::Subtract:
                    if (isConst(binary->rhs, 0)) {
                        instruction = ir::CopyInst{binary->dst, binary->lhs};
                        changed = true;
                    }
                    break;
                case ir::BinaryOp::Multiply:
                    if (isConst(binary->lhs, 0) || isConst(binary->rhs, 0)) {
                        instruction = ir::LoadConstInst{binary->dst, 0};
                        changed = true;
                    } else if (isConst(binary->lhs, 1)) {
                        instruction = ir::CopyInst{binary->dst, binary->rhs};
                        changed = true;
                    } else if (isConst(binary->rhs, 1)) {
                        instruction = ir::CopyInst{binary->dst, binary->lhs};
                        changed = true;
                    }
                    break;
                case ir::BinaryOp::Divide:
                    if (isConst(binary->rhs, 1)) {
                        instruction = ir::CopyInst{binary->dst, binary->lhs};
                        changed = true;
                    }
                    break;
                case ir::BinaryOp::Modulo:
                    if (isConst(binary->rhs, 1)) {
                        instruction = ir::LoadConstInst{binary->dst, 0};
                        changed = true;
                    }
                    break;
                default:
                    break;
            }
        }
    }

    return changed;
}

ir::Value resolveReplacement(
    ir::Value value,
    const std::unordered_map<int, ir::Value>& replacements,
    std::unordered_set<int>& visiting) {
    if (value.kind == ir::Value::Kind::Constant) {
        return value;
    }

    const auto it = replacements.find(value.temp_id);
    if (it == replacements.end()) {
        return value;
    }

    if (visiting.find(value.temp_id) != visiting.end()) {
        return value;
    }

    visiting.insert(value.temp_id);
    ir::Value resolved = it->second;
    if (resolved.kind == ir::Value::Kind::Temp) {
        resolved = resolveReplacement(resolved, replacements, visiting);
    }
    visiting.erase(value.temp_id);
    return resolved;
}

bool runCopyAndConstantPropagation(ir::Function& function) {
    std::unordered_map<int, int> def_count;
    std::unordered_map<int, ir::Value> direct_replacement;

    for (const auto& block : function.blocks) {
        for (const auto& instruction : block.instructions) {
            const auto dst = instructionDst(instruction);
            if (!dst.has_value()) {
                continue;
            }

            ++def_count[dst.value()];

            if (const auto* load = std::get_if<ir::LoadConstInst>(&instruction)) {
                direct_replacement[load->dst] = ir::Value::constant(load->value);
            } else if (const auto* copy = std::get_if<ir::CopyInst>(&instruction)) {
                direct_replacement[copy->dst] = copy->src;
            }
        }
    }

    std::unordered_map<int, ir::Value> replacements;
    for (const auto& [temp, value] : direct_replacement) {
        if (def_count[temp] == 1) {
            replacements[temp] = value;
        }
    }

    bool changed = false;
    auto rewriteValue = [&](ir::Value& value) {
        std::unordered_set<int> visiting;
        const ir::Value resolved = resolveReplacement(value, replacements, visiting);
        if (resolved.kind != value.kind ||
            resolved.temp_id != value.temp_id ||
            resolved.constant_value != value.constant_value) {
            value = resolved;
            changed = true;
        }
    };

    for (auto& block : function.blocks) {
        for (auto& instruction : block.instructions) {
            std::visit(
                [&](auto& inst) {
                    using T = std::decay_t<decltype(inst)>;
                    if constexpr (std::is_same_v<T, ir::CopyInst>) {
                        rewriteValue(inst.src);
                    } else if constexpr (std::is_same_v<T, ir::UnaryInst>) {
                        rewriteValue(inst.operand);
                    } else if constexpr (std::is_same_v<T, ir::BinaryInst>) {
                        rewriteValue(inst.lhs);
                        rewriteValue(inst.rhs);
                    } else if constexpr (std::is_same_v<T, ir::CallInst>) {
                        for (auto& arg : inst.args) {
                            rewriteValue(arg);
                        }
                    } else if constexpr (std::is_same_v<T, ir::LoadInst>) {
                        rewriteValue(inst.address);
                    } else if constexpr (std::is_same_v<T, ir::StoreInst>) {
                        rewriteValue(inst.address);
                        rewriteValue(inst.value);
                    }
                },
                instruction);
        }

        if (block.terminator.has_value()) {
            std::visit(
                [&](auto& term) {
                    using T = std::decay_t<decltype(term)>;
                    if constexpr (std::is_same_v<T, ir::BranchTerminator>) {
                        rewriteValue(term.condition);
                    } else if constexpr (std::is_same_v<T, ir::ReturnTerminator>) {
                        if (term.value.has_value()) {
                            auto value = term.value.value();
                            rewriteValue(value);
                            term.value = value;
                        }
                    }
                },
                block.terminator.value());
        }
    }

    return changed;
}

bool runDeadCodeElimination(ir::Function& function) {
    const std::size_t block_count = function.blocks.size();
    std::vector<TempSet> use(block_count), def(block_count), live_in(block_count), live_out(block_count);

    for (std::size_t i = 0; i < block_count; ++i) {
        const auto& block = function.blocks[i];
        TempSet defined;

        for (const auto& instruction : block.instructions) {
            for (int temp : instructionUses(instruction)) {
                if (defined.find(temp) == defined.end()) {
                    use[i].insert(temp);
                }
            }

            const auto dst = instructionDst(instruction);
            if (dst.has_value()) {
                def[i].insert(dst.value());
                defined.insert(dst.value());
            }
        }

        if (block.terminator.has_value()) {
            for (int temp : terminatorUses(block.terminator.value())) {
                if (defined.find(temp) == defined.end()) {
                    use[i].insert(temp);
                }
            }
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (int i = static_cast<int>(block_count) - 1; i >= 0; --i) {
            TempSet new_live_out;
            for (int succ : collectSuccessors(function.blocks[i])) {
                if (succ >= 0 && succ < static_cast<int>(block_count)) {
                    new_live_out.insert(live_in[succ].begin(), live_in[succ].end());
                }
            }

            TempSet new_live_in = use[i];
            for (int temp : new_live_out) {
                if (def[i].find(temp) == def[i].end()) {
                    new_live_in.insert(temp);
                }
            }

            if (new_live_out != live_out[i] || new_live_in != live_in[i]) {
                live_out[i] = std::move(new_live_out);
                live_in[i] = std::move(new_live_in);
                changed = true;
            }
        }
    }

    bool removed_any = false;
    for (std::size_t i = 0; i < block_count; ++i) {
        auto& block = function.blocks[i];
        TempSet live = live_out[i];

        if (block.terminator.has_value()) {
            for (int temp : terminatorUses(block.terminator.value())) {
                live.insert(temp);
            }
        }

        std::vector<ir::Instruction> kept;
        kept.reserve(block.instructions.size());
        for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
            auto& instruction = *it;
            const auto dst = instructionDst(instruction);
            const TempSet uses = instructionUses(instruction);
            const bool side_effect = hasSideEffects(instruction);

            bool keep = true;
            if (dst.has_value() && !side_effect && live.find(dst.value()) == live.end()) {
                keep = false;
            }

            if (keep) {
                if (dst.has_value()) {
                    live.erase(dst.value());
                }
                for (int temp : uses) {
                    live.insert(temp);
                }
                kept.push_back(instruction);
            } else {
                removed_any = true;
            }
        }

        std::reverse(kept.begin(), kept.end());
        block.instructions = std::move(kept);
    }

    return removed_any;
}

bool removeUnreachableBlocks(ir::Function& function) {
    if (function.blocks.empty()) {
        return false;
    }

    std::unordered_set<int> reachable;
    std::queue<int> worklist;

    worklist.push(function.entry_block);
    reachable.insert(function.entry_block);

    while (!worklist.empty()) {
        const int id = worklist.front();
        worklist.pop();
        if (id < 0 || id >= static_cast<int>(function.blocks.size())) {
            continue;
        }

        for (int succ : collectSuccessors(function.blocks[id])) {
            if (reachable.insert(succ).second) {
                worklist.push(succ);
            }
        }
    }

    if (reachable.size() == function.blocks.size()) {
        return false;
    }

    std::unordered_map<int, int> new_id;
    std::vector<ir::BasicBlock> new_blocks;
    new_blocks.reserve(reachable.size());

    for (const auto& block : function.blocks) {
        if (reachable.find(block.id) == reachable.end()) {
            continue;
        }
        const int mapped = static_cast<int>(new_blocks.size());
        new_id[block.id] = mapped;
        new_blocks.push_back(block);
        new_blocks.back().id = mapped;
    }

    for (auto& block : new_blocks) {
        if (!block.terminator.has_value()) {
            continue;
        }
        std::visit(
            [&](auto& term) {
                using T = std::decay_t<decltype(term)>;
                if constexpr (std::is_same_v<T, ir::JumpTerminator>) {
                    term.target = new_id[term.target];
                } else if constexpr (std::is_same_v<T, ir::BranchTerminator>) {
                    term.true_target = new_id[term.true_target];
                    term.false_target = new_id[term.false_target];
                }
            },
            block.terminator.value());
    }

    function.entry_block = new_id[function.entry_block];
    function.blocks = std::move(new_blocks);
    return true;
}

int resolveJumpTarget(const ir::Function& function, int target) {
    std::unordered_set<int> visited;
    int current = target;

    while (current >= 0 && current < static_cast<int>(function.blocks.size())) {
        if (!visited.insert(current).second) {
            break;
        }

        const auto& block = function.blocks[current];
        if (!block.terminator.has_value() || !block.instructions.empty()) {
            break;
        }

        const auto* jump = std::get_if<ir::JumpTerminator>(&block.terminator.value());
        if (jump == nullptr || jump->target == current) {
            break;
        }
        current = jump->target;
    }

    return current;
}

bool simplifyJumpTargets(ir::Function& function) {
    bool changed = false;

    for (auto& block : function.blocks) {
        if (!block.terminator.has_value()) {
            continue;
        }

        if (auto* jump = std::get_if<ir::JumpTerminator>(&block.terminator.value())) {
            const int resolved = resolveJumpTarget(function, jump->target);
            if (resolved != jump->target) {
                jump->target = resolved;
                changed = true;
            }
            continue;
        }

        if (auto* branch = std::get_if<ir::BranchTerminator>(&block.terminator.value())) {
            const int resolved_true = resolveJumpTarget(function, branch->true_target);
            const int resolved_false = resolveJumpTarget(function, branch->false_target);
            if (resolved_true != branch->true_target || resolved_false != branch->false_target) {
                branch->true_target = resolved_true;
                branch->false_target = resolved_false;
                changed = true;
            }
            if (branch->true_target == branch->false_target) {
                block.terminator = ir::JumpTerminator{branch->true_target};
                changed = true;
            }
        }
    }

    return changed;
}

bool optimizeFunctionO1(ir::Function& function) {
    bool changed_any = false;

    // Small fixpoint loop keeps the pass implementation simple while allowing
    // one pass to expose opportunities for the next.
    for (int iter = 0; iter < 6; ++iter) {
        bool changed = false;
        changed |= runConstantFolding(function);
        changed |= runAlgebraicSimplification(function);
        changed |= runCopyAndConstantPropagation(function);
        changed |= runConstantFolding(function);
        changed |= simplifyJumpTargets(function);
        changed |= runDeadCodeElimination(function);
        changed |= removeUnreachableBlocks(function);
        changed_any |= changed;
        if (!changed) {
            break;
        }
    }

    return changed_any;
}

}  // namespace

bool Optimizer::runO1(ir::Program& program) const {
    bool changed = false;
    for (auto& function : program.functions) {
        changed |= optimizeFunctionO1(function);
    }
    return changed;
}

}  // namespace mycc::opt
