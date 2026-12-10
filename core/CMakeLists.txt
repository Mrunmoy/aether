cmake_minimum_required(VERSION 3.20)
project(aether_core VERSION 2.0.0 LANGUAGES CXX)

add_library(aether_core STATIC src/channel.cpp src/sender.cpp src/wire.cpp src/endpoints.cpp src/rpc.cpp src/ownership.cpp src/stream.cpp src/pubsub.cpp)
add_library(aether::core ALIAS aether_core)
target_include_directories(aether_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(aether_core PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(aether_core PRIVATE /W4 /WX /GR-)
else()
    target_compile_options(aether_core PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror
        -fno-exceptions -fno-rtti)
endif()

option(AETHER_CORE_BUILD_FUZZ "Build the bounded wire libFuzzer harness" OFF)
if(AETHER_CORE_BUILD_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "AETHER_CORE_BUILD_FUZZ requires Clang with libFuzzer")
    endif()
    target_compile_options(aether_core PRIVATE -fsanitize=fuzzer-no-link,address,undefined)
    target_link_options(aether_core INTERFACE -fsanitize=address,undefined)
    add_executable(aether_wire_fuzz fuzz/wire_fuzz.cpp)
    target_compile_options(aether_wire_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_options(aether_wire_fuzz PRIVATE -fsanitize=fuzzer,address,undefined)
    target_link_libraries(aether_wire_fuzz PRIVATE aether::core)
endif()

option(AETHER_CORE_BUILD_TESTS "Build standalone core tests" ON)
option(AETHER_CORE_BUILD_EXAMPLES "Build independent hosted core examples" OFF)
option(AETHER_CORE_BUILD_BENCHMARKS "Build hosted inline communication microbenchmark" OFF)
option(AETHER_CORE_DETECT_ALLOCATIONS "Abort core tests on intercepted allocations (Linux)" OFF)
if(AETHER_CORE_BUILD_TESTS)
    enable_testing()
    add_executable(aether_core_tests tests/channel_test.cpp)
    target_link_libraries(aether_core_tests PRIVATE aether::core)
    add_test(NAME aether_core_tests COMMAND aether_core_tests)
    add_executable(aether_wire_tests tests/wire_test.cpp)
    target_link_libraries(aether_wire_tests PRIVATE aether::core)
    add_test(NAME aether_wire_tests COMMAND aether_wire_tests)
    add_executable(aether_endpoint_tests tests/endpoints_test.cpp)
    target_link_libraries(aether_endpoint_tests PRIVATE aether::core)
    add_test(NAME aether_endpoint_tests COMMAND aether_endpoint_tests)
    add_executable(aether_rpc_tests tests/rpc_test.cpp)
    target_link_libraries(aether_rpc_tests PRIVATE aether::core)
    add_test(NAME aether_rpc_tests COMMAND aether_rpc_tests)
    add_executable(aether_ownership_tests tests/ownership_test.cpp)
    target_link_libraries(aether_ownership_tests PRIVATE aether::core)
    add_test(NAME aether_ownership_tests COMMAND aether_ownership_tests)
    add_executable(aether_stream_tests tests/stream_test.cpp)
    target_link_libraries(aether_stream_tests PRIVATE aether::core)
    add_test(NAME aether_stream_tests COMMAND aether_stream_tests)
    add_executable(aether_pubsub_tests tests/pubsub_test.cpp)
    target_link_libraries(aether_pubsub_tests PRIVATE aether::core)
    add_test(NAME aether_pubsub_tests COMMAND aether_pubsub_tests)
    if(AETHER_CORE_DETECT_ALLOCATIONS)
        if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
            message(FATAL_ERROR "Core allocation interception currently requires Linux")
        endif()
        foreach(module core wire endpoint rpc ownership stream pubsub)
            target_sources(aether_${module}_tests PRIVATE tests/allocation_guard.cpp)
            target_link_options(aether_${module}_tests PRIVATE
                -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free
                -Wl,--wrap=aligned_alloc -Wl,--wrap=posix_memalign)
        endforeach()
    endif()
endif()

if(AETHER_CORE_BUILD_EXAMPLES)
    add_executable(aether_daq_model examples/daq/main.cpp)
    target_link_libraries(aether_daq_model PRIVATE aether::core)
    if(AETHER_CORE_BUILD_TESTS)
        add_test(NAME aether_daq_model COMMAND aether_daq_model)
    endif()
endif()

include(GNUInstallDirs)
if(AETHER_CORE_BUILD_BENCHMARKS)
    add_executable(aether_core_benchmark examples/benchmark/main.cpp)
    target_link_libraries(aether_core_benchmark PRIVATE aether::core)
endif()
include(CMakePackageConfigHelpers)
set_target_properties(aether_core PROPERTIES EXPORT_NAME core)
install(TARGETS aether_core EXPORT aetherCoreTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/aether_core)
install(FILES README.md ENDPOINTS.md WIRE.md RPC.md OWNERSHIP.md PUBSUB.md STREAM.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/aether_core)
install(EXPORT aetherCoreTargets NAMESPACE aether::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_core)
configure_package_config_file(cmake/aether_coreConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/aether_coreConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_core)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/aether_coreConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aether_coreConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/aether_coreConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_core)
