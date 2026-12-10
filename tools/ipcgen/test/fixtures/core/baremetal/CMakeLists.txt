# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(aether_generated_c99_firmware LANGUAGES C)
if(NOT AETHER_ROOT OR NOT GENERATED_DIR)
    message(FATAL_ERROR "AETHER_ROOT and GENERATED_DIR are required")
endif()
set(AETHER_WIRE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(AETHER_LITE_CORE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${AETHER_ROOT}/aether-lite/portable" lite)
add_executable(generated_firmware firmware.c "${GENERATED_DIR}/telemetry_core.c" "${GENERATED_DIR}/floats_core.c" "${GENERATED_DIR}/labels_core.c"
    "${AETHER_ROOT}/protocol/examples/baremetal/runtime.c")
target_include_directories(generated_firmware PRIVATE "${GENERATED_DIR}")
set_target_properties(generated_firmware PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_options(generated_firmware PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
set(LINK_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/microbit.ld")
target_link_options(generated_firmware PRIVATE -nostdlib "-T${LINK_SCRIPT}"
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/generated_firmware.map")
set_target_properties(generated_firmware PROPERTIES LINK_DEPENDS "${LINK_SCRIPT}")
target_link_libraries(generated_firmware PRIVATE aether::lite_core aether::wire gcc)
