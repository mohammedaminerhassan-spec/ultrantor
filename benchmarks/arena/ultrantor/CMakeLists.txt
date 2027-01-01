cmake_minimum_required(VERSION 3.16)
project(ultrantor_arena_bench LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Path to the ultrantor source directory. Override with -DULTRANTOR_DIR=/path/to/ultrantor
set(ULTRANTOR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../.." CACHE PATH "Path to ultrantor source tree")

if(NOT EXISTS "${ULTRANTOR_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "ultrantor CMakeLists.txt not found at: ${ULTRANTOR_DIR}. Pass -DULTRANTOR_DIR=...")
endif()

add_subdirectory("${ULTRANTOR_DIR}" "${CMAKE_BINARY_DIR}/ultrantor_build")

add_executable(ultrantor_bench main.cpp)
target_link_libraries(ultrantor_bench PRIVATE ultrantor::ultrantor)

# Match Chttp-web arena binary linkage on Linux: static + gc-sections + strip
# removes libstdc++.so / ld.so faulted pages from Idle & Peak RSS.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ultrantor_bench PRIVATE $<$<CONFIG:Release>:-O3 -ffunction-sections -fdata-sections>)
    if(NOT ULTRANTOR_SECURITY_MODE)
        target_link_options(ultrantor_bench PRIVATE $<$<CONFIG:Release>:-static -Wl,--gc-sections -Wl,-z,noseparate-code -Wl,-w -Wl,-s>)
    else()
        target_link_options(ultrantor_bench PRIVATE $<$<CONFIG:Release>:-Wl,--gc-sections -Wl,-s>)
    endif()
endif()
