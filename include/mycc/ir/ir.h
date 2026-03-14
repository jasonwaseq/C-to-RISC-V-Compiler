#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace mycc::ir {

struct Value {
    enum class Kind {
        Temp,
        Constant
    };

    static Value temp(int id);
    static Value constant(std::int32_t value);

    Kind kind = Kind::Constant;
    int temp_id = -1;
    std::int32_t constant_value = 0;
};

enum class UnaryOp {
    Negate,
    LogicalNot
};

enum class BinaryOp {
    Add,
    Subtract,
    Multiply,
    Divide,
    Modulo,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Equal,
    NotEqual
};

struct LoadConstInst {
    int dst = -1;
    std::int32_t value = 0;
};

struct CopyInst {
    int dst = -1;
    Value src{};
};

struct UnaryInst {
    int dst = -1;
    UnaryOp op = UnaryOp::Negate;
    Value operand{};
};

struct BinaryInst {
    int dst = -1;
    BinaryOp op = BinaryOp::Add;
    Value lhs{};
    Value rhs{};
};

struct CallInst {
    std::optional<int> dst;
    std::string callee;
    std::vector<Value> args;
};

struct AddressOfTempInst {
    int dst = -1;
    int temp_id = -1;
};

struct AddressOfStackObjectInst {
    int dst = -1;
    int object_id = -1;
};

struct AddressOfGlobalInst {
    int dst = -1;
    std::string global_name;
};

struct LoadInst {
    int dst = -1;
    Value address{};
};

struct StoreInst {
    Value address{};
    Value value{};
};

using Instruction = std::variant<LoadConstInst, CopyInst, UnaryInst, BinaryInst, CallInst,
                                 AddressOfTempInst, AddressOfStackObjectInst, AddressOfGlobalInst, LoadInst,
                                 StoreInst>;

struct JumpTerminator {
    int target = -1;
};

struct BranchTerminator {
    Value condition{};
    int true_target = -1;
    int false_target = -1;
};

struct ReturnTerminator {
    std::optional<Value> value;
};

using Terminator = std::variant<JumpTerminator, BranchTerminator, ReturnTerminator>;

struct BasicBlock {
    int id = -1;
    std::vector<Instruction> instructions;
    std::optional<Terminator> terminator;
};

struct StackObject {
    int id = -1;
    int size_bytes = 0;
};

struct GlobalObject {
    std::string name;
    int size_bytes = 0;
    bool has_word_initializer = false;
    std::int32_t word_initializer = 0;
};

struct Function {
    std::string name;
    std::vector<int> parameter_temps;
    std::vector<StackObject> stack_objects;
    std::vector<BasicBlock> blocks;
    int entry_block = 0;
};

struct Program {
    std::vector<GlobalObject> globals;
    std::vector<Function> functions;
};

[[nodiscard]] const char* unaryOpToString(UnaryOp op);
[[nodiscard]] const char* binaryOpToString(BinaryOp op);

}  // namespace mycc::ir
