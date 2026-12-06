# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# The `record` tool of Qds in a process: DxfgClient `qds` against input tapes of TapeBench and a NetTest source (see the
# cases in QdsRecordProcess.cmake). DxfgClient, TapeBench and NetTest have the SDK library next to them (post-build
# copies of their targets).

message(STATUS "Test QdsRecordProcess")

add_test(NAME QdsRecordProcess
        COMMAND ${CMAKE_COMMAND}
        "-DCLIENT=$<TARGET_FILE:DxfgClient>"
        "-DTAPEBENCH=$<TARGET_FILE:TapeBench>"
        "-DNETTEST=$<TARGET_FILE:NetTest>"
        "-DSYMBOLS=${CMAKE_CURRENT_SOURCE_DIR}/../NetTestTest/symbols.ipf"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/QdsRecordProcess"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/QdsRecordProcess.cmake")
set_tests_properties(QdsRecordProcess PROPERTIES TIMEOUT 300)
