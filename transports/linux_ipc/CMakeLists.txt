cmake_minimum_required(VERSION 3.20)
project(aether_linux_ipc VERSION 0.1.0 LANGUAGES CXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "aether_linux_ipc requires Linux")
endif()
if(NOT TARGET aether::core)
    find_package(aether_core 0.1 CONFIG REQUIRED)
endif()
if(NOT TARGET aether::shared_memory)
    find_package(aether_shared_memory 0.1 CONFIG REQUIRED)
endif()
add_library(aether_linux_ipc STATIC src/linux_ipc.cpp)
add_library(aether::linux_ipc ALIAS aether_linux_ipc)
target_compile_features(aether_linux_ipc PUBLIC cxx_std_20)
target_include_directories(aether_linux_ipc PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_link_libraries(aether_linux_ipc PUBLIC aether::core aether::shared_memory)
target_compile_options(aether_linux_ipc PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror
    -fno-exceptions -fno-rtti)
option(AETHER_LINUX_IPC_TESTS "Build independent process Linux IPC tests" ON)
if(AETHER_LINUX_IPC_TESTS)
    enable_testing()
    add_executable(aether_linux_ipc_tests tests/linux_ipc_test.cpp)
    target_link_libraries(aether_linux_ipc_tests PRIVATE aether::linux_ipc)
    target_compile_options(aether_linux_ipc_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
    add_test(NAME aether_linux_ipc_tests COMMAND aether_linux_ipc_tests)
    set_tests_properties(aether_linux_ipc_tests PROPERTIES TIMEOUT 30)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
set_target_properties(aether_linux_ipc PROPERTIES EXPORT_NAME linux_ipc)
install(TARGETS aether_linux_ipc EXPORT aetherLinuxIpcTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/aether_linux_ipc)
install(FILES ../../LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/aether_linux_ipc)
install(EXPORT aetherLinuxIpcTargets NAMESPACE aether:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_linux_ipc)
configure_package_config_file(cmake/aether_linux_ipcConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/aether_linux_ipcConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_linux_ipc)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/aether_linux_ipcConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aether_linux_ipcConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/aether_linux_ipcConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_linux_ipc)
