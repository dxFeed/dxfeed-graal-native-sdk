#
# Executable name and options
#

# Target name
set(target TapeWriterUnitTest)

# Output name
set(output_name ${target})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CXX_EXTENSIONS OFF)

# The internals of the tape writer, compiled into the test with the scheme that the Maven build generates.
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
# The writer without the exported functions of the library (dxfg_v4_qtp_writer.cpp): the test calls its classes.
file(GLOB tape_sources CONFIGURE_DEPENDS
        "${tape_source_path}/*.hpp"
        "${tape_source_path}/*.cpp"
        )
list(FILTER tape_sources EXCLUDE REGEX ".*/dxfg_v4_qtp_writer\\.cpp$")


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
        Threads::Threads
        # The zlib of the writer, and the inflate side for the checks of the compressed tapes.
        TapeZlib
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

add_test(NAME ${target} COMMAND $<TARGET_FILE:${target}>)

# The JDK reads a zip64 entry of the writer as QD does (ZipCheck.java), when the build has Java.
find_package(Java COMPONENTS Runtime QUIET)

if (Java_JAVA_EXECUTABLE)
    set_tests_properties(${target} PROPERTIES ENVIRONMENT
            "TAPE_TEST_JAVA=${Java_JAVA_EXECUTABLE};TAPE_TEST_ZIP_CHECK=${CMAKE_CURRENT_SOURCE_DIR}/ZipCheck.java")
else ()
    message(STATUS "Test ${target}: no Java, the JDK does not check the zip64 entry")
endif ()
