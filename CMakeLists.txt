cmake_minimum_required(VERSION 3.00)

# Select the host compiler before project() enables C++, preserving CMake's cache.
if(NOT CMAKE_CXX_COMPILER)
    set(FASE_CXX "$ENV{VUL_CXX}")
    if("${FASE_CXX}" STREQUAL "")
        set(FASE_CXX clang++-18)
    endif()
    find_program(CMAKE_CXX_COMPILER NAMES "${FASE_CXX}" PATHS ENV PATH NO_DEFAULT_PATH)
    if(NOT CMAKE_CXX_COMPILER)
        message(FATAL_ERROR "Cannot find host compiler '${FASE_CXX}'. Set VUL_CXX to the path of clang++-18.")
    elseif(NOT IS_ABSOLUTE "${CMAKE_CXX_COMPILER}")
        # Resolve relative paths from the invocation directory before CMake changes directories.
        get_filename_component(CMAKE_CXX_COMPILER "${CMAKE_CXX_COMPILER}" PROGRAM)
    endif()
endif()

project(FaseRV64)

if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)

include_directories(
        src
        )

file(GLOB_RECURSE ALL_CXX_SRC
        src/*.cpp
        )

file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/conf/ DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/conf/ FILES_MATCHING PATTERN "*.ini")

add_executable(fase-rv64 ${ALL_CXX_SRC})

add_subdirectory(example)
