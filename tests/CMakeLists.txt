cmake_minimum_required(VERSION 3.10)

enable_testing()

include_directories(${PROJECT_SOURCE_DIR}/compiler/include)
set(LEXER_SRC ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c)

# ---- Assertion-based lexer test suite --------------------------------
add_executable(test_lexer_cases lexer/test_lexer_cases.c ${LEXER_SRC})
target_compile_options(test_lexer_cases PRIVATE -Wall -Wextra)
add_test(NAME lexer_cases COMMAND test_lexer_cases)

# ---- Source-span lexer regression tests ------------------------------
add_executable(test_lexer_spans lexer/test_lexer_spans.c ${LEXER_SRC})
target_compile_options(test_lexer_spans PRIVATE -Wall -Wextra)
add_test(NAME lexer_spans COMMAND test_lexer_spans)

# ---- Parser / AST test suite ----------------------------------------
add_executable(test_parser
    parser/test_parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
)
target_compile_options(test_parser PRIVATE -Wall -Wextra)
add_test(NAME parser_cases COMMAND test_parser)

# ---- Semantic test suite --------------------------------------------
add_executable(test_semantic
    semantic/test_semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
)
target_compile_options(test_semantic PRIVATE -Wall -Wextra)
add_test(NAME semantic_cases COMMAND test_semantic)

# ---- IR lowering + verification suite -------------------------------
add_executable(test_ir
    ir/test_ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
)
target_compile_options(test_ir PRIVATE -Wall -Wextra)
add_test(NAME ir_cases COMMAND test_ir)

# ---- 0.2 function tests ---------------------------------------------
add_executable(test_functions
    functions/test_functions.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
)
target_compile_options(test_functions PRIVATE -Wall -Wextra)
add_test(NAME functions_cases COMMAND test_functions)

# ---- 0.2 loop tests --------------------------------------------------
add_executable(test_loops
    loops/test_loops.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
)
target_compile_options(test_loops PRIVATE -Wall -Wextra)
add_test(NAME loops_cases COMMAND test_loops)

# ---- 0.2 optimizer tests ---------------------------------------------
add_executable(test_optimizer
    optimizer/test_optimizer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
    ${PROJECT_SOURCE_DIR}/compiler/src/optimizer/optimizer.c
)
target_compile_options(test_optimizer PRIVATE -Wall -Wextra)
add_test(NAME optimizer_cases COMMAND test_optimizer)
# ---- 0.3 list / collection tests -------------------------------------
add_executable(test_lists
    lists/test_lists.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
)
target_compile_options(test_lists PRIVATE -Wall -Wextra)
add_test(NAME lists_cases COMMAND test_lists)
# ---- 0.4 collection semantics tests ----------------------------------
add_executable(test_collections
    collections/test_collections.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
)
target_compile_options(test_collections PRIVATE -Wall -Wextra)
add_test(NAME collections_cases COMMAND test_collections)
# ---- 0.5 feature suite: sets, nesting, iteration, text ----------------
add_executable(test_collections05
    collections/test_collections05.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
)
target_compile_options(test_collections05 PRIVATE -Wall -Wextra)
add_test(NAME collections05_cases COMMAND test_collections05)

# ---- 0.6 feature suite: set algebra, text, sorted views ----------------
add_executable(test_collections06
    collections/test_collections06.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
)
target_compile_options(test_collections06 PRIVATE -Wall -Wextra)
add_test(NAME collections06_cases COMMAND test_collections06)

# ---- 0.6 self-hosted lexer differential harness ----------------------
add_executable(c_lexer_dump
    selfhost/c_lexer_dump.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
)
target_compile_options(c_lexer_dump PRIVATE -Wall -Wextra)
add_test(NAME selfhost_lexer
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-lexer.sh)
set_tests_properties(selfhost_lexer PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_LEXER_BIN=${CMAKE_BINARY_DIR}/tests/c_lexer_dump")

# ---- 0.7 self-hosted parser differential harness ----------------------
add_executable(c_parser_dump
    selfhost/c_parser_dump.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
)
target_compile_options(c_parser_dump PRIVATE -Wall -Wextra)
add_test(NAME selfhost_parser
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-parser.sh)
set_tests_properties(selfhost_parser PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_PARSER_BIN=${CMAKE_BINARY_DIR}/tests/c_parser_dump")

# ---- 0.8 C semantic reference dumper ---------------------------------
add_executable(c_semantic_dump
    selfhost/c_semantic_dump.c
    ${PROJECT_SOURCE_DIR}/compiler/src/lexer/lexer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/ast.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
    ${PROJECT_SOURCE_DIR}/compiler/src/parser/parser.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/semantic.c
    ${PROJECT_SOURCE_DIR}/compiler/src/semantic/modules.c
)
target_compile_options(c_semantic_dump PRIVATE -Wall -Wextra)
add_test(NAME selfhost_semantic
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-semantic.sh)
set_tests_properties(selfhost_semantic PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_SEMANTIC_BIN=${CMAKE_BINARY_DIR}/tests/c_semantic_dump")

# ---- 0.8 self-hosted IR differential harness -------------------------
add_test(NAME selfhost_ir
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-ir.sh)
set_tests_properties(selfhost_ir PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- 0.9 self-hosted filesystem module-mode harness ------------------
add_test(NAME selfhost_real
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-real.sh)
set_tests_properties(selfhost_real PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_SEMANTIC_BIN=${CMAKE_BINARY_DIR}/tests/c_semantic_dump")

# ---- 0.9 self-hosted IR verifier harness -----------------------------
add_test(NAME selfhost_verify
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-verify.sh)
set_tests_properties(selfhost_verify PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- 0.9 self-hosted IR optimizer harness ----------------------------
add_test(NAME selfhost_opt
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-opt.sh)
set_tests_properties(selfhost_opt PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- 0.9 self-hosted SIR 1 interchange harness -----------------------
add_test(NAME selfhost_sir
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-sir.sh)
set_tests_properties(selfhost_sir PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- 0.9 self-hosted native gate (SIR -> sir-build -> run) -----------
add_test(NAME selfhost_native
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-native.sh)
set_tests_properties(selfhost_native PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- 0.9 integrated driver harness (ast/sem/ir/optimized + SIR) ------
add_test(NAME selfhost_driver
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-driver.sh)
set_tests_properties(selfhost_driver PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_PARSER_BIN=${CMAKE_BINARY_DIR}/tests/c_parser_dump;C_SEMANTIC_BIN=${CMAKE_BINARY_DIR}/tests/c_semantic_dump")

# ---- 0.9 integrated pipeline determinism (all emit modes) ------------
add_test(NAME selfhost_pipeline
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-selfhost-pipeline.sh)
set_tests_properties(selfhost_pipeline PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- 0.11 SURU-written LLVM backend differential harness -------------
add_test(NAME llvm_backend
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-llvm-backend.sh)
set_tests_properties(llvm_backend PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru"
    TIMEOUT 1800)

# ---- 0.11 LLVM backend compiler self-build gate -----------------------
add_test(NAME llvm_selfbuild
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-llvm-selfbuild.sh)
set_tests_properties(llvm_selfbuild PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_PARSER_BIN=${CMAKE_BINARY_DIR}/tests/c_parser_dump;C_SEMANTIC_BIN=${CMAKE_BINARY_DIR}/tests/c_semantic_dump;LLVM_SELF_BUILD_DIR=${CMAKE_BINARY_DIR}/backend"
    TIMEOUT 2400)

# ---- 0.11 LLVM backend memory/reliability + failure paths -------------
add_test(NAME llvm_reliability
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-llvm-reliability.sh)
set_tests_properties(llvm_reliability PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_SIR_SANITIZED=${CMAKE_BINARY_DIR}/tests/c_sir_sanitized"
    TIMEOUT 1800)


# ---- 0.10 bootstrap reproducibility (B0 -> B1 -> B2, two runs) --------
add_test(NAME bootstrap_0_10
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-bootstrap-0.10.sh)
set_tests_properties(bootstrap_0_10 PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;C_SIR_SANITIZED=${CMAKE_BINARY_DIR}/tests/c_sir_sanitized"
    TIMEOUT 2400)

# ---- 0.9 sanitized C SIR adapter + verifier (ASan+UBSan) -------------
add_executable(c_sir_sanitized
    selfhost/c_sir_sanitized.c
    ${PROJECT_SOURCE_DIR}/compiler/src/sir/sir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
    ${PROJECT_SOURCE_DIR}/compiler/src/optimizer/optimizer.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
)
target_compile_options(c_sir_sanitized PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(c_sir_sanitized PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(c_sir_sanitized PRIVATE
        -fsanitize=address,undefined)
endif()
add_test(NAME sir_sanitized
         COMMAND c_sir_sanitized
                 --valid ${PROJECT_SOURCE_DIR}/tests/selfhost/sir_valid
                 --invalid ${PROJECT_SOURCE_DIR}/tests/selfhost/sir_invalid)
set_tests_properties(sir_sanitized PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1")

# ---- 0.14 ownership verifier fixture agreement (C + SURU) -----------
add_executable(test_ownership
    ownership/test_ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/sir/sir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ir.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/ownership.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ir/bounded.c
    ${PROJECT_SOURCE_DIR}/compiler/src/ast/types.c
)
target_compile_options(test_ownership PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(test_ownership PRIVATE
    SURU_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME ownership_verify
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-ownership-verify.sh)
set_tests_properties(ownership_verify PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;OWNERSHIP_C=${CMAKE_BINARY_DIR}/tests/test_ownership"
    TIMEOUT 900)

# ---- 0.4 runtime memory tests (sanitized where available) -----------
include(CheckCSourceCompiles)
check_c_source_compiles("int main(void){return 0;}" SURU_HAVE_SANITIZE)
add_executable(test_runtime_memory
    runtime/test_runtime_memory.c
    ${PROJECT_SOURCE_DIR}/runtime/suru_runtime.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_platform.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_bridge.c
)
target_include_directories(test_runtime_memory PRIVATE
    ${PROJECT_SOURCE_DIR}/runtime)
target_compile_options(test_runtime_memory PRIVATE -Wall -Wextra)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_runtime_memory PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(test_runtime_memory PRIVATE
        -fsanitize=address,undefined)
endif()
add_test(NAME runtime_memory COMMAND test_runtime_memory)
set_tests_properties(runtime_memory PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1")

add_executable(test_runtime_safety
    runtime/test_runtime_safety.c
    ${PROJECT_SOURCE_DIR}/runtime/suru_runtime.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_platform.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_bridge.c
)
target_include_directories(test_runtime_safety PRIVATE
    ${PROJECT_SOURCE_DIR}/runtime)
target_compile_options(test_runtime_safety PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_runtime_safety PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(test_runtime_safety PRIVATE
        -fsanitize=address,undefined)
endif()
add_test(NAME runtime_safety COMMAND test_runtime_safety)
set_tests_properties(runtime_safety PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1")

add_executable(test_runtime_debug
    runtime/test_runtime_safety.c
    ${PROJECT_SOURCE_DIR}/runtime/suru_runtime.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_platform.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_bridge.c
)
target_include_directories(test_runtime_debug PRIVATE
    ${PROJECT_SOURCE_DIR}/runtime)
target_compile_options(test_runtime_debug PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(test_runtime_debug PRIVATE SURU_RUNTIME_DEBUG)
add_test(NAME runtime_debug COMMAND test_runtime_debug)

# ---- 0.15 bounded-memory runtime foundation and vertical slice --------
add_executable(test_bounded_runtime
    bounded/test_bounded_runtime.c
    ${PROJECT_SOURCE_DIR}/runtime/bounded/bounded_runtime.c
    ${PROJECT_SOURCE_DIR}/runtime/bounded/bounded_text.c
    ${PROJECT_SOURCE_DIR}/runtime/bounded/bounded_list_text.c
    ${PROJECT_SOURCE_DIR}/runtime/platform/process_boundary.c
    ${PROJECT_SOURCE_DIR}/runtime/platform/allocation_boundary.c
)
target_include_directories(test_bounded_runtime PRIVATE
    ${PROJECT_SOURCE_DIR}/runtime/bounded
    ${PROJECT_SOURCE_DIR}/runtime/platform)
target_compile_options(test_bounded_runtime PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_bounded_runtime PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(test_bounded_runtime PRIVATE
        -fsanitize=address,undefined)
endif()
add_test(NAME bounded_runtime COMMAND test_bounded_runtime)
set_tests_properties(bounded_runtime PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1")

add_test(NAME bounded_programs
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-bounded-memory.sh)
set_tests_properties(bounded_programs PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru"
    TIMEOUT 1200)

# ---- 0.12 runtime values (migrated bridge/SURU semantics, sanitized) --
add_executable(test_runtime_values
    runtime/test_runtime_values.c
    ${PROJECT_SOURCE_DIR}/runtime/suru_runtime.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_platform.c
    ${PROJECT_SOURCE_DIR}/runtime/runtime_bridge.c
)
target_include_directories(test_runtime_values PRIVATE
    ${PROJECT_SOURCE_DIR}/runtime)
target_compile_options(test_runtime_values PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_runtime_values PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(test_runtime_values PRIVATE
        -fsanitize=address,undefined)
endif()
add_test(NAME runtime_values COMMAND test_runtime_values)
set_tests_properties(runtime_values PROPERTIES
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1:abort_on_error=1")

# ---- 0.12 runtime inventory + differential harnesses ------------------
add_test(NAME runtime_inventory
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-runtime-inventory.sh)
set_tests_properties(runtime_inventory PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;SURU_RUNTIME_ARCHIVE=${CMAKE_BINARY_DIR}/runtime/libsuru-runtime.a")

add_test(NAME runtime_differential
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-runtime-differential.sh)
set_tests_properties(runtime_differential PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru;SURU_RUNTIME_ARCHIVE=${CMAKE_BINARY_DIR}/runtime/libsuru-runtime.a"
    TIMEOUT 1800)




# ---- -O0/-O1 equivalence over all valid fixtures ---------------------
add_test(NAME opt_equivalence
         COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-opt-equivalence.sh)
set_tests_properties(opt_equivalence PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- CLI behavior tests ----------------------------------------------
add_test(NAME cli_cases COMMAND ${PROJECT_SOURCE_DIR}/scripts/check-cli.sh)
set_tests_properties(cli_cases PROPERTIES
    ENVIRONMENT "SURU_BIN=${CMAKE_BINARY_DIR}/compiler/suru")

# ---- End-to-end native compilation tests ----------------------------
add_executable(test_e2e compiler/test_e2e.c)
target_compile_options(test_e2e PRIVATE -Wall -Wextra)
target_compile_definitions(test_e2e PRIVATE
    SURU_COMPILER_BIN="${CMAKE_BINARY_DIR}/compiler/suru")
add_dependencies(test_e2e suru)
add_test(NAME e2e_cases COMMAND test_e2e)

# ---- Global storage regressions (0.7) --------------------------------
add_executable(test_globals compiler/test_globals.c)
target_compile_options(test_globals PRIVATE -Wall -Wextra)
target_compile_definitions(test_globals PRIVATE
    SURU_COMPILER_BIN="${CMAKE_BINARY_DIR}/compiler/suru")
add_dependencies(test_globals suru)
add_test(NAME globals_cases COMMAND test_globals)

# ---- Text traversal / length regressions (0.7) -----------------------
add_executable(test_text07 text/test_text07.c)
target_compile_options(test_text07 PRIVATE -Wall -Wextra)
target_compile_definitions(test_text07 PRIVATE
    SURU_COMPILER_BIN="${CMAKE_BINARY_DIR}/compiler/suru")
add_dependencies(test_text07 suru)
add_test(NAME text07_cases COMMAND test_text07)

# ---- Module/import regressions (0.8) ---------------------------------
add_executable(test_modules modules/test_modules.c)
target_compile_options(test_modules PRIVATE -Wall -Wextra)
target_compile_definitions(test_modules PRIVATE
    SURU_COMPILER_BIN="${CMAKE_BINARY_DIR}/compiler/suru")
add_dependencies(test_modules suru)
add_test(NAME modules_cases COMMAND test_modules)

# ---- Token-dump smoke tests over valid program fixtures --------------
add_executable(test_lexer lexer/test_lexer.c ${LEXER_SRC})
target_compile_options(test_lexer PRIVATE -Wall -Wextra)

foreach(prog hello arithmetic conditional function expression)
    add_test(NAME lexer_${prog}
             COMMAND test_lexer ${CMAKE_CURRENT_SOURCE_DIR}/programs/valid/${prog}.suru)
endforeach()

# ---- Invalid program fixtures must be rejected ----------------------
# `suru check` exits non-zero for invalid programs; WILL_FAIL inverts.
add_test(NAME invalid_unterminated_text
         COMMAND ${CMAKE_BINARY_DIR}/compiler/suru check
                 ${CMAKE_CURRENT_SOURCE_DIR}/programs/invalid/unterminated_text.suru)
set_tests_properties(invalid_unterminated_text PROPERTIES WILL_FAIL TRUE)

add_test(NAME invalid_unexpected_char
         COMMAND ${CMAKE_BINARY_DIR}/compiler/suru check
                 ${CMAKE_CURRENT_SOURCE_DIR}/programs/invalid/unexpected_char.suru)
set_tests_properties(invalid_unexpected_char PROPERTIES WILL_FAIL TRUE)
