cmake_minimum_required(VERSION 3.10)
project(libcf-client C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Detect standalone build (not included via add_subdirectory from parent project)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(LIBCF_CLIENT_STANDALONE TRUE)
    message(STATUS "libcf-client: standalone build detected")
else()
    set(LIBCF_CLIENT_STANDALONE FALSE)
endif()

# In standalone mode SDK targets are not available from parent — find system packages
if(LIBCF_CLIENT_STANDALONE)
    find_package(PkgConfig REQUIRED)

    pkg_check_modules(DAP_SDK REQUIRED dap-sdk)
    if(NOT DAP_SDK_FOUND)
        message(FATAL_ERROR
            "dap-sdk-dev not found. Install it:\n"
            "  apt install dap-sdk-dev   (Debian/Ubuntu)\n"
            "  or build from source: https://gitlab.demlabs.net/cellframe/dap-sdk")
    endif()

    pkg_check_modules(CELLFRAME_SDK REQUIRED cellframe-sdk)
    if(NOT CELLFRAME_SDK_FOUND)
        message(FATAL_ERROR
            "cellframe-sdk-dev not found. Install it:\n"
            "  apt install cellframe-sdk-dev   (Debian/Ubuntu)\n"
            "  or build from source: https://gitlab.demlabs.net/cellframe/cellframe-sdk")
    endif()

    find_package(PkgConfig QUIET)
    pkg_check_modules(JSON_C json-c)
    if(NOT JSON_C_FOUND)
        find_path(JSON_C_INCLUDE_DIR json.h PATHS /usr/include/json-c /usr/local/include/json-c)
        find_library(JSON_C_LIBRARY NAMES json-c libjson-c)
        if(NOT JSON_C_INCLUDE_DIR OR NOT JSON_C_LIBRARY)
            message(FATAL_ERROR "json-c not found. Install libjson-c-dev")
        endif()
        set(JSON_C_INCLUDE_DIRS ${JSON_C_INCLUDE_DIR})
        set(JSON_C_LIBRARIES ${JSON_C_LIBRARY})
    endif()
endif()

# Sources
set(LIBCF_CLIENT_SRCS
    src/cf_client.c
    src/cf_client_rpc.c
    src/cf_client_signer.c
)

add_library(${PROJECT_NAME} OBJECT ${LIBCF_CLIENT_SRCS})

target_include_directories(${PROJECT_NAME}
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(LIBCF_CLIENT_STANDALONE)
    # Link against system-installed SDK packages
    target_include_directories(${PROJECT_NAME}
        PUBLIC
            ${DAP_SDK_INCLUDE_DIRS}
            ${CELLFRAME_SDK_INCLUDE_DIRS}
            ${JSON_C_INCLUDE_DIRS}
    )
    target_link_libraries(${PROJECT_NAME}
        PUBLIC
            ${DAP_SDK_LIBRARIES}
            ${CELLFRAME_SDK_LIBRARIES}
            ${JSON_C_LIBRARIES}
    )
    target_compile_options(${PROJECT_NAME}
        PUBLIC
            ${DAP_SDK_CFLAGS_OTHER}
            ${CELLFRAME_SDK_CFLAGS_OTHER}
    )
else()
    # Embedded build — SDK targets provided by parent project
    target_link_libraries(${PROJECT_NAME}
        PUBLIC
            cellframe-sdk
    )
endif()

# Tests (available when dap_test target exists from parent project)
if(NOT LIBCF_CLIENT_STANDALONE AND TARGET dap_test)
    add_subdirectory(tests)
endif()
