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
    src/backend/backend.c
)

add_executable(suru ${SURU_SOURCES})
target_compile_options(suru PRIVATE -Wall -Wextra -Wpedantic)

# LLVM C API libraries (isolated to the backend).
llvm_map_components_to_libnames(LLVM_LIBS Core Support Analysis CodeGen
    Target TargetMC X86CodeGen X86Info X86AsmParser X86Desc AsmPrinter MC
    MCParser Object)
target_link_libraries(suru PRIVATE ${LLVM_LIBS})

# Runtime archive location baked into the compiler so `suru build` can link
# compiled programs from any working directory.
target_compile_definitions(suru PRIVATE
    SURU_RUNTIME_ARCHIVE="${CMAKE_BINARY_DIR}/runtime/libsuru-runtime.a")

# The `suru build` driver links the compiled program against the runtime
# using the system C compiler; nothing else is needed at build time.
