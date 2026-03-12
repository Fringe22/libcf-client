cmake_minimum_required(VERSION 3.10)
project(libcf-client-tests C)

message(STATUS "Configuring libcf-client tests")

enable_testing()

if(NOT TARGET dap_test)
    message(FATAL_ERROR
        "dap_test target not found. "
        "libcf-client tests must be built as part of the parent project "
        "that provides dap_test (via cellframe-node or dap-sdk).")
endif()

add_subdirectory(unit)
add_subdirectory(integration)
