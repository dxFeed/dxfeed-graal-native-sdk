# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# The process test of the `record` tool of Qds, run through DxfgClient `qds` (the exit code of the process is the
# result of the tools):
#   CLIENT     the DxfgClient executable (the SDK library lies next to it)
#   TAPEBENCH  the TapeBench executable, which writes the input tapes with the tape writer of the SDK
#   NETTEST    the NetTest executable, the socket source of the cases 10 and 11 (optional: the cases are skipped without it)
#   SYMBOLS    the IPF file of the symbols of NetTest
#   WORK       the directory of the files of the test
#
# 1. `Qds help tools` lists the tool `record`.
# 2. `record` of a binary `file:` tape of N records (one RAW_DATA message per batch) with the pattern `*` and the
#    wildcard: exit 0 when the file ends, exactly N records on the text tape (not 3N), the same number of each record as
#    the counts of TapeBench, and one warning that names Message and Configuration.
# 3. `record` and `dump -t ...[saveAs=raw_data]` of the same input and options give the same record lines; a binary
#    tape of `record` read back by `dump` gives them too.
# 4. `record` of a larger input with a small agent buffer (the system property
#    com.devexperts.qd.impl.matrix.Agent.MaxBufferSize) and a tape slowed down after each batch (the test property
#    batchDelayMicros): all its records.
# 5. `connect -c stream -t` of the same input with the same agent buffer: fewer records than the input (the loss that
#    `record` avoids).
# 6. A `.gz` tape: exit 1, the message names the option, no tape file.
# 7. The explicit record Message: exit 1, the message names it, no tape file.
# 8. A tape in a missing directory: exit 1 with the message of the writer.
# 9. A wrong address: exit 1, an existing file of the tape keeps its content.
# 10. A tape that fails after a few batches (the test property failAfterBatches) with a socket source and no time limit:
#     exit 1 with the message, while the source still runs (no hang, no reconnection).
# 11. --stop-after with a socket source: exit 0 after the limit, records on the tape.

cmake_minimum_required(VERSION 3.19)

# The source of the cases 10 and 11, when the script runs itself with PRODUCER_ARGS: NetTest `p` with its stdout
# discarded, so that it never writes into the pipe to the tool, which exits first.
if (DEFINED PRODUCER_ARGS)
    execute_process(COMMAND "${NETTEST}" p ${PRODUCER_ARGS} RESULT_VARIABLE producer_result OUTPUT_QUIET
            ERROR_VARIABLE producer_errors TIMEOUT 60)

    if (NOT "${producer_result}" STREQUAL "0")
        message(FATAL_ERROR "p exited with ${producer_result}:\n${producer_errors}")
    endif ()

    return()
endif ()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# Runs DxfgClient qds with the arguments and sets code and output (stdout and stderr together) in the caller.
function(run_qds)
    execute_process(COMMAND "${CLIENT}" qds ${ARGN}
            WORKING_DIRECTORY "${WORK}"
            RESULT_VARIABLE result
            OUTPUT_VARIABLE out
            ERROR_VARIABLE out
            TIMEOUT 120)
    string(LENGTH "${out}" length)

    # The output of a run can be long (the statistics); its tail is enough to diagnose.
    if (length GREATER 6000)
        math(EXPR start "${length} - 6000")
        string(SUBSTRING "${out}" ${start} -1 tail)
        message("qds ${ARGN}\nexit code ${result}\noutput (tail):\n${tail}")
    else ()
        message("qds ${ARGN}\nexit code ${result}\noutput:\n${out}")
    endif ()

    set(code "${result}" PARENT_SCOPE)
    set(output "${out}" PARENT_SCOPE)
endfunction()

function(expect_code expected what)
    if (NOT "${code}" STREQUAL "${expected}")
        message(FATAL_ERROR "${what}: exit code ${code}, expected ${expected}")
    endif ()
endfunction()

function(expect_output regex what)
    if (NOT output MATCHES "${regex}")
        message(FATAL_ERROR "${what}: the output does not match ${regex}")
    endif ()
endfunction()

# The record lines of a text tape (the lines of the descriptors and the messages start with "="), in the variable named
# by out_var.
function(record_lines file out_var)
    file(STRINGS "${file}" lines REGEX "^[^=]")
    set(${out_var} "${lines}" PARENT_SCOPE)
endfunction()

# Writes a binary input tape of TapeBench with the given number of records and sets total in the caller (the sum of
# its counts file) and the variable counts_<record> of each record.
function(make_input name records)
    execute_process(COMMAND "${TAPEBENCH}" --records ${records} --symbols 500 --batch 100 --pool 5000
            --file "${WORK}/${name}.qds" --counts "${WORK}/${name}.counts"
            WORKING_DIRECTORY "${WORK}"
            RESULT_VARIABLE result
            OUTPUT_VARIABLE out
            ERROR_VARIABLE out
            TIMEOUT 120)

    if (NOT "${result}" STREQUAL "0")
        message(FATAL_ERROR "TapeBench exited with ${result}:\n${out}")
    endif ()

    file(STRINGS "${WORK}/${name}.counts" count_lines)
    set(sum 0)

    foreach (line IN LISTS count_lines)
        if (line MATCHES "^([^ ]+) ([0-9]+)$")
            math(EXPR sum "${sum} + ${CMAKE_MATCH_2}")
            set(counts_${CMAKE_MATCH_1} ${CMAKE_MATCH_2} PARENT_SCOPE)
        endif ()
    endforeach ()

    if (NOT sum EQUAL records)
        message(FATAL_ERROR "the counts of ${name} sum to ${sum}, expected ${records}")
    endif ()

    set(total ${sum} PARENT_SCOPE)
    set(count_lines "${count_lines}" PARENT_SCOPE)
endfunction()

set(records 20000)
make_input(input ${records})
set(input "file:${WORK}/input.qds[speed=max]")
set(text_options "format=text,time=none")

# 1. The list of the tools (the tool is found through META-INF/services in the native image).
run_qds(help tools)
expect_code(0 "help tools")
expect_output("\n[ \t]*Record[ \t]+- Records the data" "help tools")

# 2. N records, not 3N, when the file ends; the warning about the records that the tape writer leaves out.
run_qds(record "${input}" "*" all -t "record.txt[${text_options}]")
expect_code(0 "record of a file")
expect_output("leaves out[^\n]*Message" "record with *")
expect_output("leaves out[^\n]*Configuration" "record with *")
record_lines("${WORK}/record.txt" record_text)
list(LENGTH record_text written)

if (NOT written EQUAL total)
    message(FATAL_ERROR "record of a file of ${total} records wrote ${written}")
endif ()

foreach (line IN LISTS count_lines)
    if (line MATCHES "^([^ ]+) ([0-9]+)$")
        set(name "${CMAKE_MATCH_1}")
        set(expected "${CMAKE_MATCH_2}")
        # A copy for the filter, which changes the list in place.
        set(kind "${record_text}")
        list(FILTER kind INCLUDE REGEX "^${name}\t")
        list(LENGTH kind count)

        if (NOT count EQUAL expected)
            message(FATAL_ERROR "record wrote ${count} records ${name}, the input has ${expected}")
        endif ()
    endif ()
endforeach ()

# 3. The same lines as dump, in text and through a binary tape.
run_qds(dump "${input}" -t "dump.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of a file")
record_lines("${WORK}/dump.txt" dump_text)

if (NOT record_text STREQUAL dump_text)
    list(LENGTH dump_text dumped)
    message(FATAL_ERROR "record and dump wrote different lines (${written} and ${dumped} records)")
endif ()

run_qds(record "${input}" "*" all -t "record.qds")
expect_code(0 "record into a binary tape")
run_qds(dump "file:${WORK}/record.qds[speed=max]" -t "readback.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the binary tape of record")
record_lines("${WORK}/readback.txt" readback_text)

if (NOT readback_text STREQUAL dump_text)
    message(FATAL_ERROR "the binary tape of record has other records than dump")
endif ()

# The large input of the cases 4 and 5: the same input and the same small agent buffer for record and connect.
make_input(large 300000)
set(large_total ${total})
set(large_input "file:${WORK}/large.qds[speed=max]")
set(small_buffer -Dcom.devexperts.qd.impl.matrix.Agent.MaxBufferSize=100)

# 4. A slow tape and a small agent buffer: every record still reaches the tape (an agent buffer on the way, as in
# connect, would drop records here).
run_qds(${small_buffer} -Ddxfg.sdk.qds.record.test.batchDelayMicros=500 record "${large_input}" "*" all -c stream
        -t "slow.txt[${text_options}]")
expect_code(0 "record into a slow tape")
record_lines("${WORK}/slow.txt" slow_text)
list(LENGTH slow_text slow_written)

if (NOT slow_written EQUAL large_total)
    message(FATAL_ERROR "record into a slow tape wrote ${slow_written} of ${large_total} records")
endif ()

if (output MATCHES "records skipped")
    message(FATAL_ERROR "record into a slow tape reports skipped records")
endif ()

# 5. connect with the same input and agent buffer loses records (the tape writer of QD formats text slower than the
# file is read).
run_qds(${small_buffer} connect "${large_input}" "*" all -c stream -t "connect.txt[${text_options}]")
record_lines("${WORK}/connect.txt" connect_text)
list(LENGTH connect_text connect_written)
message("connect with an agent buffer of 100 records wrote ${connect_written} of ${large_total} records")

if (NOT connect_written LESS large_total)
    message(FATAL_ERROR "connect with a small agent buffer wrote all ${large_total} records: the red case is not red")
endif ()

# 6. A compressed tape is refused before anything is written.
run_qds(record "${input}" Quote all -t "record.txt.gz")
expect_code(1 "record into .gz")
expect_output("\\.gz" "record into .gz")

if (EXISTS "${WORK}/record.txt.gz")
    message(FATAL_ERROR "record into .gz left the file record.txt.gz")
endif ()

# 7. An explicit record that the tape writer does not have.
run_qds(record "${input}" Quote,Message all -t "message.txt[${text_options}]")
expect_code(1 "record of Message")
expect_output("does not support the record Message" "record of Message")

if (EXISTS "${WORK}/message.txt")
    message(FATAL_ERROR "record of Message left the file message.txt")
endif ()

# 8. A tape in a missing directory.
run_qds(record "${input}" Quote all -t "${WORK}/missing/record.txt[${text_options}]")
expect_code(1 "record into a missing directory")
expect_output("Cannot open the tape" "record into a missing directory")

# 9. A wrong address fails before the tape is created: an existing file of the tape keeps its content.
file(WRITE "${WORK}/kept.txt" "the content of an earlier tape\n")
run_qds(record "127.0.0.1:1[noSuchOption=1]" Quote all -t "kept.txt[${text_options}]")
expect_code(1 "record from a wrong address")
file(READ "${WORK}/kept.txt" kept)

if (NOT kept STREQUAL "the content of an earlier tape\n")
    message(FATAL_ERROR "record from a wrong address changed the existing tape: '${kept}'")
endif ()

if (NOT DEFINED NETTEST OR NETTEST STREQUAL "")
    message("No NetTest: the cases with a socket source are skipped")
    return()
endif ()

# The socket source: NetTest `p` that listens on a random port above the ephemeral ranges of Linux and Windows and
# publishes Trade of the symbols of the IPF file; the tool reconnects every 200 ms until it listens. execute_process()
# starts both commands together as a pipeline.
string(RANDOM LENGTH 4 ALPHABET "0123456789" random)
math(EXPR port "20000 + ${random}")
set(source "127.0.0.1:${port}[reconnectDelay=200]")
set(symbols "IBM,AAPL,MSFT,GOOG,TSLA")

function(run_against_source duration)
    string(TIMESTAMP started "%s")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DNETTEST=${NETTEST}"
            "-DPRODUCER_ARGS=:${port};-S;5@${SYMBOLS};-r;*/5k;--duration;${duration}"
            -P "${CMAKE_CURRENT_LIST_FILE}"
            COMMAND "${CLIENT}" qds ${ARGN}
            WORKING_DIRECTORY "${WORK}"
            RESULTS_VARIABLE codes
            OUTPUT_VARIABLE out
            ERROR_VARIABLE out
            TIMEOUT 90)
    string(TIMESTAMP ended "%s")
    math(EXPR seconds "${ended} - ${started}")
    message("qds ${ARGN} against p for ${duration}\nexit codes ${codes}, ${seconds} s\noutput:\n${out}")
    list(GET codes 1 result)
    set(code "${result}" PARENT_SCOPE)
    set(output "${out}" PARENT_SCOPE)
endfunction()

# 10. The tape fails in the middle of the run: the tool ends with 1, it does not reconnect or wait for the source.
run_against_source(12s -Ddxfg.sdk.qds.record.test.failAfterBatches=3 record "${source}" Trade "${symbols}"
        -t "failing.txt[${text_options}]")
expect_code(1 "record into a failing tape")
expect_output("The tape failed" "record into a failing tape")

# 11. --stop-after ends a run against a socket source.
math(EXPR port "${port} + 1")
set(source "127.0.0.1:${port}[reconnectDelay=200]")
run_against_source(12s record "${source}" Trade "${symbols}" --stop-after 3s -t "limited.txt[${text_options}]")
expect_code(0 "record with --stop-after")
record_lines("${WORK}/limited.txt" limited_text)
list(LENGTH limited_text limited_written)

if (NOT limited_written GREATER 0)
    message(FATAL_ERROR "record with --stop-after wrote no record")
endif ()
