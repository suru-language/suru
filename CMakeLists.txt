cmake_minimum_required(VERSION 3.10)
project(suru VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

option(SURU_BUILD_TESTS "Build tests" ON)

add_subdirectory(compiler)
add_subdirectory(tests)
