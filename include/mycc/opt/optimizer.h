#pragma once

#include "mycc/ir/ir.h"

namespace mycc::opt {

class Optimizer {
public:
    // Runs a small O1-style pipeline over IR. Returns true if any function changed.
    bool runO1(ir::Program& program) const;
};

}  // namespace mycc::opt
