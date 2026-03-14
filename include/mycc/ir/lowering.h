#pragma once

#include "mycc/ast/ast.h"
#include "mycc/ir/ir.h"

namespace mycc::ir {

class IrLowerer {
public:
    [[nodiscard]] Program lower(const ast::Program& ast_program);
};

}  // namespace mycc::ir
