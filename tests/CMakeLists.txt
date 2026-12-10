cmake_minimum_required(VERSION 3.10)

enable_testing()

include_directories(${PROJECT_SOURCE_DIR}/compiler/include)
set(LEXER_SRC ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c)

# ---- Assertion-based lexer test suite --------------------------------
add_executable(test_lexer_cases lexer/test_lexer_cases.c ${LEXER_SRC})
target_compile_options(test_lexer_cases PRIVATE -Wall -Wextra)
add_test(NAME lexer_cases COMMAND test_lexer_cases)

# ---- Token-dump smoke tests over valid program fixtures --------------
add_executable(test_lexer lexer/test_lexer.c ${LEXER_SRC})
target_compile_options(test_lexer PRIVATE -Wall -Wextra)

foreach(prog hello arithmetic conditional function expression)
    add_test(NAME lexer_${prog}
             COMMAND test_lexer ${CMAKE_CURRENT_SOURCE_DIR}/programs/valid/${prog}.suru)
endforeach()
