cmake_minimum_required(VERSION 3.10)
project(suru-compiler LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# LLVM backend (isolated; LLVM 21 is the pinned development version)
find_package(LLVM REQUIRED CONFIG)

message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION} (config: ${LLVM_DIR})")
if(NOT LLVM_PACKAGE_VERSION VERSION_EQUAL 21)
    message(WARNING "SURU 0.1 targets LLVM 21; found ${LLVM_PACKAGE_VERSION}")
endif()

# The LLVM backend is only wired into codegen in Milestone 6. For now we only
# consume the include paths/definitions so the dependency is validated at
# configure time without linking LLVM into the front end yet.
include_directories(${LLVM_INCLUDE_DIRS})
add_definitions(${LLVM_DEFINITIONS})

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

set(SURU_SOURCES
    src/main.c
    src/lexer/lexer.c
    src/ast/ast.c
    src/parser/parser.c
    src/semantic/semantic.c
    src/ir/ir.c
)

add_executable(suru ${SURU_SOURCES})
target_compile_options(suru PRIVATE -Wall -Wextra -Wpedantic)
