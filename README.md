# C-to-RISC-V-Compiler: C Subset to RISC-V RV32I Compiler

## How the compiler works

Pipeline:

`C source -> Lexer -> Parser -> AST -> Semantic Analysis -> IR -> Optimization -> RV32I Codegen`

### 1) Lexical analysis (`src/lexer`, `include/.../lexer`)
- Handwritten lexer tokenizes keywords, identifiers, literals, operators, punctuation, and comments.
- Every token carries source location (`line`, `column`, offset) for diagnostics.
- Invalid characters and malformed literals are reported through the shared diagnostic engine.

### 2) Parsing + AST construction (`src/parser`, `src/ast`)
- Handwritten recursive-descent parser with precedence levels:
  assignment -> logical OR/AND -> equality -> relational -> additive -> multiplicative -> unary -> postfix -> primary.
- Builds a typed AST for:
  expressions (`UnaryExpr`, `BinaryExpr`, `AssignExpr`, `CallExpr`, `IndexExpr`, etc.),
  statements (`IfStmt`, `WhileStmt`, `ForStmt`, `BreakStmt`, `ContinueStmt`, `ReturnStmt`, blocks),
  top-level declarations (functions and globals).

### 3) Semantic analysis (`src/sema`, `include/.../sema`)
- Resolves names and validates meaning:
  - scope stack for locals/params,
  - global symbol table,
  - function signature table.
- Checks include:
  - undefined variables/functions,
  - duplicate declarations/definitions,
  - function/global name conflicts,
  - call arity/type mismatch,
  - assignment lvalue/type compatibility,
  - loop-only rules for `break` / `continue`,
  - global initializer constant-expression rule.

### 4) IR lowering (`src/ir`, `include/.../ir`)
- Lowers AST to a 3-address-style IR with explicit CFG:
  - functions contain basic blocks,
  - blocks contain instructions + one terminator (`jmp`, `br`, `ret`).
- Value model: virtual temporaries + constants.
- Memory-aware ops:
  - `addrof` temp/stack/global,
  - `load`, `store`,
  - stack objects for local arrays,
  - global objects metadata for `.data` emission.

### 5) Optimization (`src/opt`, `include/.../opt`)
- `--O1` runs lightweight IR passes:
  - constant folding,
  - algebraic simplification,
  - copy/constant propagation,
  - dead code elimination,
  - jump simplification + unreachable block removal.
- Side-effecting ops (`store`, `call`) are handled conservatively for correctness.

### 6) RV32I code generation (`src/codegen`, `include/.../codegen`)
- Emits textual RV32I assembly.
- Calling convention model:
  - args 1-8 in `a0..a7`,
  - extra args on caller stack area,
  - return value in `a0`.
- Function frame:
  - saves `ra`, `s0`, and pinned callee-saved regs when used,
  - uses stack slots for temps/locals,
  - keeps locals/arrays/address-taking correct via explicit stack/object offsets.
- Globals emit in `.data` (`.word` / `.zero`), functions emit in `.text`.
- RV32I-only arithmetic helpers are emitted for multiply/divide/modulo.

### 7) Diagnostics (`src/common`, `include/.../common`)
- All stages report through one diagnostic engine.
- Errors include filename, line/column, message, source snippet, and caret marker.

---

## How to run everything

All commands below are from repo root.

### A) Build

```powershell
cmake -S . -B build
cmake --build build --config Debug
```

### B) Compiler CLI

```text
C-to-RISC-V-Compiler <input.c> [-o output.s] [--dump-tokens] [--dump-ast] [--dump-ir] [--O1]
```

Windows examples:

```powershell
.\build\Debug\C-to-RISC-V-Compiler.exe examples\basic\add.c -o add.s
.\build\Debug\C-to-RISC-V-Compiler.exe examples\extensions\pointer_array.c --dump-ir --O1
.\build\Debug\C-to-RISC-V-Compiler.exe examples\extensions\globals.c --dump-ast
```

### C) Run all tests

```powershell
ctest --test-dir build -C Debug --output-on-failure
```

Run specific suites:

```powershell
ctest --test-dir build -C Debug -R lexer_tests --output-on-failure
ctest --test-dir build -C Debug -R parser_tests --output-on-failure
ctest --test-dir build -C Debug -R sema_tests --output-on-failure
ctest --test-dir build -C Debug -R ir_tests --output-on-failure
ctest --test-dir build -C Debug -R opt_tests --output-on-failure
ctest --test-dir build -C Debug -R codegen_tests --output-on-failure
ctest --test-dir build -C Debug -R riscv_toolchain_tests --output-on-failure
```

### D) RISC-V toolchain validation (full runtime path in WSL)

Inside WSL Ubuntu (recommended for exact `riscv64-linux-gnu-gcc` + `qemu-riscv32`):

```bash
sudo apt-get update
sudo apt-get install -y gcc-riscv64-linux-gnu qemu-user
```

Confirm:

```bash
riscv64-linux-gnu-gcc --version
qemu-riscv32 --version
```

Then build and run tests in WSL:

```bash
cd /mnt/c/Users/jason/Documents/C-to-RISC-V-Compiler
cmake -S . -B build-wsl
cmake --build build-wsl
ctest --test-dir build-wsl --output-on-failure
ctest --test-dir build-wsl -R riscv_toolchain_tests --output-on-failure --verbose
```

### E) End-to-end examples you should run

```powershell
.\build\Debug\C-to-RISC-V-Compiler.exe examples\control_flow\break_continue.c -o break_continue.s --O1
.\build\Debug\C-to-RISC-V-Compiler.exe examples\extensions\pointer_diff.c -o pointer_diff.s --dump-ir --O1
.\build\Debug\C-to-RISC-V-Compiler.exe examples\extensions\globals.c -o globals.s --dump-ir --O1
```
