# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(aether_generated_host_checks LANGUAGES C CXX)
if(NOT AETHER_ROOT OR NOT GENERATED_DIR OR NOT CHECK_MODE)
    message(FATAL_ERROR "AETHER_ROOT, GENERATED_DIR and CHECK_MODE are required")
endif()
set(FIXTURES "${CMAKE_CURRENT_LIST_DIR}/..")
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
if(MSVC)
    # MSVC offers conforming C11 mode, which covers this C99 source subset.
    set(CMAKE_C_STANDARD 11)
    add_compile_options(/W4 /WX "$<$<COMPILE_LANGUAGE:CXX>:/permissive->"
        "$<$<COMPILE_LANGUAGE:CXX>:/GR->" "$<$<COMPILE_LANGUAGE:CXX>:/EHs-c->")
    add_compile_definitions(_HAS_EXCEPTIONS=0 _CRT_SECURE_NO_WARNINGS)
elseif(CMAKE_C_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$" AND
       CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror
        "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>" "$<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>")
else()
    message(FATAL_ERROR "Required generated-code qualification supports MSVC, GNU, Clang and AppleClang")
endif()
include_directories("${GENERATED_DIR}" "${FIXTURES}" "${AETHER_ROOT}/core/include"
    "${AETHER_ROOT}/protocol/include" "${AETHER_ROOT}/aether-lite/portable/include")

function(guard target)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(${target} PRIVATE "${AETHER_ROOT}/core/tests/allocation_guard.cpp")
        foreach(symbol malloc calloc realloc free aligned_alloc posix_memalign)
            target_link_options(${target} PRIVATE "LINKER:--wrap=${symbol}")
        endforeach()
    endif()
endfunction()

if(CHECK_MODE STREQUAL "empty")
    add_library(empty_codec STATIC "${GENERATED_DIR}/empty_core.c")
else()
    add_library(check_core STATIC "${AETHER_ROOT}/core/src/channel.cpp"
        "${AETHER_ROOT}/core/src/sender.cpp" "${AETHER_ROOT}/core/src/rpc.cpp")
    if(CHECK_MODE STREQUAL "sensor")
        add_executable(generated-core-test "${FIXTURES}/exercise.cpp" "${GENERATED_DIR}/shadow.cpp")
        target_link_libraries(generated-core-test PRIVATE check_core)
        guard(generated-core-test)
    elseif(CHECK_MODE STREQUAL "events")
        target_sources(check_core PRIVATE "${AETHER_ROOT}/core/src/ownership.cpp" "${AETHER_ROOT}/core/src/pubsub.cpp")
        add_executable(events-test "${FIXTURES}/events.cpp")
        target_link_libraries(events-test PRIVATE check_core)
        guard(events-test)
    elseif(CHECK_MODE STREQUAL "text")
        add_library(check_text STATIC "${GENERATED_DIR}/labels_core.c"
            "${AETHER_ROOT}/aether-lite/portable/src/lite.c"
            "${AETHER_ROOT}/protocol/src/wire.c" "${AETHER_ROOT}/protocol/src/stream.c"
            "${AETHER_ROOT}/protocol/src/negotiation.c")
        add_executable(text-test "${FIXTURES}/text.cpp")
        target_link_libraries(text-test PRIVATE check_core check_text)
        guard(text-test)
    elseif(CHECK_MODE STREQUAL "floats")
        add_library(check_floats STATIC "${GENERATED_DIR}/floats_core.c"
            "${AETHER_ROOT}/aether-lite/portable/src/lite.c"
            "${AETHER_ROOT}/protocol/src/wire.c" "${AETHER_ROOT}/protocol/src/stream.c"
            "${AETHER_ROOT}/protocol/src/negotiation.c")
        add_executable(floats-test "${FIXTURES}/floats.cpp")
        target_link_libraries(floats-test PRIVATE check_core check_floats)
        guard(floats-test)
    elseif(CHECK_MODE STREQUAL "cross")
        add_library(check_firmware STATIC "${GENERATED_DIR}/telemetry_core.c" "${GENERATED_DIR}/sensor_core.c"
            "${FIXTURES}/cross_service.c" "${AETHER_ROOT}/aether-lite/portable/src/lite.c"
            "${AETHER_ROOT}/protocol/src/wire.c" "${AETHER_ROOT}/protocol/src/stream.c"
            "${AETHER_ROOT}/protocol/src/negotiation.c")
        add_executable(service "${FIXTURES}/cross_main.c")
        target_link_libraries(service PRIVATE check_firmware)
        target_sources(check_core PRIVATE "${AETHER_ROOT}/core/src/stream_rpc.cpp"
            "${AETHER_ROOT}/core/src/stream.cpp" "${AETHER_ROOT}/core/src/wire.cpp")
        add_executable(cross-cpp "${FIXTURES}/cross_cpp.cpp")
        target_link_libraries(cross-cpp PRIVATE check_core check_firmware)
        guard(cross-cpp)
    else()
        message(FATAL_ERROR "Unknown CHECK_MODE=${CHECK_MODE}")
    endif()
endif()
