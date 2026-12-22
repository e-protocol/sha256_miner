cmake_minimum_required(VERSION 3.22)

project(sha256_miner)
enable_language(C CXX)
message("Build type: " ${CMAKE_BUILD_TYPE})
set(TARGET_NAME ${PROJECT_NAME})
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_DEFAULT_SOURCE")     #need for PCH
include(libs.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/libs/fast_tcp/fast_tcp.cmake)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

# Sources
set(sources_SRCS
	${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/json_parser.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/miner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/cpu_miner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/task_processor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/gpu_miner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/client_ctrl.cpp
    ${fast_tcp_src}
)

# Include directories for all compilers
set(include_DIRS
${CMAKE_CURRENT_SOURCE_DIR}/libs
${fast_tcp_inc}
)

# Include directories for each compiler
set(include_c_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/inc
)
set(include_cxx_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/inc
)

#add_definitions(-D_GNU_SOURCE)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

setup_libs(${CMAKE_PROJECT_NAME})

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PUBLIC ${sources_SRCS})

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    ${include_DIRS}
    $<$<COMPILE_LANGUAGE:C>: ${include_c_DIRS}>
    $<$<COMPILE_LANGUAGE:CXX>: ${include_cxx_DIRS}>
)

# Add pch files
target_precompile_headers(${PROJECT_NAME} PRIVATE 
    <ctime>
    <chrono>
    <string> 
    <vector> 
    <queue>
    <thread> 
    <atomic> 
    <mutex>
    <condition_variable>
    <cstdio>
    <cstdint>
    <fstream>
    <sstream>
    <iterator>
    <filesystem>
    <CL/cl.h>
    <CL/cl_ext.h>
)

set(COPY_FILES 
    "settings.json"
    "src/kernel.cl"
)

foreach(FILE_PATH ${COPY_FILES})
    #get only file name
    get_filename_component(FILE_NAME ${FILE_PATH} NAME)

    add_custom_command(
        TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/${FILE_PATH}"
        "${CMAKE_CURRENT_BINARY_DIR}/${FILE_NAME}")
endforeach()


#set flags
#------------------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
endif()

include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_supported OUTPUT error)
if(ipo_supported)
    set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_ENABLE_RELEASE TRUE)
endif()

target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE
    $<$<CONFIG:Release>:-O3>            # Max optimization
    $<$<CONFIG:Release>:-fno-plt>       # external direct all (OpenSSL, OpenCL)
    $<$<CONFIG:Release>:-flto>          # Link Time Optimization
    $<$<CONFIG:Release>:-funroll-loops> # Unroll  cycles
)

target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE $<$<CONFIG:Release>:-mtune=generic>)

target_link_options(${CMAKE_PROJECT_NAME} PRIVATE
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:Release>:-flto>
)