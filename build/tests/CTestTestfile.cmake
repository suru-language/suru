# CMake generated Testfile for 
# Source directory: /home/error51/project/suru/tests
# Build directory: /home/error51/project/suru/build/tests
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(lexer_cases "/home/error51/project/suru/build/tests/test_lexer_cases")
set_tests_properties(lexer_cases PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;11;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(parser_cases "/home/error51/project/suru/build/tests/test_parser")
set_tests_properties(parser_cases PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;21;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(semantic_cases "/home/error51/project/suru/build/tests/test_semantic")
set_tests_properties(semantic_cases PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;32;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(ir_cases "/home/error51/project/suru/build/tests/test_ir")
set_tests_properties(ir_cases PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;44;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(e2e_cases "/home/error51/project/suru/build/tests/test_e2e")
set_tests_properties(e2e_cases PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;52;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(lexer_hello "/home/error51/project/suru/build/tests/test_lexer" "/home/error51/project/suru/tests/programs/valid/hello.suru")
set_tests_properties(lexer_hello PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;59;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(lexer_arithmetic "/home/error51/project/suru/build/tests/test_lexer" "/home/error51/project/suru/tests/programs/valid/arithmetic.suru")
set_tests_properties(lexer_arithmetic PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;59;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(lexer_conditional "/home/error51/project/suru/build/tests/test_lexer" "/home/error51/project/suru/tests/programs/valid/conditional.suru")
set_tests_properties(lexer_conditional PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;59;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(lexer_function "/home/error51/project/suru/build/tests/test_lexer" "/home/error51/project/suru/tests/programs/valid/function.suru")
set_tests_properties(lexer_function PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;59;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(lexer_expression "/home/error51/project/suru/build/tests/test_lexer" "/home/error51/project/suru/tests/programs/valid/expression.suru")
set_tests_properties(lexer_expression PROPERTIES  _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;59;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(invalid_unterminated_text "/home/error51/project/suru/build/compiler/suru" "check" "/home/error51/project/suru/tests/programs/invalid/unterminated_text.suru")
set_tests_properties(invalid_unterminated_text PROPERTIES  WILL_FAIL "TRUE" _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;65;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
add_test(invalid_unexpected_char "/home/error51/project/suru/build/compiler/suru" "check" "/home/error51/project/suru/tests/programs/invalid/unexpected_char.suru")
set_tests_properties(invalid_unexpected_char PROPERTIES  WILL_FAIL "TRUE" _BACKTRACE_TRIPLES "/home/error51/project/suru/tests/CMakeLists.txt;70;add_test;/home/error51/project/suru/tests/CMakeLists.txt;0;")
