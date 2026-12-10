cmake_minimum_required(VERSION 3.20)
project(aether_core VERSION 2.0.0 LANGUAGES CXX)

add_library(aether_core STATIC src/channel.cpp src/wire.cpp src/endpoints.cpp src/rpc.cpp src/ownership.cpp src/stream.cpp src/pubsub.cpp)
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
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
set_target_properties(aether_core PROPERTIES EXPORT_NAME core)
install(TARGETS aether_core EXPORT aetherCoreTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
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
