#
# Executable name and options
#

# Target name
set(target OrcsTimeoutTest)

# Output name
set(output_name ${target})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CXX_EXTENSIONS OFF)
set(C_EXTENSIONS OFF)

# Print status
message(STATUS "Test ${target}")


#
# Sources
#

set(include_path "${CMAKE_CURRENT_SOURCE_DIR}/")
set(source_path "${CMAKE_CURRENT_SOURCE_DIR}/")

file(GLOB headers CONFIGURE_DEPENDS
        "${include_path}/*.h"
        "${include_path}/*.hpp"
        )
file(GLOB sources CONFIGURE_DEPENDS
        "${source_path}/*.c"
        "${source_path}/*.cpp"
        "${source_path}/*.h"
        "${source_path}/*.hpp"
        )


#
# Create executable
#

# Build executable
add_executable(${target})

# Add sources to target
target_sources(${target}
        PRIVATE
        "${headers}"
        "${sources}"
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
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
        )


#
# Libraries
#

target_link_libraries(${target}
        PRIVATE
        ${DEFAULT_LIBRARIES}
        doctest::doctest_with_main
        DxFeedGraalNativeSdk
        $<$<PLATFORM_ID:Windows>:ws2_32>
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

# Each case creates an isolate of its own, and the G1 GC allows one isolate per process: each case runs in a process of
# its own, as an entry <name>=<pattern of the case name> (no commas: doctest splits the filter there).
set(cases
        SendingTimeout=a*request*that*cannot*be*sent*
        Close=close*releases*a*request*
        InvalidArguments=a*negative*timeout*
        )

set(patterns)

foreach (case IN LISTS cases)
    string(REGEX MATCH "^([^=]+)=(.+)$" matched "${case}")
    add_test(NAME ${target}.${CMAKE_MATCH_1} COMMAND $<TARGET_FILE:${target}> "--test-case=${CMAKE_MATCH_2}")
    # A request that nothing releases must fail the test, not hang it.
    set_tests_properties(${target}.${CMAKE_MATCH_1} PROPERTIES TIMEOUT 120)
    list(APPEND patterns "${CMAKE_MATCH_2}")
endforeach ()

# A case that no pattern matches would not run (doctest passes when a filter matches nothing): this entry passes when
# the patterns leave no case out.
list(JOIN patterns "," patterns)
add_test(NAME ${target}.AllCasesNamed COMMAND $<TARGET_FILE:${target}> --count "--test-case-exclude=${patterns}")
set_tests_properties(${target}.AllCasesNamed PROPERTIES
        PASS_REGULAR_EXPRESSION "passing the current filters: 0[\r\n]")


#
# Custom commands
#

# Copy shared library to output directory
add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:DxFeedGraalNativeSdk> $<TARGET_FILE_DIR:${target}>
        )
