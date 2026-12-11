# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
cmake_minimum_required(VERSION 3.20)
project(aether_freertos_runtime LANGUAGES C CXX ASM)
set(FREERTOS_KERNEL_DIR "" CACHE PATH "Pinned FreeRTOS kernel source directory")
if(NOT EXISTS "${FREERTOS_KERNEL_DIR}/tasks.c")
    message(FATAL_ERROR "Set FREERTOS_KERNEL_DIR to pinned actual kernel sources")
endif()
set(AETHER_CORE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(../../core core)
add_library(freertos_kernel STATIC
    ${FREERTOS_KERNEL_DIR}/tasks.c
    ${FREERTOS_KERNEL_DIR}/queue.c
    ${FREERTOS_KERNEL_DIR}/list.c
    ${FREERTOS_KERNEL_DIR}/portable/GCC/ARM_CM3/port.c)
target_compile_options(freertos_kernel PRIVATE "-ffile-prefix-map=${FREERTOS_KERNEL_DIR}=FreeRTOS-Kernel")
target_include_directories(freertos_kernel PUBLIC . ${FREERTOS_KERNEL_DIR}/include
    ${FREERTOS_KERNEL_DIR}/portable/GCC/ARM_CM3)
add_executable(aether_freertos main.cpp board.cpp)
target_compile_features(aether_freertos PRIVATE cxx_std_20)
target_compile_options(aether_freertos PRIVATE -Wall -Wextra -Werror)
target_link_options(aether_freertos PRIVATE -nostartfiles --specs=nosys.specs
    -Wl,--gc-sections -T${CMAKE_CURRENT_SOURCE_DIR}/link.ld
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/aether_freertos.map)
set_target_properties(aether_freertos PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/link.ld)
target_link_libraries(aether_freertos PRIVATE aether::core freertos_kernel)
