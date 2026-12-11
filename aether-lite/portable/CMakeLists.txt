cmake_minimum_required(VERSION 3.20)
project(aether_lite_core VERSION 0.1.0 LANGUAGES C)
if(NOT TARGET aether_wire)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../protocol ${CMAKE_CURRENT_BINARY_DIR}/protocol)
endif()
add_library(aether_lite_core STATIC src/lite.c)
add_library(aether::lite_core ALIAS aether_lite_core)
set_target_properties(aether_lite_core PROPERTIES
    C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF EXPORT_NAME lite_core)
target_include_directories(aether_lite_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_link_libraries(aether_lite_core PUBLIC aether::wire)
if(MSVC)
    target_compile_options(aether_lite_core PRIVATE /W4 /WX)
else()
    target_compile_options(aether_lite_core PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
endif()
option(AETHER_LITE_CORE_BUILD_TESTS "Build pure-C service runtime tests" ON)
if(AETHER_LITE_CORE_BUILD_TESTS)
    enable_testing()
    add_executable(aether_lite_core_tests tests/lite_test.c)
    set_target_properties(aether_lite_core_tests PROPERTIES
        C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(aether_lite_core_tests PRIVATE aether::lite_core)
    if(NOT MSVC)
        target_compile_options(aether_lite_core_tests PRIVATE
            -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
    endif()
    add_test(NAME aether_lite_core_tests COMMAND aether_lite_core_tests)
endif()
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
install(TARGETS aether_lite_core EXPORT aetherLiteCoreTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT aetherLiteCoreTargets NAMESPACE aether::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_lite_core)
configure_package_config_file(cmake/aether_lite_coreConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/aether_lite_coreConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_lite_core)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/aether_lite_coreConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aether_lite_coreConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/aether_lite_coreConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether_lite_core)
install(FILES README.md LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/aether_lite_core)

if(AETHER_LITE_CORE_BUILD_TESTS AND TARGET aether_core)
    add_executable(aether_lite_cpp_interop_tests tests/cpp_interop_test.cpp)
    target_link_libraries(aether_lite_cpp_interop_tests PRIVATE aether::lite_core aether::core)
    add_test(NAME aether_lite_cpp_interop_tests COMMAND aether_lite_cpp_interop_tests)
endif()
