cmake_minimum_required(VERSION 3.10)

enable_testing()

# ---- Lexer unit test -------------------------------------------------
add_executable(test_lexer
    lexer/test_lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
)
target_include_directories(test_lexer PRIVATE ${PROJECT_SOURCE_DIR}/compiler/include)
target_compile_options(test_lexer PRIVATE -Wall -Wextra)

add_test(NAME lexer_hello
         COMMAND test_lexer ${CMAKE_CURRENT_SOURCE_DIR}/programs/valid/hello.suru)
