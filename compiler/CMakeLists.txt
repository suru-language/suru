add_library(
    suru_backend_llvm
    STATIC
    src/backend/llvm/backend_llvm.c
)
suru_configure_c_target(suru_backend_llvm)

target_include_directories(
    suru_backend_llvm
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${LLVM_INCLUDE_DIRS}
)
target_link_libraries(suru_backend_llvm PRIVATE LLVM)

add_executable(suru src/main.c)
suru_configure_c_target(suru)
target_link_libraries(suru PRIVATE suru_backend_llvm)
