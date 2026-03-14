#pragma once

#include <string>

#include "mycc/ir/ir.h"

namespace mycc::codegen {

class RiscvCodeGenerator {
public:
    // Emits RV32I assembly for the lowered IR program.
    [[nodiscard]] std::string emitProgram(const ir::Program& program);
};

}  // namespace mycc::codegen
