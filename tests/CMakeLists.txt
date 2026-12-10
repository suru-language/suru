cmake_minimum_required(VERSION 3.10)

enable_testing()

# Lexer test
add_executable(test_lexer lexer/test_lexer.c ../compiler/src/lexer/lexer.c)
target_include_directories(test_lexer PRIVATE ../compiler/include)
add_test(NAME lexer COMMAND test_lexer ${CMAKE_CURRENT_SOURCE_DIR}/programs/valid/hello.suru)
