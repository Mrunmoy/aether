# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(aether_ipcgen VERSION 2.0.0 LANGUAGES NONE)
include(CMakePackageConfigHelpers)
find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/" DESTINATION share/aether_ipcgen/ipcgen
    FILES_MATCHING PATTERN "*.py" PATTERN test EXCLUDE PATTERN __pycache__ EXCLUDE
    PATTERN cmake EXCLUDE PATTERN aether-ipcgen.py EXCLUDE)
install(FILES aether-ipcgen.py DESTINATION bin)
install(FILES ../../LICENSE DESTINATION share/aether_ipcgen)
install(FILES ../../doc/core-idl.md ../../doc/MIGRATION_IDL_2.md DESTINATION share/doc/aether_ipcgen)
configure_package_config_file(cmake/aether_ipcgenConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/aether_ipcgenConfig.cmake"
    INSTALL_DESTINATION lib/cmake/aether_ipcgen)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/aether_ipcgenConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/aether_ipcgenConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/aether_ipcgenConfigVersion.cmake"
    DESTINATION lib/cmake/aether_ipcgen)
