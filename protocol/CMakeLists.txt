cmake_minimum_required(VERSION 3.20)
project(aether_wire VERSION 2.0.0 LANGUAGES C)

add_library(aether_wire STATIC src/wire.c src/stream.c src/negotiation.c)
add_library(aether::wire ALIAS aether_wire)
set_target_properties(aether_wire PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF EXPORT_NAME wire)
target_include_directories(aether_wire PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
if(MSVC)
    target_compile_options(aether_wire PRIVATE /W4 /WX)
else()
    target_compile_options(aether_wire PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
endif()

option(AETHER_WIRE_BUILD_TESTS "Build pure-C protocol tests" ON)
if(AETHER_WIRE_BUILD_TESTS)
    enable_testing()
    add_executable(aether_wire_c_tests tests/protocol_test.c)
    set_target_properties(aether_wire_c_tests PROPERTIES
        C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(aether_wire_c_tests PRIVATE aether::wire)
    if(NOT MSVC)
        target_compile_options(aether_wire_c_tests PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
    endif()
    add_test(NAME aether_wire_c_tests COMMAND aether_wire_c_tests)
    add_executable(aether_negotiation_c_tests tests/negotiation_test.c)
    set_target_properties(aether_negotiation_c_tests PROPERTIES
        C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(aether_negotiation_c_tests PRIVATE aether::wire)
    if(NOT MSVC)
        target_compile_options(aether_negotiation_c_tests PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
    endif()
    add_test(NAME aether_negotiation_c_tests COMMAND aether_negotiation_c_tests)

endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS aether_wire EXPORT aetherWireTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT aetherWireTargets NAMESPACE aether::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_wire)
configure_package_config_file(cmake/aether_wireConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/aether_wireConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_wire)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/aether_wireConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aether_wireConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/aether_wireConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_wire)

install(FILES README.md LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/aether_wire)
