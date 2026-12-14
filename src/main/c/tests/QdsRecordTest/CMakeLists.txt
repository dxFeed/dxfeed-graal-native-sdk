# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# The `record` tool of Qds in a process: DxfgClient `qds` against input tapes of TapeBench and a NetTest source (see the
# cases in QdsRecordProcess.cmake). DxfgClient, TapeBench and NetTest have the SDK library next to them (post-build
# copies of their targets).

message(STATUS "Test QdsRecordProcess")

# The helper that sends the stop signals (Ctrl+Break on Windows, SIGINT or SIGTERM elsewhere) to the tool.
add_executable(QdsStopSignal stop_signal.cpp)
set_target_properties(QdsStopSignal PROPERTIES ${DEFAULT_PROJECT_OPTIONS} FOLDER "${IDE_FOLDER}")
target_compile_options(QdsStopSignal PRIVATE ${DEFAULT_COMPILE_OPTIONS})

# The golden tape of QD with the records Message and Configuration (the Maven build writes it, see
# TapeWriterGoldenTest), the input of the case 7.
get_filename_component(tape_golden_objects
        "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../target/tape-writer/golden/objects-message/objects-message.qds"
        ABSOLUTE)

add_test(NAME QdsRecordProcess
        COMMAND ${CMAKE_COMMAND}
        "-DCLIENT=$<TARGET_FILE:DxfgClient>"
        "-DTAPEBENCH=$<TARGET_FILE:TapeBench>"
        "-DNETTEST=$<TARGET_FILE:NetTest>"
        "-DSTOP_SIGNAL=$<TARGET_FILE:QdsStopSignal>"
        "-DSYMBOLS=${CMAKE_CURRENT_SOURCE_DIR}/../NetTestTest/symbols.ipf"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/QdsRecordProcess"
        "-DOBJECTS=${tape_golden_objects}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/QdsRecordProcess.cmake")
set_tests_properties(QdsRecordProcess PROPERTIES TIMEOUT 300)
