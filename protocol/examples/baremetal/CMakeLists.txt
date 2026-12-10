# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
cmake_minimum_required(VERSION 3.20)
project(aether_c99_baremetal LANGUAGES C)
set(AETHER_WIRE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(../.. wire)
add_executable(aether_c99_baremetal firmware.c runtime.c)
set_target_properties(aether_c99_baremetal PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_options(aether_c99_baremetal PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
target_link_options(aether_c99_baremetal PRIVATE -nostdlib -T${CMAKE_CURRENT_SOURCE_DIR}/microbit.ld
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/aether_c99_baremetal.map)
set_target_properties(aether_c99_baremetal PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/microbit.ld)
target_link_libraries(aether_c99_baremetal PRIVATE aether::wire gcc)
