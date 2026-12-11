# SURU runtime library (Milestone 7).
# Linked into every compiled SURU program.
add_library(suru-runtime STATIC suru_runtime.c)
target_include_directories(suru-runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(suru-runtime PRIVATE -Wall -Wextra -Wpedantic)
