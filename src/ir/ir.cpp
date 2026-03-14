#include "mycc/ir/ir.h"

namespace mycc::ir {

Value Value::temp(int id) {
    return Value{Kind::Temp, id, 0};
}

Value Value::constant(std::int32_t value) {
    return Value{Kind::Constant, -1, value};
}

const char* unaryOpToString(UnaryOp op) {
    switch (op) {
        case UnaryOp::Negate: return "neg";
        case UnaryOp::LogicalNot: return "lnot";
    }
    return "unknown-unary";
}

const char* binaryOpToString(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "add";
        case BinaryOp::Subtract: return "sub";
        case BinaryOp::Multiply: return "mul";
        case BinaryOp::Divide: return "div";
        case BinaryOp::Modulo: return "mod";
        case BinaryOp::Less: return "lt";
        case BinaryOp::LessEqual: return "le";
        case BinaryOp::Greater: return "gt";
        case BinaryOp::GreaterEqual: return "ge";
        case BinaryOp::Equal: return "eq";
        case BinaryOp::NotEqual: return "ne";
    }
    return "unknown-binary";
}

}  // namespace mycc::ir
