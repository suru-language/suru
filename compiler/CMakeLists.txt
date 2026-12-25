cmake_minimum_required(VERSION 3.10)
project(suru-compiler LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------
# LLVM dependency (version 21 pinned for development).
#
# We use `llvm-config` directly instead of find_package(LLVM CONFIG):
# on systems without the zstd development headers, LLVM 21's exported
# CMake targets reference zstd::libzstd_shared and fail to resolve.
# llvm-config + the monolithic shared library (libLLVM-21) carries that
# dependency already. See docs/decisions/.
# ---------------------------------------------------------------------
find_program(LLVM_CONFIG_EXE
    NAMES llvm-config-21 llvm-config
    DOC "Path to llvm-config for the pinned LLVM version")

if(NOT LLVM_CONFIG_EXE)
    message(FATAL_ERROR "llvm-config-21 not found; install LLVM 21 dev tools")
endif()

execute_process(COMMAND ${LLVM_CONFIG_EXE} --version
    OUTPUT_VARIABLE LLVM_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
message(STATUS "LLVM version: ${LLVM_VERSION} (via ${LLVM_CONFIG_EXE})")
if(NOT LLVM_VERSION MATCHES "^21")
    message(WARNING "SURU 0.1 targets LLVM 21; found ${LLVM_VERSION}")
endif()

execute_process(COMMAND ${LLVM_CONFIG_EXE} --includedir
    OUTPUT_VARIABLE LLVM_INCLUDE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND ${LLVM_CONFIG_EXE} --libdir
    OUTPUT_VARIABLE LLVM_LIB_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND ${LLVM_CONFIG_EXE} --libs
    OUTPUT_VARIABLE LLVM_LIBS_FLAGS OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND ${LLVM_CONFIG_EXE} --system-libs
    OUTPUT_VARIABLE LLVM_SYS_LIBS OUTPUT_STRIP_TRAILING_WHITESPACE)

include_directories(${LLVM_INCLUDE_DIR})
link_directories(${LLVM_LIB_DIR})

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

set(SURU_SOURCES
    src/main.c
    src/lexer/lexer.c
    src/ast/ast.c
    src/ast/types.c
    src/parser/parser.c
    src/semantic/semantic.c
    src/semantic/modules.c
    src/ir/ir.c
    src/ir/ownership.c
    src/ir/bounded.c
    src/sir/sir.c
    src/optimizer/optimizer.c
    src/backend/backend.c
)

add_executable(suru ${SURU_SOURCES})
target_compile_options(suru PRIVATE -Wall -Wextra -Wpedantic)

# Link the monolithic LLVM shared library; also allow component flags
# from llvm-config as a fallback (space separated).
separate_arguments(LLVM_LIBS_FLAGS)
target_link_libraries(suru PRIVATE LLVM ${LLVM_LIBS_FLAGS} ${LLVM_SYS_LIBS})

# Runtime archive location baked into the compiler so `suru build` can link
# compiled programs from any working directory.
target_compile_definitions(suru PRIVATE
    SURU_RUNTIME_ARCHIVE="${CMAKE_BINARY_DIR}/runtime/libsuru-runtime.a"
    SURU_RUNTIME_MIXED_ARCHIVE="${CMAKE_BINARY_DIR}/runtime/libsuru-runtime-mixed.a"
    SURU_BOUNDED_RUNTIME_ARCHIVE="${CMAKE_BINARY_DIR}/runtime/libsuru-bounded-runtime.a")
