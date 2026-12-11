cmake_minimum_required(VERSION 3.20)
project(aether_daq_campaign LANGUAGES CXX)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "The process DAQ campaign requires Linux")
endif()
if(NOT TARGET aether::core)
    find_package(aether_core 0.1 CONFIG REQUIRED)
endif()
if(NOT TARGET aether::shared_memory)
    find_package(aether_shared_memory 0.1 CONFIG REQUIRED COMPONENTS sender)
endif()
find_package(aether_ipcgen 0.1 CONFIG REQUIRED)
message(STATUS "DAQ uses installed generator: ${AETHER_IPCGEN_EXECUTABLE}")
set(contract_names sensor_configuration storage networking diagnostics)
set(contract_ids 1001 1002 1003 1004)
set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(generated_contracts)
foreach(index RANGE 0 3)
    list(GET contract_names ${index} contract_name)
    list(GET contract_ids ${index} service_id)
    set(header "${generated_dir}/${contract_name}_core.hpp")
    set(manifest "${generated_dir}/${contract_name}_schema.json")
    add_custom_command(OUTPUT "${header}" "${manifest}"
        COMMAND ${AETHER_IPCGEN_COMMAND}
            "${CMAKE_CURRENT_SOURCE_DIR}/contracts/${contract_name}.idl"
            --backend core_cpp --service-id ${service_id} --schema-version 1
            --outdir "${generated_dir}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/contracts/${contract_name}.idl"
                "${AETHER_IPCGEN_EXECUTABLE}"
        COMMENT "Generate typed DAQ ${contract_name} service ${service_id}/schema 1"
        VERBATIM)
    list(APPEND generated_contracts "${header}" "${manifest}")
endforeach()
add_custom_target(aether_daq_contracts DEPENDS ${generated_contracts})
add_executable(aether_daq_campaign main.cpp)
add_dependencies(aether_daq_campaign aether_daq_contracts)
target_include_directories(aether_daq_campaign PRIVATE "${generated_dir}")
target_link_libraries(aether_daq_campaign PRIVATE aether::core aether::shared_memory)
target_compile_features(aether_daq_campaign PRIVATE cxx_std_20)
target_compile_options(aether_daq_campaign PRIVATE -Wall -Wextra -Wpedantic -Werror -fno-exceptions -fno-rtti)
