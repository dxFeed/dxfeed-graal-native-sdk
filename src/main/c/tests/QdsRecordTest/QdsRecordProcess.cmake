# Copyright (c) 2026 Devexperts LLC.
# SPDX-License-Identifier: MPL-2.0

# The process test of the `record` tool of Qds, run through DxfgClient `qds` (the exit code of the process is the
# result of the tools):
#   CLIENT     the DxfgClient executable (the SDK library lies next to it)
#   TAPEBENCH  the TapeBench executable, which writes the input tapes with the tape writer of the SDK
#   NETTEST    the NetTest executable, the socket source of the cases 11 to 14 (optional: the cases are skipped without it)
#   STOP_SIGNAL the QdsStopSignal executable, which sends the stop signals of the cases 10 and 13 (optional: the cases
#              are skipped without it)
#   SYMBOLS    the IPF file of the symbols of NetTest
#   WORK       the directory of the files of the test
#   OBJECTS    the golden tape of QD with the records Message and Configuration (objects-message.qds)
#
# 1. `Qds help tools` lists the tool `record`.
# 2. `record` of a binary `file:` tape of N records (one RAW_DATA message per batch) with the pattern `*` and the
#    wildcard: exit 0 when the file ends, exactly N records on the text tape (not 3N), the same number of each record as
#    the counts of TapeBench, and one warning that names Message and Configuration (a text tape takes no serialized
#    object). The pattern `*` into a binary tape leaves out no record.
# 3. `record` and `dump -t ...[saveAs=raw_data]` of the same input and options give the same record lines; a binary
#    tape of `record` read back by `dump` gives them too. So do they with the scheme properties -Ddxscheme.bat=millis
#    and -Ddxscheme.price=int (`record` opens the writer with the scheme of the endpoint), whose lines differ from
#    those without.
# 4. `record` of a larger input with a small agent buffer (the system property
#    com.devexperts.qd.impl.matrix.Agent.MaxBufferSize) and a tape slowed down after each batch (the test property
#    batchDelayMicros): all its records.
# 5. `connect -c stream -t` of the same input with the same agent buffer: fewer records than the input (the loss that
#    `record` avoids).
# 6. A binary `.gz` tape and a text tape with `compression=zip[level=1]`: exit 0, a gzip and a zip file, and `dump`
#    reads them back with the records of case 3; a binary tape with `time=long`: a time file of `<millis>:<position>`
#    lines, and `dump` reads the tape back with these records too. A csv tape: the warning about Message and
#    Configuration, and the record lines of `dump` into a csv tape of QD. A blob tape of Quote and a symbol of the
#    input (`record` with the pattern `*` and the wildcard: the writer skips the other records and symbols): `dump`
#    reads it back with the lines of case 3 of this record and symbol.
# 7. The explicit record Message into a text or a csv tape: exit 1, the message names it, no tape file; into a binary
#    tape: exit 0. The golden tape of QD with Message and Configuration (OBJECTS) through `record` into a binary tape:
#    `dump` reads back the record lines that it reads from the golden tape.
# 8. A tape in a missing directory: exit 1 with the message of the writer.
# 9. A wrong address: exit 1, an existing file of the tape keeps its content.
# 10. A second stop signal while the tool stops (a tape slowed down to 30 s a batch, so the first signal waits for the
#     batch): the process ends at once, with a non-zero exit code.
# 11. A tape that fails after a few batches (the test property failAfterBatches) with a socket source and no time limit:
#     exit 1 with the message, while the source still runs (no hang, no reconnection).
# 12. --stop-after with a socket source: exit 0 after the limit, records on the tape.
# 13. A stop signal (SIGINT; Ctrl+Break on Windows) with a socket source: exit 0, and the binary tape, read back by
#     `dump`, has as many records as the tool reports written.
# 14. The clone form: two peers, `record` tools themselves, take Trade of IBM,AAPL for 5 s and of AAPL,MSFT for 9 s from
#     the subscription address. The tape has Trade of these symbols only, each record once (the values of NetTest are
#     random: a doubled subscription would repeat the line before), a run without IBM at its end, after its peer has
#     gone; the peers get no data.

cmake_minimum_required(VERSION 3.19)

# The source of the cases 11 to 14, when the script runs itself with PRODUCER_ARGS: NetTest `p` with its stdout
# discarded, so that it never writes into the pipe to the tool, which exits first.
if (DEFINED PRODUCER_ARGS)
    execute_process(COMMAND "${NETTEST}" p ${PRODUCER_ARGS} RESULT_VARIABLE producer_result OUTPUT_QUIET
            ERROR_VARIABLE producer_errors TIMEOUT 60)

    if (NOT "${producer_result}" STREQUAL "0")
        message(FATAL_ERROR "p exited with ${producer_result}:\n${producer_errors}")
    endif ()

    return()
endif ()

# A peer of the case 14, when the script runs itself with PEER_ARGS: DxfgClient qds with the arguments, its output in
# the file PEER_LOG of WORK and its exit code in PEER_LOG.code.
if (DEFINED PEER_ARGS)
    execute_process(COMMAND "${CLIENT}" qds ${PEER_ARGS}
            WORKING_DIRECTORY "${WORK}"
            RESULT_VARIABLE peer_result
            OUTPUT_FILE "${WORK}/${PEER_LOG}"
            ERROR_FILE "${WORK}/${PEER_LOG}"
            TIMEOUT 60)
    file(WRITE "${WORK}/${PEER_LOG}.code" "${peer_result}")

    return()
endif ()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

# Runs DxfgClient qds with the arguments and sets code and output (stdout and stderr together) in the caller. The
# variable launcher of the caller, when set, is the command that runs it (QdsStopSignal and its arguments).
function(run_qds)
    execute_process(COMMAND ${launcher} "${CLIENT}" qds ${ARGN}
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

if (output MATCHES "leaves out")
    message(FATAL_ERROR "record into a binary tape left out records")
endif ()
run_qds(dump "file:${WORK}/record.qds[speed=max]" -t "readback.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the binary tape of record")
record_lines("${WORK}/readback.txt" readback_text)

if (NOT readback_text STREQUAL dump_text)
    message(FATAL_ERROR "the binary tape of record has other records than dump")
endif ()

# Another scheme of the endpoint: the times of quotes in milliseconds, the prices as ints.
foreach (property IN ITEMS dxscheme.bat=millis dxscheme.price=int)
    string(REGEX REPLACE "[^a-z]+" "-" suffix "${property}")
    run_qds(-D${property} record "${input}" "*" all -t "record-${suffix}.txt[${text_options}]")
    expect_code(0 "record with -D${property}")
    run_qds(-D${property} dump "${input}" -t "dump-${suffix}.txt[${text_options},saveAs=raw_data]")
    expect_code(0 "dump with -D${property}")
    record_lines("${WORK}/record-${suffix}.txt" record_scheme_text)
    record_lines("${WORK}/dump-${suffix}.txt" dump_scheme_text)

    if (NOT record_scheme_text STREQUAL dump_scheme_text)
        message(FATAL_ERROR "record and dump with -D${property} wrote different lines")
    endif ()

    if (record_scheme_text STREQUAL dump_text)
        message(FATAL_ERROR "record with -D${property} wrote the lines of the default scheme: the case is not red")
    endif ()
endforeach ()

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

# 6. Compressed tapes, a binary .gz one and a text one compressed by the option: dump reads the records of dump back.
run_qds(record "${input}" "*" all -t "record.qds.gz")
expect_code(0 "record into a .gz tape")
file(READ "${WORK}/record.qds.gz" gzip_magic LIMIT 2 HEX)

if (NOT gzip_magic STREQUAL "1f8b")
    message(FATAL_ERROR "record into .gz wrote no gzip file: ${gzip_magic}")
endif ()

run_qds(dump "file:${WORK}/record.qds.gz[speed=max]" -t "readback-gz.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the .gz tape of record")
record_lines("${WORK}/readback-gz.txt" readback_gz_text)

if (NOT readback_gz_text STREQUAL dump_text)
    message(FATAL_ERROR "the .gz tape of record has other records than dump")
endif ()

run_qds(record "${input}" "*" all -t "record-zip.txt[${text_options},compression=zip[level=1]]")
expect_code(0 "record into a zip tape")
file(READ "${WORK}/record-zip.txt" zip_magic LIMIT 4 HEX)

if (NOT zip_magic STREQUAL "504b0304")
    message(FATAL_ERROR "record with compression=zip wrote no zip file: ${zip_magic}")
endif ()

run_qds(dump "file:${WORK}/record-zip.txt[speed=max]" -t "readback-zip.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the zip tape of record")
record_lines("${WORK}/readback-zip.txt" readback_zip_text)

if (NOT readback_zip_text STREQUAL dump_text)
    message(FATAL_ERROR "the zip tape of record has other records than dump")
endif ()

# A binary tape with time=long and its time file: the lines <millis>:<position>, and dump reads the records back.
run_qds(record "${input}" "*" all -t "record-time.qds[time=long]")
expect_code(0 "record into a tape with time=long")

if (NOT EXISTS "${WORK}/record-time.time")
    message(FATAL_ERROR "record with time=long wrote no time file record-time.time")
endif ()

file(STRINGS "${WORK}/record-time.time" time_lines)
list(LENGTH time_lines time_line_count)
list(FILTER time_lines EXCLUDE REGEX "^[0-9]+:[0-9]+\r?$")

if (time_line_count EQUAL 0 OR time_lines)
    message(FATAL_ERROR "the time file of record has no lines or malformed ones: ${time_lines}")
endif ()

run_qds(dump "file:${WORK}/record-time.qds[speed=max]" -t "readback-time.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the tape with time=long of record")
record_lines("${WORK}/readback-time.txt" readback_time_text)

if (NOT readback_time_text STREQUAL dump_text)
    message(FATAL_ERROR "the tape with time=long of record has other records than dump")
endif ()

# A csv tape: the same lines as dump into a csv tape of QD (the description lines start with "#=").
run_qds(record "${input}" "*" all -t "record.csv[format=csv,time=none]")
expect_code(0 "record into a csv tape")
expect_output("leaves out[^\n]*Message" "record into a csv tape")
run_qds(dump "${input}" -t "dump.csv[format=csv,time=none,saveAs=raw_data]")
expect_code(0 "dump into a csv tape")
file(STRINGS "${WORK}/record.csv" record_csv REGEX "^[^#]")
file(STRINGS "${WORK}/dump.csv" dump_csv REGEX "^[^#]")
list(LENGTH record_csv record_csv_count)

if (record_csv_count EQUAL 0 OR NOT record_csv STREQUAL dump_csv)
    list(LENGTH dump_csv dump_csv_count)
    message(FATAL_ERROR "record and dump wrote different csv lines (${record_csv_count} and ${dump_csv_count})")
endif ()

# A blob tape of Quote and the symbol of the first quote of the input: dump reads back the quotes of that symbol.
set(first_quote "${dump_text}")
list(FILTER first_quote INCLUDE REGEX "^Quote\t")
list(GET first_quote 0 first_quote)
string(REGEX MATCH "^Quote\t([^\t]+)" ignored "${first_quote}")
set(blob_symbol "${CMAKE_MATCH_1}")
run_qds(record "${input}" "*" all -t "record-blob.qds[format=blob:Quote:${blob_symbol}]")
expect_code(0 "record into a blob tape")

if (output MATCHES "leaves out")
    message(FATAL_ERROR "record into a blob tape left out records")
endif ()

run_qds(dump "file:${WORK}/record-blob.qds[speed=max,format=blob:Quote:${blob_symbol}]"
        -t "readback-blob.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the blob tape of record")
record_lines("${WORK}/readback-blob.txt" readback_blob_text)
string(REPLACE "+" "\\+" blob_symbol_regex "${blob_symbol}")
set(expected_blob_text "${dump_text}")
list(FILTER expected_blob_text INCLUDE REGEX "^Quote\t${blob_symbol_regex}\t")
list(LENGTH expected_blob_text expected_blob_count)

if (expected_blob_count EQUAL 0 OR NOT readback_blob_text STREQUAL expected_blob_text)
    list(LENGTH readback_blob_text readback_blob_count)
    message(FATAL_ERROR "the blob tape of Quote ${blob_symbol} has ${readback_blob_count} other quotes than the "
            "${expected_blob_count} of dump")
endif ()

# 7. An explicit record that a text or a csv tape does not take, and the same record into a binary tape.
run_qds(record "${input}" Quote,Message all -t "message.txt[${text_options}]")
expect_code(1 "record of Message")
expect_output("does not support the record Message in a text or csv tape" "record of Message")
run_qds(record "${input}" Quote,Message all -t "message.csv[format=csv]")
expect_code(1 "record of Message into a csv tape")
expect_output("does not support the record Message in a text or csv tape" "record of Message into a csv tape")

if (EXISTS "${WORK}/message.csv")
    message(FATAL_ERROR "record of Message into a csv tape created the tape")
endif ()

if (EXISTS "${WORK}/message.txt")
    message(FATAL_ERROR "record of Message left the file message.txt")
endif ()

run_qds(record "${input}" Quote,Message all -t "message.qds")
expect_code(0 "record of Message into a binary tape")

# The records Message and Configuration with data, from the golden tape of QD (serialized objects, a long array, an
# empty one and the null object): the binary tape of record, read back by dump, has the record lines that dump reads
# from the golden tape (dump writes a serialized object into a text tape as its bytes in Base64).
if (NOT EXISTS "${OBJECTS}")
    message(FATAL_ERROR "no golden tape ${OBJECTS}: the Maven build writes it")
endif ()

run_qds(record "file:${OBJECTS}[speed=max]" "*" all -t "objects.qds")
expect_code(0 "record of the golden tape of Message and Configuration")
run_qds(dump "file:${OBJECTS}[speed=max]" -t "objects-expected.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the golden tape of Message and Configuration")
run_qds(dump "file:${WORK}/objects.qds[speed=max]" -t "objects-readback.txt[${text_options},saveAs=raw_data]")
expect_code(0 "dump of the tape of Message and Configuration of record")
record_lines("${WORK}/objects-expected.txt" objects_expected)
record_lines("${WORK}/objects-readback.txt" objects_readback)
set(objects_with_data "${objects_expected}")
list(FILTER objects_with_data INCLUDE REGEX "^(Message|Configuration)\t.*<marshalled\\[[1-9]")
list(LENGTH objects_with_data objects_with_data_count)

if (objects_with_data_count LESS 3)
    message(FATAL_ERROR "the dump of the golden tape has ${objects_with_data_count} records with a serialized object "
            "(<marshalled[N]> with N > 0), expected 3 or more: the golden spec or the text format of dump in QD changed")
endif ()

if (NOT objects_readback STREQUAL objects_expected)
    message(FATAL_ERROR "the binary tape of record has other Message and Configuration records than the golden tape:\n"
            "${objects_readback}\nexpected:\n${objects_expected}")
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

# 10. A second stop signal ends the process while the first one waits for a slow batch (30 s); the clean stop would
# take until the batch ends.
if (DEFINED STOP_SIGNAL AND NOT STOP_SIGNAL STREQUAL "")
    set(launcher "${STOP_SIGNAL}" term 3000 2 1000 60000)
    run_qds(-Ddxfg.sdk.qds.record.test.batchDelayMicros=30000000 record "${large_input}" "*" all -c stream
            -t "drain.txt[${text_options}]")
    unset(launcher)
    expect_output("Stopping: SIG" "a second stop signal")

    if (code STREQUAL "0" OR code STREQUAL "124" OR code STREQUAL "125")
        message(FATAL_ERROR "a second stop signal: exit code ${code}, expected the end by the signal")
    endif ()

    if (NOT output MATCHES "ended ([0-9]+) ms after the first signal" OR CMAKE_MATCH_1 GREATER 10000)
        message(FATAL_ERROR "a second stop signal did not end the process at once")
    endif ()
else ()
    message("No QdsStopSignal: the cases with stop signals are skipped")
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
            COMMAND ${launcher} "${CLIENT}" qds ${ARGN}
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

# 11. The tape fails in the middle of the run: the tool ends with 1, it does not reconnect or wait for the source.
run_against_source(12s -Ddxfg.sdk.qds.record.test.failAfterBatches=3 record "${source}" Trade "${symbols}"
        -t "failing.txt[${text_options}]")
expect_code(1 "record into a failing tape")
expect_output("The tape failed" "record into a failing tape")

# 12. --stop-after ends a run against a socket source.
math(EXPR port "${port} + 1")
set(source "127.0.0.1:${port}[reconnectDelay=200]")
run_against_source(12s record "${source}" Trade "${symbols}" --stop-after 3s -t "limited.txt[${text_options}]")
expect_code(0 "record with --stop-after")
record_lines("${WORK}/limited.txt" limited_text)
list(LENGTH limited_text limited_written)

if (NOT limited_written GREATER 0)
    message(FATAL_ERROR "record with --stop-after wrote no record")
endif ()

# 13. A stop signal ends a run against a socket source cleanly: every record that the tool reports is on the tape.
if (DEFINED STOP_SIGNAL AND NOT STOP_SIGNAL STREQUAL "")
    math(EXPR port "${port} + 1")
    set(source "127.0.0.1:${port}[reconnectDelay=200]")
    set(launcher "${STOP_SIGNAL}" int 5000 1 0 60000)
    run_against_source(12s record "${source}" Trade "${symbols}" -t "stopped.qds")
    unset(launcher)
    expect_code(0 "record stopped by a signal")
    expect_output("Stopping: SIG" "record stopped by a signal")

    if (NOT output MATCHES "Records written: ([0-9]+) to")
        message(FATAL_ERROR "record stopped by a signal does not report the records written")
    endif ()

    set(reported ${CMAKE_MATCH_1})
    run_qds(dump "file:${WORK}/stopped.qds[speed=max]" -t "stopped.txt[${text_options},saveAs=raw_data]")
    expect_code(0 "dump of the tape of a stopped record")
    record_lines("${WORK}/stopped.txt" stopped_text)
    list(LENGTH stopped_text stopped_written)

    if (NOT stopped_written EQUAL reported OR NOT reported GREATER 0)
        message(FATAL_ERROR "record stopped by a signal reported ${reported} records, the tape has ${stopped_written}")
    endif ()
endif ()

# 14. The clone form: the source, two peers and the tool run together (a pipeline whose stdout nobody reads but the
# test: the producer and the peers write into files).
math(EXPR port "${port} + 1")
math(EXPR subscription_port "${port} + 1")
set(source "127.0.0.1:${port}[reconnectDelay=200]")
set(peer_address "127.0.0.1:${subscription_port}[reconnectDelay=200]")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DNETTEST=${NETTEST}"
        "-DPRODUCER_ARGS=:${port};-S;5@${SYMBOLS};-r;*/5k;--duration;16s"
        -P "${CMAKE_CURRENT_LIST_FILE}"
        COMMAND "${CMAKE_COMMAND}" "-DCLIENT=${CLIENT}" "-DWORK=${WORK}" "-DPEER_LOG=peer-a.log"
        "-DPEER_ARGS=record;${peer_address};Trade;IBM,AAPL;--stop-after;5s;-t;peer-a.txt[${text_options}]"
        -P "${CMAKE_CURRENT_LIST_FILE}"
        COMMAND "${CMAKE_COMMAND}" "-DCLIENT=${CLIENT}" "-DWORK=${WORK}" "-DPEER_LOG=peer-b.log"
        "-DPEER_ARGS=record;${peer_address};Trade;AAPL,MSFT;--stop-after;9s;-t;peer-b.txt[${text_options}]"
        -P "${CMAKE_CURRENT_LIST_FILE}"
        COMMAND "${CLIENT}" qds record "${source}" ":${subscription_port}" --stop-after 12s
        -t "clone.txt[${text_options}]"
        WORKING_DIRECTORY "${WORK}"
        RESULTS_VARIABLE codes
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output
        TIMEOUT 90)
message("record in the clone form with two peers\nexit codes ${codes}\noutput:\n${output}")
list(GET codes 3 code)
expect_code(0 "record in the clone form")
expect_output("Using subscription address" "record in the clone form")

foreach (peer IN ITEMS a b)
    file(READ "${WORK}/peer-${peer}.log.code" peer_code)
    file(READ "${WORK}/peer-${peer}.log" peer_output)
    message("peer ${peer}: exit code ${peer_code}\n${peer_output}")

    if (NOT peer_code STREQUAL "0" OR NOT peer_output MATCHES "Records written: 0 to")
        message(FATAL_ERROR "the peer ${peer} of the clone form failed or got data")
    endif ()
endforeach ()

record_lines("${WORK}/clone.txt" clone_text)
list(LENGTH clone_text clone_written)
set(others "${clone_text}")
list(FILTER others EXCLUDE REGEX "^Trade\t(IBM|AAPL|MSFT)\t")

if (NOT others STREQUAL "")
    list(GET others 0 other)
    message(FATAL_ERROR "the clone form wrote a record that no peer subscribed to: ${other}")
endif ()

foreach (symbol IN ITEMS IBM AAPL MSFT)
    set(lines "${clone_text}")
    list(FILTER lines INCLUDE REGEX "^Trade\t${symbol}\t")
    list(LENGTH lines count)

    if (count EQUAL 0)
        message(FATAL_ERROR "the clone form wrote no Trade of ${symbol}")
    endif ()

    # Two peers of one symbol (AAPL) must not double its records. The ticker contract may deliver a current value
    # again, so a rare repeat is not an error; a doubled subscription would repeat nearly every line.
    set(previous "")
    set(repeats 0)

    foreach (line IN LISTS lines)
        if (line STREQUAL previous)
            math(EXPR repeats "${repeats} + 1")
        endif ()

        set(previous "${line}")
    endforeach ()

    message("the clone form wrote ${count} Trade of ${symbol}, ${repeats} of them repeat the line before")
    math(EXPR repeats_limit "${count} / 20")

    if (repeats GREATER repeats_limit)
        message(FATAL_ERROR "the clone form wrote the records of ${symbol} twice (${repeats} repeats of ${count})")
    endif ()
endforeach ()

# After the peer of IBM has gone (5 s), the other peer keeps AAPL and MSFT for 4 s more: the tape ends with a run of
# them without IBM (about a quarter of that time is enough to tell).
set(after_ibm 0)

foreach (line IN LISTS clone_text)
    if (line MATCHES "^Trade\tIBM\t")
        set(after_ibm 0)
    else ()
        math(EXPR after_ibm "${after_ibm} + 1")
    endif ()
endforeach ()

message("the clone form wrote ${clone_written} records, ${after_ibm} after the last IBM")

if (after_ibm LESS 100)
    message(FATAL_ERROR "the clone form wrote IBM until its end (${after_ibm} records after the last one), after the "
            "peer of IBM had gone")
endif ()