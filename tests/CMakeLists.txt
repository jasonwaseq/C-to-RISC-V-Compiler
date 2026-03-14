add_executable(test_lexer
    lexer/test_lexer.cpp
)

target_link_libraries(test_lexer
    PRIVATE
        mycc_lib
)

add_test(NAME lexer_tests COMMAND test_lexer)

add_executable(test_parser
    parser/test_parser.cpp
)

target_link_libraries(test_parser
    PRIVATE
        mycc_lib
)

add_test(NAME parser_tests COMMAND test_parser)

add_executable(test_sema
    sema/test_sema.cpp
)

target_link_libraries(test_sema
    PRIVATE
        mycc_lib
)

add_test(NAME sema_tests COMMAND test_sema)

add_executable(test_ir
    ir/test_ir.cpp
)

target_link_libraries(test_ir
    PRIVATE
        mycc_lib
)

add_test(NAME ir_tests COMMAND test_ir)

add_executable(test_opt
    opt/test_opt.cpp
)

target_link_libraries(test_opt
    PRIVATE
        mycc_lib
)

add_test(NAME opt_tests COMMAND test_opt)

add_executable(test_codegen
    codegen/test_codegen.cpp
)

target_link_libraries(test_codegen
    PRIVATE
        mycc_lib
)

add_test(NAME codegen_tests COMMAND test_codegen)

add_executable(test_riscv_toolchain
    e2e/test_riscv_toolchain.cpp
)

target_link_libraries(test_riscv_toolchain
    PRIVATE
        mycc_lib
)

add_test(NAME riscv_toolchain_tests COMMAND test_riscv_toolchain)
