#
# Executable name and options
#

# Target name
set(target TapeWriterGoldenTest)

# Output name
set(output_name ${target})

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CXX_EXTENSIONS OFF)

# The golden tapes that the Maven build writes with QD (src/build/GenerateTapeGolden.java) from golden-spec.txt. The
# test looks for them when it runs and fails without them, so that it never passes with nothing compared.
get_filename_component(tape_golden_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../target/tape-writer/golden" ABSOLUTE)

message(STATUS "Test ${target}")


#
# Sources
#

set(source_path "${CMAKE_CURRENT_SOURCE_DIR}/")

file(GLOB sources CONFIGURE_DEPENDS
        "${source_path}/*.cpp"
        "${source_path}/*.hpp"
        )

# The double conversion of the tape writer (WideDecimal and Decimal of QD), compared with QD on the table that the
# Maven build writes next to the golden tapes (the library as it ships is compared too, through the C API), and used
# for the doubles of the spec in a batch.
set(tape_source_path "${CMAKE_CURRENT_SOURCE_DIR}/../../../cpp/tape")


#
# Create executable
#

# Build executable
add_executable(${target})

# Add sources to target
target_sources(${target}
        PRIVATE
        "${sources}"
        "${tape_source_path}/decimal.cpp"
        "${tape_source_path}/decimal.hpp"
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
        # The OPRA-like generator of TapeBench, which the spec uses too.
        ${CMAKE_CURRENT_SOURCE_DIR}/../../src/apps/TapeBench/include
        ${CMAKE_CURRENT_SOURCE_DIR}/../common
        "${tape_source_path}"
        )


#
# Libraries
#

target_link_libraries(${target}
        PRIVATE
        ${DEFAULT_LIBRARIES}
        doctest::doctest_with_main
        DxFeedGraalNativeSdk
        # Inflates the compressed tapes (TapeContainers.hpp).
        TapeZlib
        )


#
# Compile definitions
#

target_compile_definitions(${target}
        PRIVATE
        ${DEFAULT_COMPILE_DEFINITIONS}
        TAPE_GOLDEN_DIR="${tape_golden_dir}"
        TAPE_GOLDEN_SPEC="${CMAKE_CURRENT_SOURCE_DIR}/golden-spec.txt"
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

# The tapes are written into the directory of the test, by relative paths: the file connector of Windows reads them so.
add_test(NAME ${target} COMMAND $<TARGET_FILE:${target}> WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>)
# The time zone of the golden text tapes (GMT-03:30, see golden-spec.txt) for the C runtime of the SDK.
set_tests_properties(${target} PROPERTIES ENVIRONMENT "TZ=XXX3:30")

# A short TapeBench run whose tape the feed reads back.
if (TARGET TapeBench)
    add_test(NAME TapeBenchSmoke
            COMMAND $<TARGET_FILE:TapeBench> --records 300000 --symbols 100000 --batch 100
            --file TapeBench-smoke.qds --counts TapeBench-smoke.counts
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>)
    set_tests_properties(TapeBenchSmoke PROPERTIES FIXTURES_SETUP tape_bench_tape)

    add_test(NAME TapeBenchReadback
            COMMAND $<TARGET_FILE:${target}> "--test-case=*TapeBench*"
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>)
    set_tests_properties(TapeBenchReadback PROPERTIES
            FIXTURES_REQUIRED tape_bench_tape
            ENVIRONMENT "TAPE_BENCH_TAPE=TapeBench-smoke.qds;TAPE_BENCH_COUNTS=TapeBench-smoke.counts")

    # The same with the batch calls (--api batch).
    add_test(NAME TapeBenchBatchSmoke
            COMMAND $<TARGET_FILE:TapeBench> --api batch --records 300000 --symbols 100000 --batch 100
            --file TapeBench-batch-smoke.qds --counts TapeBench-batch-smoke.counts
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>)
    set_tests_properties(TapeBenchBatchSmoke PROPERTIES FIXTURES_SETUP tape_bench_batch_tape)

    add_test(NAME TapeBenchBatchReadback
            COMMAND $<TARGET_FILE:${target}> "--test-case=*TapeBench*"
            WORKING_DIRECTORY $<TARGET_FILE_DIR:${target}>)
    set_tests_properties(TapeBenchBatchReadback PROPERTIES
            FIXTURES_REQUIRED tape_bench_batch_tape
            ENVIRONMENT "TAPE_BENCH_TAPE=TapeBench-batch-smoke.qds;TAPE_BENCH_COUNTS=TapeBench-batch-smoke.counts")
endif ()


#
# Custom commands
#

# Copy shared library to output directory
add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:DxFeedGraalNativeSdk> $<TARGET_FILE_DIR:${target}>
        )
