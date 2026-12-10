if(NOT DEFINED SURU_EXECUTABLE)
    message(FATAL_ERROR "SURU_EXECUTABLE was not provided")
endif()

function(check_usage_case case_name expected_error)
    execute_process(
        COMMAND "${SURU_EXECUTABLE}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE
    )

    if(NOT result EQUAL 2)
        message(FATAL_ERROR "${case_name}: expected exit 2, received ${result}")
    endif()

    if(NOT output STREQUAL "")
        message(FATAL_ERROR "${case_name}: unexpected stdout: [${output}]")
    endif()

    set(expected_stderr "${expected_error}\nUsage: suru version")
    if(NOT error STREQUAL expected_stderr)
        message(FATAL_ERROR "${case_name}: unexpected stderr: [${error}]")
    endif()
endfunction()

check_usage_case("missing command" "suru: missing command")
check_usage_case(
    "unimplemented check command"
    "suru: unsupported command 'check'"
    check
)
check_usage_case(
    "unknown command"
    "suru: unsupported command 'unknown'"
    unknown
)
check_usage_case(
    "extra version argument"
    "suru: command 'version' accepts no arguments"
    version extra
)
