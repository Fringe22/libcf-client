message(STATUS "  Building libcf-client integration tests")

function(cf_client_add_integration_test TEST_NAME TEST_SRC)
    add_executable(${TEST_NAME} ${TEST_SRC} ${ARGN})
    target_link_libraries(${TEST_NAME}
        libcf-client
        dap_test
    )
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
    set_tests_properties(${TEST_NAME} PROPERTIES LABELS "integration;libcf-client" TIMEOUT 30)
endfunction()

# External signer lifecycle (no network needed)
cf_client_add_integration_test(test_cf_client_external_signer test_cf_client_external_signer.c)

# Live RPC tests against rpc.cellframe.net (need DAP event loop + network)
cf_client_add_integration_test(test_cf_client_rpc_live test_cf_client_rpc_live.c)
target_link_libraries(test_cf_client_rpc_live PRIVATE
    cellframe-sdk
    pthread
)
set_tests_properties(test_cf_client_rpc_live PROPERTIES
    LABELS "integration;libcf-client;network"
    TIMEOUT 60
)

# Mode switching with live RPC
cf_client_add_integration_test(test_cf_client_mode_switch test_cf_client_mode_switch.c)
target_link_libraries(test_cf_client_mode_switch PRIVATE
    cellframe-sdk
    pthread
)
set_tests_properties(test_cf_client_mode_switch PROPERTIES
    LABELS "integration;libcf-client;network"
    TIMEOUT 60
)
