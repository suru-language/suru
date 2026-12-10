if(NOT DEFINED SURU_EXECUTABLE)
    message(FATAL_ERROR "SURU_EXECUTABLE was not provided")
endif()

execute_process(
    COMMAND "${SURU_EXECUTABLE}" version
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_STRIP_TRAILING_WHITESPACE
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "suru version exited with ${result}: ${error}")
endif()

set(expected_output "SURU 0.1.0\nLLVM backend 21.1.8")
if(NOT output STREQUAL expected_output)
    message(FATAL_ERROR "Unexpected stdout: [${output}]")
endif()

if(NOT error STREQUAL "")
    message(FATAL_ERROR "Unexpected stderr: [${error}]")
endif()
