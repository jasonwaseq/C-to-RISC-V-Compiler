# Compiler Pipeline (Planned)

`C source -> Lexer -> Parser -> AST -> Semantic Analysis -> IR -> Optimization -> RV32I Codegen`

Phase 1 status:
- Implemented: diagnostics + lexer + token dumping CLI + lexer tests

Phase 2 status:
- Implemented: recursive descent parser + AST model + AST pretty-printer + parser tests

Phase 3 status:
- Implemented: semantic analysis (scopes, symbol tables, undefined names, duplicate definitions, arity checks)

Phase 4 status:
- Implemented: TAC-style IR (basic blocks, terminators, virtual temporaries) + AST-to-IR lowering + IR printer

Phase 5 status:
- Implemented: O1 optimization pipeline over IR (constant folding, algebraic simplification, propagation, DCE)

Phase 6 status:
- Implemented: RV32I codegen (stack frame, calls, branches, returns, and arithmetic helpers)

Phase 7 status:
- Implemented: end-to-end loop control (`break` / `continue`) through parser, sema, IR, and codegen
- Implemented: diagnostic source snippets with caret markers
- Implemented: basic register-allocation polish (hot temporaries pinned to `s1-s3`)
- Implemented: optional RISC-V cross-toolchain e2e validation test (assemble/link/run when available)
- Added: new examples for loop control and extension diagnostics

Phase 8 status:
- Implemented: typed AST for `int`, `int*`, and local `int[N]`
- Implemented: parser support for `&`, unary `*`, and `[]` indexing
- Implemented: semantic type checking for pointer/int compatibility and assignable lvalues
- Implemented: memory-aware IR (`addrof`, `load`, `store`, stack objects)
- Implemented: RV32I lowering for pointer/array reads/writes with stack-resident local arrays

Phase 9 status:
- Implemented: top-level global declarations (scalars + arrays) in parser/AST
- Implemented: semantic analysis for globals, global initializer const-expr checks, and function/global conflicts
- Implemented: IR globals + `addrof @global` and lowering for global loads/stores
- Implemented: backend `.data` emission for globals (`.word` / `.zero`)
- Implemented: pointer subtraction semantics (`ptr - ptr` lowers to byte diff / 4)
- Implemented: register allocation polish via simple live-interval linear scan for temp pinning
