# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Mrunmoy <mrunmoy@gmail.com>
cmake_minimum_required(VERSION 3.20)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(aether_zephyr_runtime LANGUAGES C CXX)
get_filename_component(AETHER_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
target_include_directories(app PRIVATE ${AETHER_ROOT}/core/include)
target_sources(app PRIVATE src/main.cpp
    ${AETHER_ROOT}/core/src/channel.cpp
    ${AETHER_ROOT}/core/src/endpoints.cpp
    ${AETHER_ROOT}/core/src/sender.cpp
    ${AETHER_ROOT}/core/src/rpc.cpp
    ${AETHER_ROOT}/core/src/ownership.cpp
    ${AETHER_ROOT}/core/src/pubsub.cpp)
target_compile_options(app PRIVATE -Wall -Wextra -Werror -fno-exceptions -fno-rtti)
