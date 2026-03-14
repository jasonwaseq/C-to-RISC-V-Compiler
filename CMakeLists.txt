cmake_minimum_required(VERSION 3.16)
project(mycc VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(mycc_lib
    src/common/diagnostic.cpp
    src/lexer/token.cpp
    src/lexer/lexer.cpp
    src/ast/ast.cpp
    src/ast/ast_printer.cpp
    src/parser/parser.cpp
    src/sema/sema.cpp
    src/ir/ir.cpp
    src/ir/ir_printer.cpp
    src/ir/lowering.cpp
    src/opt/optimizer.cpp
    src/codegen/codegen.cpp
)

target_include_directories(mycc_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

add_executable(mycc
    src/main.cpp
)

set_target_properties(mycc PROPERTIES
    OUTPUT_NAME "C-to-RISC-V-Compiler"
)

target_link_libraries(mycc
    PRIVATE
        mycc_lib
)

enable_testing()
add_subdirectory(tests)
