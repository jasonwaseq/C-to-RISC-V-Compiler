#pragma once

#include <string>

#include "mycc/ir/ir.h"

namespace mycc::ir {

[[nodiscard]] std::string printProgram(const Program& program);

}  // namespace mycc::ir
