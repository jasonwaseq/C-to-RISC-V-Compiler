#include "mycc/ast/ast.h"

namespace mycc::ast {

std::string typeToString(const Type& type) {
    std::string out = "int";
    for (int i = 0; i < type.pointer_depth; ++i) {
        out += "*";
    }
    if (type.array_size.has_value()) {
        out += "[" + std::to_string(type.array_size.value()) + "]";
    }
    return out;
}

const char* unaryOpToString(UnaryOp op) {
    switch (op) {
        case UnaryOp::Negate: return "Negate";
        case UnaryOp::LogicalNot: return "LogicalNot";
        case UnaryOp::AddressOf: return "AddressOf";
        case UnaryOp::Dereference: return "Dereference";
    }

    return "UnknownUnaryOp";
}

const char* binaryOpToString(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "Add";
        case BinaryOp::Subtract: return "Subtract";
        case BinaryOp::Multiply: return "Multiply";
        case BinaryOp::Divide: return "Divide";
        case BinaryOp::Modulo: return "Modulo";
        case BinaryOp::Less: return "Less";
        case BinaryOp::LessEqual: return "LessEqual";
        case BinaryOp::Greater: return "Greater";
        case BinaryOp::GreaterEqual: return "GreaterEqual";
        case BinaryOp::Equal: return "Equal";
        case BinaryOp::NotEqual: return "NotEqual";
        case BinaryOp::LogicalAnd: return "LogicalAnd";
        case BinaryOp::LogicalOr: return "LogicalOr";
    }

    return "UnknownBinaryOp";
}

}  // namespace mycc::ast
