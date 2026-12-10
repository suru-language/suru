cmake_minimum_required(VERSION 3.20)

project(
    SURU
    VERSION 0.1.0
    DESCRIPTION "The SURU programming language bootstrap compiler"
    LANGUAGES C
)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SU_SANITIZE "Build with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)

function(suru_configure_c_target target)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        target_compile_options(${target} PRIVATE -fstack-protector-strong -D_FORTIFY_SOURCE=2)
        if(SU_SANITIZE)
            target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -g)
            target_link_options(${target} PRIVATE -fsanitize=address,undefined -no-pie)
        else()
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

find_package(LLVM 21.1.8 EXACT REQUIRED CONFIG)
message(STATUS "Configuring SURU with LLVM ${LLVM_PACKAGE_VERSION}")

add_subdirectory(compiler)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
