add_executable(suru_backend_test unit/backend_test.c)
suru_configure_c_target(suru_backend_test)
target_link_libraries(suru_backend_test PRIVATE suru_backend_llvm)

add_test(NAME unit.backend COMMAND suru_backend_test)

add_test(
    NAME cli.version
    COMMAND
        ${CMAKE_COMMAND}
        -DSURU_EXECUTABLE=$<TARGET_FILE:suru>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/version_test.cmake
)

add_test(
    NAME cli.usage
    COMMAND
        ${CMAKE_COMMAND}
        -DSURU_EXECUTABLE=$<TARGET_FILE:suru>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/usage_test.cmake
)
