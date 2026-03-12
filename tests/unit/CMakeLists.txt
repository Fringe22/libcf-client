message(STATUS "  Building libcf-client unit tests")

include(${CMAKE_SOURCE_DIR}/lib/dap-sdk/test-framework/mocks/DAPMockAutoWrap.cmake)

# Helper: create a test executable linked to libcf-client + dap_test
# All include paths come via target propagation from libcf-client and cellframe-sdk
function(cf_client_add_test TEST_NAME TEST_SRC)
    add_executable(${TEST_NAME} ${TEST_SRC} ${ARGN})
    target_link_libraries(${TEST_NAME}
        libcf-client
        dap_test
    )
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
    set_tests_properties(${TEST_NAME} PROPERTIES LABELS "unit;libcf-client" TIMEOUT 10)
endfunction()

cf_client_add_test(test_cf_client_rpc    test_cf_client_rpc.c)
cf_client_add_test(test_cf_client_signer test_cf_client_signer.c)
cf_client_add_test(test_cf_client        test_cf_client.c)

# Builtin signer test with --wrap mocked SDK functions
cf_client_add_test(test_cf_client_signer_builtin
    test_cf_client_signer_builtin.c
    test_cf_client_signer_builtin_mocks.c
)
target_link_libraries(test_cf_client_signer_builtin PRIVATE
    cellframe-sdk
    pthread
)
dap_mock_autowrap(test_cf_client_signer_builtin)
