# SPDX-License-Identifier: MPL-2.0

#
# The benchmark of the tape writer of the C API (dxfg_v4_tape_): the executable TapeBench
#
# The tool is not installed: no install() rule, so neither the SDK archive nor the cpack zip contains it.
#
# Two ways to build it:
#   - in the tree: src/main/c adds this directory, with the SDK library that the build of the repository has made;
#   - against an SDK archive: this directory is the top-level project, DXFG_SDK_DIR names the unpacked archive, whose
#     CMakeLists.txt defines the imported target DxFeedGraalNativeSdk:
#       cmake -S src/main/c/src/apps/TapeBench -B build-tapebench -DDXFG_SDK_DIR=<unpacked archive>
#       cmake --build build-tapebench --config Release
#

if (CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.21)
    project(TapeBench LANGUAGES C CXX)

    # A relative path given with -D is taken from the current directory (a cache entry of the type PATH).
    set(DXFG_SDK_DIR "" CACHE PATH "The unpacked SDK archive to build against")

    if (NOT EXISTS "${DXFG_SDK_DIR}/CMakeLists.txt" OR NOT EXISTS "${DXFG_SDK_DIR}/dxfg_api.h")
        message(FATAL_ERROR "Set DXFG_SDK_DIR to an unpacked SDK archive (the directory with CMakeLists.txt and "
                "dxfg_api.h), not '${DXFG_SDK_DIR}'")
    endif ()

    # The same compiler flags, rpath and default options as the build in the tree.
    include("${CMAKE_CURRENT_SOURCE_DIR}/../../../cmake/PlatformOptions.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/../../../cmake/CompileOptions.cmake")

    # The tool has no install rule, so the library needs none either (CMP0077: the option of the archive keeps this).
    set(GRAAL_NATIVE_SDK_INSTALL OFF)
    add_subdirectory("${DXFG_SDK_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/DxFeedGraalNativeSdk")
endif ()

set(target TapeBench)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CXX_EXTENSIONS OFF)

# Print status
message(STATUS "App ${target}")


#
# Executable
#

add_executable(${target})

target_sources(${target}
        PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/TapeBench/OptionsGenerator.hpp"
        )

set_target_properties(${target}
        PROPERTIES
        ${DEFAULT_PROJECT_OPTIONS}
        FOLDER "${IDE_FOLDER}"
        OUTPUT_NAME "${target}"
        )

target_include_directories(${target}
        PRIVATE
        ${DEFAULT_INCLUDE_DIRECTORIES}
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${PROJECT_BINARY_DIR}/include
        ${PROJECT_BINARY_DIR}/source/include
        )

find_package(Threads REQUIRED)

target_link_libraries(${target}
        PRIVATE
        ${DEFAULT_LIBRARIES}
        DxFeedGraalNativeSdk
        Threads::Threads
        )

target_compile_definitions(${target}
        PRIVATE
        ${DEFAULT_COMPILE_DEFINITIONS}
        )

target_compile_options(${target}
        PRIVATE
        ${DEFAULT_COMPILE_OPTIONS}
        )

target_link_options(${target}
        PRIVATE
        ${DEFAULT_LINKER_OPTIONS}
        )


#
# Custom commands
#

# Copy shared library to output directory
add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:DxFeedGraalNativeSdk> $<TARGET_FILE_DIR:${target}>
        )
