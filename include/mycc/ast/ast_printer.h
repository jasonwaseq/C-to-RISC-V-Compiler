#pragma once

#include <string>

#include "mycc/ast/ast.h"

namespace mycc::ast {

[[nodiscard]] std::string printProgram(const Program& program);

}  // namespace mycc::ast
