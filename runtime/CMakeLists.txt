# SURU runtime library (Milestone 7; layered in 0.12).
# Linked into every compiled SURU program.
#
# C-only reference archive: compiled without SURU_RUNTIME_USE_SURU, so the
# bridge (runtime_bridge.c) dispatches every public suru_* symbol to the C
# reference implementations in suru_runtime.c.
add_library(suru-runtime STATIC
    suru_runtime.c
    runtime_platform.c
    runtime_bridge.c
)
# Mixed archive output location (scripts/build-suru-runtime.sh):
#   build/runtime/libsuru-runtime-mixed.a
target_include_directories(suru-runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(suru-runtime PRIVATE -Wall -Wextra -Wpedantic)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # C11 portability: checked_alloc's overflow guard uses SIZE_MAX.
    target_compile_definitions(suru-runtime PRIVATE _POSIX_C_SOURCE=200809L)
endif()
