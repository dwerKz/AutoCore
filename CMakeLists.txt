cmake_minimum_required(VERSION 3.16)
project(autocore C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(AUTOCORE_BUILD_TESTS "Build unit, integration, security, and benchmark tests" ON)
option(AUTOCORE_ENABLE_SANITIZERS "Enable ASan + UBSan" ON)
option(AUTOCORE_ENABLE_SOCKETCAN "Build Linux SocketCAN backend" OFF)
set(AUTOCORE_UNITY_TAG "v2.6.0" CACHE STRING "Unity git tag for FetchContent fallback")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(AUTOCORE_ENABLE_SOCKETCAN ON CACHE BOOL "Build Linux SocketCAN backend" FORCE)
endif()

set(AUTOCORE_WARN_FLAGS
    -Wall -Wextra -Wpedantic -Werror
    -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes
)

# Portable common library
add_library(autocore_common STATIC
    firmware/common/src/autocore_e2e.c
    firmware/common/src/autocore_can_inmem.c
    firmware/common/src/autocore_can_codec.c
)
target_include_directories(autocore_common
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/common/include
)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(autocore_common PRIVATE ${AUTOCORE_WARN_FLAGS})
    if(AUTOCORE_ENABLE_SANITIZERS)
        target_compile_options(autocore_common PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(autocore_common PUBLIC -fsanitize=address,undefined)
    endif()
endif()

# Optional Linux SocketCAN backend
if(AUTOCORE_ENABLE_SOCKETCAN)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "AUTOCORE_ENABLE_SOCKETCAN requires Linux")
    endif()
    add_library(autocore_socketcan STATIC
        platform/linux/autocore_can_socketcan.c
    )
    target_include_directories(autocore_socketcan
        PUBLIC
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/linux
    )
    target_link_libraries(autocore_socketcan PUBLIC autocore_common)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(autocore_socketcan PRIVATE ${AUTOCORE_WARN_FLAGS})
    endif()
endif()

# ECU firmware and simulation library
add_library(autocore_sim STATIC
    firmware/common/src/autocore_ecu_common.c
    firmware/ecu_engine/ecu_engine.c
    firmware/ecu_transmission/ecu_tcu.c
    firmware/ecu_abs/ecu_abs.c
    firmware/ecu_dashboard/ecu_dashboard.c
    firmware/ecu_gateway/ecu_gateway.c
    firmware/ecu_security/ecu_security.c
    simulation/src/autocore_control_plane.c
    simulation/src/autocore_plant.c
    simulation/src/autocore_fault_injector.c
    simulation/src/autocore_sim_engine.c
)
target_include_directories(autocore_sim
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/ecu_engine
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/ecu_transmission
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/ecu_abs
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/ecu_dashboard
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/ecu_gateway
        ${CMAKE_CURRENT_SOURCE_DIR}/firmware/ecu_security
        ${CMAKE_CURRENT_SOURCE_DIR}/simulation/include
)
target_link_libraries(autocore_sim PUBLIC autocore_common)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(autocore_sim PRIVATE ${AUTOCORE_WARN_FLAGS})
endif()

# CLI / IPC / SocketCAN runner
add_executable(autocore_runner
    simulation/autocore_runner.c
)
target_link_libraries(autocore_runner PRIVATE autocore_sim)
if(AUTOCORE_ENABLE_SOCKETCAN)
    target_compile_definitions(autocore_runner PRIVATE AUTOCORE_WITH_SOCKETCAN)
    target_link_libraries(autocore_runner PRIVATE autocore_socketcan)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(autocore_runner PRIVATE ${AUTOCORE_WARN_FLAGS})
endif()

# Test suites
if(AUTOCORE_BUILD_TESTS)
    enable_testing()

    set(LOCAL_UNITY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/unity")
    if(EXISTS "${LOCAL_UNITY_DIR}/unity.c")
        add_library(unity STATIC "${LOCAL_UNITY_DIR}/unity.c")
        target_include_directories(unity PUBLIC "${LOCAL_UNITY_DIR}")
    else()
        include(FetchContent)
        FetchContent_Declare(
            unity
            GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
            GIT_TAG ${AUTOCORE_UNITY_TAG}
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(unity)
    endif()

    add_executable(test_can_protocol
        testing/unit/test_can_protocol.c
    )
    target_link_libraries(test_can_protocol PRIVATE autocore_common unity)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(test_can_protocol PRIVATE ${AUTOCORE_WARN_FLAGS})
    endif()
    add_test(NAME can_protocol COMMAND test_can_protocol)

    add_executable(test_system_integration
        testing/unit/test_system_integration.c
    )
    target_link_libraries(test_system_integration PRIVATE autocore_sim)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(test_system_integration PRIVATE ${AUTOCORE_WARN_FLAGS})
    endif()
    add_test(NAME system_integration COMMAND test_system_integration)
endif()
