# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR})
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(aether_h743_zephyr LANGUAGES C CXX)
get_filename_component(AETHER_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
set(AETHER_H743_WORKLOAD_HOST_TEST OFF CACHE BOOL "" FORCE)
# Zephyr compiler/link properties must reach external production CMake libraries.
link_libraries("$<BUILD_INTERFACE:zephyr_interface>")
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../workload workload)
set(AETHER_H743_DURATION_SECONDS 10 CACHE STRING "Actual bounded run duration")
set(AETHER_H743_REVISION development CACHE STRING "Exact source revision")
target_compile_definitions(aether_h743_runner PRIVATE AETHER_H743_DURATION_SECONDS=${AETHER_H743_DURATION_SECONDS} AETHER_H743_PLATFORM_NAME="zephyr" AETHER_H743_REVISION="${AETHER_H743_REVISION}")
target_sources(app PRIVATE adapter.cpp)
target_link_libraries(app PRIVATE aether_h743_runner)

target_sources(app PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../workload/allocation_guard.c)
zephyr_ld_options(-Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free -Wl,--wrap=aligned_alloc -Wl,--wrap=posix_memalign)

# Zephyr's newlib shim uses include_next; classify this external SDK directory as
# a system include while retaining production C99 pedantic warnings unchanged.
foreach(t aether_wire aether_core aether_lite_core aether_h743_workload aether_h743_runner)
  target_include_directories(${t} SYSTEM PRIVATE ${ZEPHYR_BASE}/lib/libc/newlib/include)
endforeach()

target_sources(app PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../common/cpu_sampling.cpp)
target_compile_definitions(app PRIVATE H743_ZEPHYR=1)
set(expected_cache 0)
if(CONFIG_ICACHE)
  math(EXPR expected_cache "${expected_cache}+2")
endif()
if(CONFIG_DCACHE)
  math(EXPR expected_cache "${expected_cache}+1")
endif()
target_compile_definitions(aether_h743_runner PRIVATE AETHER_H743_EXPECTED_CACHE_STATE=${expected_cache})
