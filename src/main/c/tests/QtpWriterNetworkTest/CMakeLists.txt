#
# Executable name and options
#

# Target name
set(target QtpWriterNetworkTest)

# Output name
set(output_name ${target})

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CXX_EXTENSIONS OFF)

# The network part of the tape writer (src/main/cpp/tape/net_part.cpp) compiled into the test, with the scheme that the
# Maven build generates; the SDK plays the QD peer (a dxFeed endpoint in the FEED role, in this process).
set(tape_source_path "${CMAKE_CURRENT_SOURCE_DIR}/../../../cpp/tape")
set(tape_scheme_source "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../target/tape-writer/generated/tape_scheme.cpp")

if (NOT EXISTS "${tape_scheme_source}")
    message(STATUS "Test ${target} is skipped: no ${tape_scheme_source} (run the Maven build first)")
    return()
endif ()

# Print status
message(STATUS "Test ${target}")


#
# Sources
#

set(source_path "${CMAKE_CURRENT_SOURCE_DIR}/")

file(GLOB sources CONFIGURE_DEPENDS
        "${source_path}/*.cpp"
        "${source_path}/*.hpp"
        )

# The files of the network part and what it needs: the sockets, the encoder of the connection, the parser of the peer's
# messages and the table of its subscriptions, and the decimals for the fields of the records.
set(tape_sources
        "${tape_source_path}/net_part.cpp"
        "${tape_source_path}/net_socket.cpp"
        "${tape_source_path}/platform.cpp"
        "${tape_source_path}/binary_encoder.cpp"
        "${tape_source_path}/qtp_session.cpp"
        "${tape_source_path}/qtp_subscription.cpp"
        "${tape_source_path}/net_conflation.cpp"
        "${tape_source_path}/decimal.cpp"
        )


#
# Create executable
#

# Build executable
add_executable(${target})

# Add sources to target
target_sources(${target}
        PRIVATE
        "${sources}"
        "${tape_sources}"
        "${tape_scheme_source}"
        )


#
# Project options
#

set_target_properties(${target}
        PROPERTIES
        ${DEFAULT_PROJECT_OPTIONS}
        FOLDER "${IDE_FOLDER}"
        OUTPUT_NAME "${output_name}"
        )


#
# Include directories
#

target_include_directories(${target}
        PRIVATE
        ${DEFAULT_INCLUDE_DIRECTORIES}
        ${PROJECT_BINARY_DIR}/include
        ${PROJECT_BINARY_DIR}/source/include
        "${tape_source_path}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../api"
        "${CMAKE_CURRENT_SOURCE_DIR}/../common"
        )


#
# Libraries
#

find_package(Threads REQUIRED)

# The sockets of the writer (net_socket.cpp) use Winsock.
if (WIN32)
    target_link_libraries(${target} PRIVATE ws2_32)
endif ()

target_link_libraries(${target}
        PRIVATE
        ${DEFAULT_LIBRARIES}
        doctest::doctest_with_main
        DxFeedGraalNativeSdk
        Threads::Threads
        )


#
# Compile definitions
#

target_compile_definitions(${target}
        PRIVATE
        ${DEFAULT_COMPILE_DEFINITIONS}
        )


#
# Compile options
#

target_compile_options(${target}
        PRIVATE
        ${DEFAULT_COMPILE_OPTIONS}
        )


#
# Linker options
#

target_link_options(${target}
        PRIVATE
        ${DEFAULT_LINKER_OPTIONS}
        )


#
# Testing
#

add_test(NAME ${target} COMMAND $<TARGET_FILE:${target}> WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>)


#
# Custom commands
#

# Copy shared library to output directory
add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:DxFeedGraalNativeSdk> $<TARGET_FILE_DIR:${target}>
        )
