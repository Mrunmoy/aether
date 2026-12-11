# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(aether_supplemental_measurements LANGUAGES C CXX ASM)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "Native Linux measurement fixture required")
endif()
find_package(aether_core 0.1 CONFIG REQUIRED)
find_package(aether_shared_memory 0.1 CONFIG REQUIRED COMPONENTS sender)
# The existing ThreadX target sees aether::core above and therefore uses only
# installed runtime code. THREADX_DIR is the separately archived pinned kernel.
add_subdirectory(../rtos threadx-benchmark)
add_executable(fanout_benchmark fanout.cpp)
target_compile_features(fanout_benchmark PRIVATE cxx_std_20)
target_compile_options(fanout_benchmark PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror)
target_link_libraries(fanout_benchmark PRIVATE aether::shared_sender)
