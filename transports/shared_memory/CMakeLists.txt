cmake_minimum_required(VERSION 3.20)
project(aether_shared_memory VERSION 0.1.0 LANGUAGES CXX)
option(AETHER_SHARED_MEMORY_UNQUALIFIED_PLATFORM "Enable unqualified Darwin/Windows development builds" OFF)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(NOT AETHER_SHARED_MEMORY_UNQUALIFIED_PLATFORM OR
       NOT CMAKE_SYSTEM_NAME MATCHES "^(Darwin|Windows)$")
        message(FATAL_ERROR "This shared-memory ABI is currently qualified only on Linux; Darwin/Windows development requires explicit AETHER_SHARED_MEMORY_UNQUALIFIED_PLATFORM")
    endif()
    message(WARNING "Building an unqualified shared-memory platform ABI; native execution evidence is required before acceptance")
endif()
add_library(aether_shared_memory STATIC src/shared_memory.cpp)
add_library(aether::shared_memory ALIAS aether_shared_memory)
target_include_directories(aether_shared_memory PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(aether_shared_memory PUBLIC cxx_std_20)
if(MSVC)
    # region_header intentionally pads atomics to independent cache lines.
    target_compile_options(aether_shared_memory PRIVATE /W4 /WX /GR- /wd4324)
else()
    target_compile_options(aether_shared_memory PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror
        -fno-exceptions -fno-rtti)
endif()
option(AETHER_SHARED_MEMORY_TESTS "Build Linux independent-process tests" ON)
if(AETHER_SHARED_MEMORY_TESTS)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "These process fixtures require Linux; use platform-native adapter tests for development, not a claimed pass")
    endif()
    enable_testing()
    find_package(Threads REQUIRED)
    add_executable(aether_shared_thread_tests tests/shared_thread_test.cpp)
    target_link_libraries(aether_shared_thread_tests PRIVATE aether::shared_memory Threads::Threads)
    add_test(NAME aether_shared_thread_tests COMMAND aether_shared_thread_tests)
    set_tests_properties(aether_shared_thread_tests PROPERTIES TIMEOUT 60)
    add_executable(aether_shared_memory_tests tests/shared_memory_test.cpp)
    target_link_libraries(aether_shared_memory_tests PRIVATE aether::shared_memory)
    target_compile_options(aether_shared_memory_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME aether_shared_memory_tests COMMAND aether_shared_memory_tests)
    set_tests_properties(aether_shared_memory_tests PROPERTIES TIMEOUT 60)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
set_target_properties(aether_shared_memory PROPERTIES EXPORT_NAME shared_memory)
install(TARGETS aether_shared_memory EXPORT aetherSharedMemoryTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/aether_shared_memory)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../../LICENSE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/aether_shared_memory)
install(EXPORT aetherSharedMemoryTargets NAMESPACE aether::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_shared_memory)
configure_package_config_file(cmake/aether_shared_memoryConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/aether_shared_memoryConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_shared_memory)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/aether_shared_memoryConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aether_shared_memoryConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/aether_shared_memoryConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_shared_memory)

if(TARGET aether_core)
    add_library(aether_shared_sender INTERFACE)
    add_library(aether::shared_sender ALIAS aether_shared_sender)
    target_link_libraries(aether_shared_sender INTERFACE aether::core aether::shared_memory)
    if(AETHER_SHARED_MEMORY_TESTS)
        add_executable(aether_terminated_borrower_tests tests/terminated_borrower_test.cpp)
        target_link_libraries(aether_terminated_borrower_tests PRIVATE aether::shared_sender)
        add_test(NAME aether_terminated_borrower_tests COMMAND aether_terminated_borrower_tests)
        set_tests_properties(aether_terminated_borrower_tests PROPERTIES TIMEOUT 20)
        add_executable(aether_shared_publication_tests tests/shared_publication_test.cpp)
        target_link_libraries(aether_shared_publication_tests PRIVATE aether::shared_sender)
        add_test(NAME aether_shared_publication_tests COMMAND aether_shared_publication_tests)
        set_tests_properties(aether_shared_publication_tests PROPERTIES TIMEOUT 30)
        add_executable(aether_shared_rpc_tests tests/shared_rpc_test.cpp)
        target_link_libraries(aether_shared_rpc_tests PRIVATE aether::shared_sender)
        add_test(NAME aether_shared_rpc_tests COMMAND aether_shared_rpc_tests)
        add_executable(aether_process_rpc_tests tests/process_rpc_test.cpp)
        target_link_libraries(aether_process_rpc_tests PRIVATE aether::shared_sender)
        add_test(NAME aether_process_rpc_tests COMMAND aether_process_rpc_tests)
        set_tests_properties(aether_process_rpc_tests PROPERTIES TIMEOUT 60)
    endif()
endif()
