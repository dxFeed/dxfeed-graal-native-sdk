#
# Executable name and options
#

# Target name
set(target SystemNativeTest)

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
        )


#
# Compile definitions
#

# The version that dxfg_v4_system_get_version() must report: project.version, the first <version> of pom.xml.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../pom.xml" POM_XML)
string(REGEX MATCH "<version>([^<]+)</version>" POM_VERSION_TAG "${POM_XML}")

if (NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "No <version> in pom.xml")
endif ()

set(DXFG_TEST_SDK_VERSION "${CMAKE_MATCH_1}")

# The QDS version that dxfg_v4_system_get_build_info() must report: <qd.version> of pom.xml.
string(REGEX MATCH "<qd\\.version>([^<]+)</qd\\.version>" POM_QD_VERSION_TAG "${POM_XML}")

if (NOT CMAKE_MATCH_1)
    message(FATAL_ERROR "No <qd.version> in pom.xml")
endif ()

set(DXFG_TEST_QD_VERSION "${CMAKE_MATCH_1}")

target_compile_definitions(${target}
        PRIVATE
        ${DEFAULT_COMPILE_DEFINITIONS}
        DXFG_TEST_SDK_VERSION="${DXFG_TEST_SDK_VERSION}"
        DXFG_TEST_QD_VERSION="${DXFG_TEST_QD_VERSION}"
        # How the tested library was built (its GC): the build-info file of the same Maven build.
        DXFG_TEST_BUILD_INFO="${GRAAL_CUSTOM_BIN_LOCATION}../docs/graal-native-sdk-build-info.properties"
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
        UnsetProperty=Check*reads*unset*property
        Property=Check*write/read*property
        Version=The*version*is*the*one*of*the*build
        AdvancedRevision=The*advanced*revision*
        Features=The*features*of*the*headers*
        BuildInfo=The*build*info*
        RuntimeStatistics.Fresh=The*runtime*statistics*of*a*fresh*isolate*
        RuntimeStatistics.Allocation=The*runtime*statistics*count*the*collections*
        RuntimeStatistics.AttachedThread=The*runtime*statistics*count*an*attached*thread*
        RuntimeStatistics.Closed=The*runtime*statistics*fail*on*a*NULL*
        Experimental=DXFG_EXPERIMENTAL*defined*by*the*application*
        )
# The case with two isolates in one process: not run with the G1 GC.
set(multi_isolate_cases
        DifferentIsolates=Check*in*different*isolate
        )

set(patterns)

foreach (case IN LISTS cases multi_isolate_cases)
    string(REGEX MATCH "^([^=]+)=(.+)$" matched "${case}")
    add_test(NAME ${target}.${CMAKE_MATCH_1} COMMAND $<TARGET_FILE:${target}> "--test-case=${CMAKE_MATCH_2}")
    list(APPEND patterns "${CMAKE_MATCH_2}")
endforeach ()

foreach (case IN LISTS multi_isolate_cases)
    string(REGEX MATCH "^([^=]+)=" matched "${case}")
    set_tests_properties(${target}.${CMAKE_MATCH_1} PROPERTIES LABELS multi-isolate)
endforeach ()

# A case that no pattern matches would not run (doctest passes when a filter matches nothing): this entry passes when
# the patterns leave no case out.
list(JOIN patterns "," patterns)
add_test(NAME ${target}.AllCasesNamed COMMAND $<TARGET_FILE:${target}> --count "--test-case-exclude=${patterns}")
set_tests_properties(${target}.AllCasesNamed PROPERTIES
        PASS_REGULAR_EXPRESSION "passing the current filters: 0[\r\n]")

# A call of an experimental function with DXFG_EXPERIMENTAL defined as a deprecation attribute: the test builds it
# with the deprecation warning as an error and passes when the compiler names the function and the message.
add_library(${target}_ExperimentalMarker OBJECT EXCLUDE_FROM_ALL "${source_path}/experimental_marker/call.cpp")
target_link_libraries(${target}_ExperimentalMarker PRIVATE DxFeedGraalNativeSdk)

if (MSVC)
    target_compile_options(${target}_ExperimentalMarker PRIVATE /we4996)
else ()
    target_compile_options(${target}_ExperimentalMarker PRIVATE -Werror=deprecated-declarations)
endif ()

add_test(NAME ${target}_ExperimentalMarker
        COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target ${target}_ExperimentalMarker --config $<CONFIG>)
set_tests_properties(${target}_ExperimentalMarker PROPERTIES
        PASS_REGULAR_EXPRESSION "dxfg_v4_DXEndpoint_getLastConnectionError[^\r\n]*experimental")


#
# Custom commands
#

# Copy shared library to output directory
add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:DxFeedGraalNativeSdk> $<TARGET_FILE_DIR:${target}>
        )
