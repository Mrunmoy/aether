cmake_minimum_required(VERSION 3.20)

project(aether
    VERSION 2.0.0
    LANGUAGES CXX
    DESCRIPTION "Portable communication infrastructure"
)

option(AETHER_CORE_ONLY "Build the independent portable runtime (OFF selects migration baseline)" ON)
option(AETHER_BUILD_SHARED_MEMORY "Build the independent Linux shared-memory transport" OFF)
option(AETHER_BUILD_LITE_CORE "Build the portable C99 service runtime" OFF)
option(AETHER_BUILD_LINUX_IPC "Build caller-driven native Linux IPC" OFF)
option(AETHER_BUILD_LINUX_SERVICE "Build bounded multi-client Linux services" OFF)
option(AETHER_BUILD_HOSTED_C "Build the caller-owned Linux hosted C interface" OFF)
option(AETHER_BUILD_BYTE_STREAM "Build injected byte-stream progress" OFF)
option(AETHER_BUILD_HOSTED_IPC "Build native hosted IPC development adapter" OFF)
if(AETHER_CORE_ONLY)
    enable_testing()
    add_subdirectory(core)
    option(AETHER_BYTE_STREAM_TESTS "Build byte-stream progress and applicable PTY fixtures" ${AETHER_CORE_BUILD_TESTS})
    if(AETHER_BUILD_LITE_CORE OR (AETHER_BUILD_BYTE_STREAM AND AETHER_BYTE_STREAM_TESTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux"))
        add_subdirectory(aether-lite/portable)
    endif()
    if(AETHER_BUILD_SHARED_MEMORY OR AETHER_BUILD_LINUX_IPC OR AETHER_BUILD_HOSTED_IPC OR AETHER_BUILD_LINUX_SERVICE OR AETHER_BUILD_HOSTED_C)
        add_subdirectory(transports/shared_memory)
    endif()
    if(AETHER_BUILD_LINUX_IPC OR AETHER_BUILD_LINUX_SERVICE OR AETHER_BUILD_HOSTED_C)
        add_subdirectory(transports/linux_ipc)
    endif()
    if(AETHER_BUILD_HOSTED_C)
        add_subdirectory(transports/hosted_c)
    endif()
    if(AETHER_BUILD_LINUX_SERVICE)
        add_subdirectory(transports/linux_service)
    endif()
    if(AETHER_BUILD_BYTE_STREAM)
        add_subdirectory(transports/byte_stream)
    endif()
    if(AETHER_BUILD_HOSTED_IPC)
        add_subdirectory(transports/hosted_ipc)
    endif()
    return()
endif()

set(AETHER_SANITIZERS "" CACHE STRING
    "Comma-separated sanitizers for GCC/Clang builds (e.g. address,undefined or thread)")

# ── Compiler warnings ────────────────────────────────────────────────
if(MSVC)
    add_compile_options(/W4 /WX)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

if(AETHER_SANITIZERS)
    if(MSVC)
        message(FATAL_ERROR "AETHER_SANITIZERS is not supported with MSVC")
    endif()

    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        message(FATAL_ERROR
            "AETHER_SANITIZERS requires GCC or Clang-family compilers, got ${CMAKE_CXX_COMPILER_ID}")
    endif()

    string(REPLACE "," ";" AETHER_SANITIZER_LIST "${AETHER_SANITIZERS}")
    set(_valid_sanitizers address undefined thread)
    foreach(_sanitizer IN LISTS AETHER_SANITIZER_LIST)
        if(NOT _sanitizer IN_LIST _valid_sanitizers)
            message(FATAL_ERROR
                "Unsupported sanitizer '${_sanitizer}'. Valid values: ${_valid_sanitizers}")
        endif()
    endforeach()

    list(FIND AETHER_SANITIZER_LIST thread _thread_index)
    list(LENGTH AETHER_SANITIZER_LIST _sanitizer_count)
    if(NOT _thread_index EQUAL -1 AND NOT _sanitizer_count EQUAL 1)
        message(FATAL_ERROR "ThreadSanitizer cannot be combined with other sanitizers")
    endif()

    string(REPLACE ";" "," AETHER_SANITIZER_FLAGS "${AETHER_SANITIZER_LIST}")
    add_compile_options(-fsanitize=${AETHER_SANITIZER_FLAGS} -fno-omit-frame-pointer)
    add_link_options(-fsanitize=${AETHER_SANITIZER_FLAGS})
endif()

# ── Dependencies ─────────────────────────────────────────────────────
# Enable PIC globally so deps can also be linked into the shared library.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
find_package(Threads REQUIRED)

# On Windows, place all .exe and .dll outputs in the same directory so
# test executables can find dependency DLLs (e.g. vortex.dll) at both
# build time (gtest_discover_tests) and ctest time.
if(WIN32)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()

add_subdirectory(deps/ouroboros)
add_subdirectory(deps/vortex)

if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

if(WIN32)
    set(AETHER_PKGCONFIG_THREADS_LIB "")
else()
    set(AETHER_PKGCONFIG_THREADS_LIB "-lpthread")
endif()

if(APPLE)
    set(AETHER_PLATFORM_SRC src/PlatformMac.cpp)
elseif(WIN32)
    set(AETHER_PLATFORM_SRC src/PlatformWindows.cpp)
else()
    set(AETHER_PLATFORM_SRC src/PlatformLinux.cpp)
endif()

# ── Static library ───────────────────────────────────────────────────
add_library(aether STATIC
    ${AETHER_PLATFORM_SRC}
    src/Connection.cpp
    src/FrameIO.cpp
    src/ServiceBase.cpp
    src/ClientBase.cpp
    src/TransportClientBase.cpp
    src/CApi.cpp
)
target_include_directories(aether PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/inc>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(aether PUBLIC cxx_std_17)
target_link_libraries(aether PUBLIC ouroboros vortex Threads::Threads)

# ── Shared library ───────────────────────────────────────────────────
add_library(aether_shared SHARED
    ${AETHER_PLATFORM_SRC}
    src/Connection.cpp
    src/FrameIO.cpp
    src/ServiceBase.cpp
    src/ClientBase.cpp
    src/TransportClientBase.cpp
    src/CApi.cpp
)
target_include_directories(aether_shared PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/inc>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(aether_shared PUBLIC cxx_std_17)
target_link_libraries(aether_shared PRIVATE ouroboros vortex Threads::Threads)
if(WIN32)
    set_target_properties(aether_shared PROPERTIES OUTPUT_NAME aether_shared)
else()
    set_target_properties(aether_shared PROPERTIES
        OUTPUT_NAME aether
        VERSION     ${PROJECT_VERSION}
        SOVERSION   ${PROJECT_VERSION_MAJOR}
    )
endif()

# ── Install ──────────────────────────────────────────────────────────
include(GNUInstallDirs)

install(TARGETS aether aether_shared
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# Only install the C API header for SDK consumers
install(FILES inc/aether_ipc.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# pkg-config
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/aether.pc.in
    ${CMAKE_CURRENT_BINARY_DIR}/aether.pc
    @ONLY
)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/aether.pc
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)

# CMake package config (hand-written, no EXPORT needed)
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/aetherConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/aetherConfig.cmake
    @ONLY
)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/aetherConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/aetherConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/aetherConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/aether
)

# ── Aether-Lite (C99 bare-metal embedded runtime) ────────────────
option(AETHER_BUILD_LITE "Build aether-lite C99 embedded runtime" OFF)
if(AETHER_BUILD_LITE)
    add_subdirectory(aether-lite)
endif()

# ── Fuzz testing (requires Clang with libFuzzer) ────────────────
option(AETHER_BUILD_FUZZ "Build libFuzzer harnesses" OFF)
if(AETHER_BUILD_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "AETHER_BUILD_FUZZ requires Clang (for -fsanitize=fuzzer)")
    endif()
    add_subdirectory(test/fuzz)
endif()

# ── Performance benchmarks (Google Benchmark) ───────────────────
option(AETHER_BUILD_BENCHMARKS "Build performance micro-benchmarks" OFF)
if(AETHER_BUILD_BENCHMARKS)
    add_subdirectory(bench)
endif()

# ── Tests (only when building standalone) ────────────────────────────
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    enable_testing()
    add_subdirectory(test)

    option(AETHER_BUILD_EXAMPLES "Build examples" OFF)
    if(AETHER_BUILD_EXAMPLES)
        add_subdirectory(examples)
    endif()
endif()
