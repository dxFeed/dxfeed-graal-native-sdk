// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

/**
 * @file
 * @brief The QD tape writer: QD tapes written by native code without an isolate (see the group @ref V4_Tape).
 * Experimental.
 */

#ifndef DXFG_V4_TAPE_H
#define DXFG_V4_TAPE_H

#include "dxfg_v4_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @defgroup V4_Tape Tape writer (v4, experimental)
 *  @brief QD tapes written by native code, without an isolate and without the QD pipeline.
 *
 *  The writer is C++ code inside the library: its functions take no `graal_isolatethread_t`, need no isolate and run
 *  no Java code, so a call costs a few nanoseconds. It writes the tapes of the default dxFeed scheme of the QD version
 *  of the library (dxfg_v4_tape_get_qd_version()), whose records and fields the scheme functions list
 *  (dxfg_v4_tape_get_record_count() and the next ones).
 *
 *  A writer is opened with the address of a tape (dxfg_v4_tape_writer_open()), closed
 *  (dxfg_v4_tape_writer_close()) and released (dxfg_v4_tape_writer_release()). It writes a record at a time:
 *  dxfg_v4_tape_writer_begin_record() opens a record, the `dxfg_v4_tape_writer_set_` functions set its fields (a field
 *  that is not set is 0, or null for a string), dxfg_v4_tape_writer_end_record() writes it, and
 *  dxfg_v4_tape_writer_end_batch() ends a batch of records. The bytes of a binary tape are those that QD writes for the
 *  same records and batches (the `FileWriterImpl` of QD with a `tape:` address and the same options). The records and
 *  fields are found by name with dxfg_v4_tape_find_record() and dxfg_v4_tape_writer_find_field().
 *
 *  The binary format writes records in this release; the text format and a call that writes a batch of records at once
 *  come in a later one. Until then dxfg_v4_tape_is_available() returns 0.
 *
 *  The order of the calls:
 *
 *  | Call                      | No record open   | A record open                       | After an I/O error | Closed |
 *  |---------------------------|------------------|-------------------------------------|--------------------|--------|
 *  | begin record              | ok               | error; the record fails at its end  | error              | error  |
 *  | set a field               | error            | ok, or error: the record fails      | error              | error  |
 *  | end record                | error            | ok, or the error of the record      | error              | error  |
 *  | end batch                 | ok               | error; the record fails at its end  | error              | error  |
 *  | close                     | ok               | #DXFG_V4_TAPE_RECORD_DISCARDED       | the I/O error      | no-op  |
 *
 *  A record fails at its end when one of the calls inside it failed: dxfg_v4_tape_writer_end_record() then returns the
 *  first of those errors, the record is not written, and the writer goes on with the next record.
 *
 *  The writer writes the file on a thread of its own, through two buffers: the calls fill one while the thread writes
 *  the other, and a call waits only when both are full. The bytes reach the file when a buffer is full, at the end of
 *  a batch when some time has passed since the last write, and at the close. An error of the file is sticky: the next
 *  call and the close return it.
 *
 *  Each function returns #DXFG_EXECUTE_SUCCESSFULLY (0) on success, #DXFG_EXECUTE_FAIL (-1) on error, or a documented
 *  positive code for an outcome that is not an error. The error of a function of a writer is kept by the writer:
 *  dxfg_v4_tape_writer_get_error() returns its code (the `DXFG_V4_TAPE_ERROR_` macros) and its message. No C++
 *  exception leaves a function.
 *
 *  One thread at a time uses a writer; different writers are independent. The scheme functions can be called from any
 *  thread, and the strings they return stay valid while the library is loaded. Close every writer before the library
 *  is unloaded.
 *
 *  All the functions and types of the group are experimental (see @ref V4_Conventions).
 *  @{
 */

/**
 * @brief No error.
 * @experimental
 * @since 3.20.0
 */
#define DXFG_V4_TAPE_ERROR_NONE 0

/**
 * @brief An argument of the function is wrong: a NULL pointer, an index out of range, a malformed address or an
 * option or a value that the writer does not support.
 * @experimental
 * @since 3.20.0
 */
#define DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT 1

/**
 * @brief The function cannot be called in the current state of the writer, e.g. after dxfg_v4_tape_writer_close().
 * @experimental
 * @since 3.20.0
 */
#define DXFG_V4_TAPE_ERROR_INVALID_STATE 2

/**
 * @brief The file of the tape cannot be created or written; the message has the error of the system.
 * @experimental
 * @since 3.20.0
 */
#define DXFG_V4_TAPE_ERROR_IO 3

/**
 * @brief The memory of the writer cannot be allocated.
 * @experimental
 * @since 3.20.0
 */
#define DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY 4

/**
 * @brief The result of dxfg_v4_tape_writer_close() when a record was open: the record is not written, the rest of the
 * tape is.
 * @experimental
 * @since 3.20.0
 */
#define DXFG_V4_TAPE_RECORD_DISCARDED 1

/**
 * @brief The handle of a tape writer (dxfg_v4_tape_writer_open()), released with dxfg_v4_tape_writer_release().
 * @experimental
 * @since 3.20.0
 */
typedef struct dxfg_v4_tape_writer_t dxfg_v4_tape_writer_t;

/**
 * @brief Tells whether the writer of this library is complete.
 *
 * It returns 0 in this release: the writer writes binary tapes a record at a time, while the text format and the call
 * that writes a batch of records at once come in a later release.
 *
 * @param[out] available 1 when the writer is complete, else 0. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `available` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_is_available(DXFG_OUT int32_t *available);

/**
 * @brief Returns the version of QD whose default dxFeed scheme the writer writes, as QD writes it into the header of
 * a tape, e.g. `QDS-3.358`.
 *
 * @param[out] version The version, a NUL-terminated string of the library: it is not released and stays valid while
 * the library is loaded. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `version` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_get_qd_version(DXFG_OUT const char **version);

/**
 * @brief Returns the number of the records that the writer writes: the records of the default dxFeed scheme, except
 * those with a field of a serial type that the writer does not support (`Message` and `Configuration`, whose fields
 * are serialized Java objects).
 *
 * The records are numbered from 0 to the number minus 1, in the order of the scheme.
 *
 * @param[out] count The number of the records. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `count` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_get_record_count(DXFG_OUT int32_t *count);

/**
 * @brief Returns the name of a record, e.g. `Quote`, `Quote&Q` or `Trade.1min`.
 *
 * @param[in] record The number of the record, from 0 to dxfg_v4_tape_get_record_count() minus 1.
 * @param[out] name The name, a NUL-terminated string of the library: it is not released and stays valid while the
 * library is loaded. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `record` is out of range or `name`
 * is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_get_record_name(int32_t record, DXFG_OUT const char **name);

/**
 * @brief Returns the number of the fields of a record that a tape carries: the fields of the scheme in their order,
 * without the second halves of the 64-bit fields (the `VOID` fields of QD).
 *
 * @param[in] record The number of the record, from 0 to dxfg_v4_tape_get_record_count() minus 1.
 * @param[out] count The number of the fields. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `record` is out of range or
 * `count` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_get_field_count(int32_t record, DXFG_OUT int32_t *count);

/**
 * @brief Returns the name of a field of a record, the one of the header of a text tape, e.g. `BidPrice`.
 *
 * @param[in] record The number of the record, from 0 to dxfg_v4_tape_get_record_count() minus 1.
 * @param[in] field The number of the field, from 0 to dxfg_v4_tape_get_field_count() minus 1.
 * @param[out] name The name, a NUL-terminated string of the library: it is not released and stays valid while the
 * library is loaded. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `record` or `field` is out of
 * range or `name` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_get_field_name(int32_t record, int32_t field, DXFG_OUT const char **name);

/**
 * @brief Returns the serial type of a field of a record: the identifier of the QD serial type
 * (`SerialFieldType.getId()`), e.g. 120 for `WIDE_DECIMAL` or 56 for `TIME_SECONDS`.
 *
 * @param[in] record The number of the record, from 0 to dxfg_v4_tape_get_record_count() minus 1.
 * @param[in] field The number of the field, from 0 to dxfg_v4_tape_get_field_count() minus 1.
 * @param[out] serialType The identifier of the serial type. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `record` or `field` is out of
 * range or `serialType` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_get_field_serial_type(int32_t record, int32_t field, DXFG_OUT int32_t *serialType);

/**
 * @brief Finds a record by its name.
 *
 * @param[in] name The name of the record, e.g. `Quote` or `Trade.1min`, a NUL-terminated string; must not be NULL.
 * @param[out] record The number of the record. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when the writer has no such record or
 * `name` or `record` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_find_record(const char *name, DXFG_OUT int32_t *record);

/**
 * @brief Opens a writer of a tape: creates or truncates its file.
 *
 * The address is the one of a QD tape: an optional `tape:` prefix, the name of the file (UTF-8) and its options in
 * square brackets, separated by commas or in several brackets, e.g. `tape:quotes.qds[format=text,time=none]`:
 *  - `format`: `binary` (the default) or `text` (it writes no records yet: dxfg_v4_tape_writer_begin_record() fails);
 *  - `time`: how the times of the records go into the tape: `message` (heartbeat messages, the default of the binary
 *    format), `none`, or `field` (the fields `EventTime` and `EventSequence` in front of the fields of each record,
 *    the default of the text format);
 *  - `saveAs`: `raw_data`;
 *  - `opt`: the options of the protocol, `hs` (the default: the event flags are written) or empty (they are not).
 *
 * Another option or another value is an error, and so is a file name that QD treats in its own way: a compressed one
 * (`.gz`, `.zip`) and one with the `~` marker of split tapes. The file is created now, so a wrong path fails here; no
 * byte is written before the first record.
 *
 * @param[in] address The address of the tape, a NUL-terminated UTF-8 string; must not be NULL.
 * @param[out] error The buffer for the message of an error of this call, or NULL. On error it gets the message,
 * truncated to the buffer and NUL-terminated; it is not changed on success.
 * @param[in] errorSize The size of the buffer `error` in bytes; 0 or less when `error` is NULL.
 * @param[out] writer The writer; release it with dxfg_v4_tape_writer_release(). It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error: a NULL `address` or
 * `writer`, a malformed address, an unsupported option or value, a file that cannot be created or no memory.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_open(const char *address, char *error, int32_t errorSize,
                                 DXFG_OUT dxfg_v4_tape_writer_t **writer);

/**
 * @brief Closes a writer: ends the batch, writes what it has not written yet and the end of the tape, waits for its
 * thread and closes the file.
 *
 * A record that is open is not written. A closed writer can only be asked for its error and released. A second call
 * does nothing and returns the result of the first one.
 *
 * @param[in] writer The writer; must not be NULL.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success, #DXFG_V4_TAPE_RECORD_DISCARDED (1) when a record was open, or
 * #DXFG_EXECUTE_FAIL (-1) on error: a NULL `writer` or an error of the file, now or before
 * (dxfg_v4_tape_writer_get_error() tells which).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_close(dxfg_v4_tape_writer_t *writer);

/**
 * @brief Releases a writer, closing it first when it is open (an error of that close is lost: call
 * dxfg_v4_tape_writer_close() before to get it). The handle is invalid after the call.
 *
 * @param[in] writer The writer, or NULL (then the function does nothing).
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_release(dxfg_v4_tape_writer_t *writer);

/**
 * @brief Returns the error of the last failed function of a writer: its code and its message. A function that
 * succeeds does not clear it; an error of the file stays until the writer is released.
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[out] message The buffer for the message, or NULL: it gets the message (an empty string without an error),
 * truncated to the buffer and NUL-terminated.
 * @param[in] messageSize The size of the buffer `message` in bytes; 0 or less when `message` is NULL.
 * @param[out] code The code of the error, one of the `DXFG_V4_TAPE_ERROR_` macros (#DXFG_V4_TAPE_ERROR_NONE without
 * an error). It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) when `writer` or `code` is NULL.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_get_error(dxfg_v4_tape_writer_t *writer, char *message, int32_t messageSize,
                                      DXFG_OUT int32_t *code);

/**
 * @brief Finds a field of a record by its name, as the setters of this writer number it.
 *
 * The fields of a writer are those of dxfg_v4_tape_get_field_name() in their order, except with `time=field`: then
 * `EventTime` (0, `TIME_SECONDS`) and `EventSequence` (1, `SEQUENCE`) come first and the other fields follow from 2.
 * They carry the time of the event; dxfg_v4_tape_writer_begin_record() sets them from its time.
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[in] record The number of the record, from 0 to dxfg_v4_tape_get_record_count() minus 1.
 * @param[in] name The name of the field, e.g. `BidPrice`, a NUL-terminated string; must not be NULL.
 * @param[out] field The number of the field for this writer. It is written on success only.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error
 * (#DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT): a NULL argument, a record out of range or no such field.
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_find_field(dxfg_v4_tape_writer_t *writer, int32_t record, const char *name,
                                       DXFG_OUT int32_t *field);

/**
 * @brief Opens a record: its fields start as 0 (null for the strings) until they are set.
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[in] record The number of the record, from 0 to dxfg_v4_tape_get_record_count() minus 1.
 * @param[in] symbol The symbol, UTF-8 of `symbolLength` bytes (no NUL needed); NULL with the length 0 is the empty
 * symbol. The bytes are copied.
 * @param[in] symbolLength The length of the symbol in bytes, 0 or more.
 * @param[in] eventFlags The event flags of QD (`EventFlag`, e.g. 0x02 for `REMOVE_EVENT`). As in QD, the flags that
 * the tape does not carry are dropped silently: all of them with an empty `opt`, all but 0x01, 0x02, 0x04, 0x08, 0x10
 * and 0x40 with `opt=hs`. A record with `REMOVE_EVENT` keeps only its time in the tape (and `EventTime` and
 * `EventSequence` with `time=field`), as in QD.
 * @param[in] timeMillis The time of the event in milliseconds since the epoch, 0 for none. With `time=message` the
 * heartbeats carry it, as QD writes them; until a record has a time, they carry the wall clock. With `time=field` it
 * sets the fields `EventTime` and `EventSequence`; when both stay 0, they get a time by QD's rule (the time of an
 * earlier record, or the wall clock).
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error: a NULL `writer`, a record out
 * of range, a negative length, a NULL symbol with a length, a symbol that is not valid UTF-8
 * (#DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT), a record already open (#DXFG_V4_TAPE_ERROR_INVALID_STATE: that record then
 * fails at its end), the text format or a closed writer (#DXFG_V4_TAPE_ERROR_INVALID_STATE), an error of the file
 * (#DXFG_V4_TAPE_ERROR_IO) or no memory (#DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_begin_record(dxfg_v4_tape_writer_t *writer, int32_t record, const char *symbol,
                                         int32_t symbolLength, int32_t eventFlags, int64_t timeMillis);

/**
 * @brief Sets a field of the open record from an int: a field of the serial types `COMPACT_INT`, `DECIMAL`,
 * `TIME_SECONDS`, `SEQUENCE`, `DATE` and `SHORT_STRING` (its code, as `ShortString.encode` of QD makes it), or a
 * `UTF_CHAR` field (a code point from 0 to 0x10FFFF).
 *
 * The value is written as it is: the writer does not convert between the serial types.
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[in] field The number of the field for this writer (dxfg_v4_tape_writer_find_field()).
 * @param[in] value The value.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error: a NULL `writer`, no record
 * open or a closed writer (#DXFG_V4_TAPE_ERROR_INVALID_STATE), a field out of range, a field of another serial type or
 * a value out of range (#DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT: the record then fails at its end), or an error of the
 * file (#DXFG_V4_TAPE_ERROR_IO).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_set_int(dxfg_v4_tape_writer_t *writer, int32_t field, int32_t value);

/**
 * @brief Sets a field of the open record from a long: a field of the serial types `LONG`, `TIME_MILLIS` and
 * `WIDE_DECIMAL` (its raw value, as dxfg_v4_tape_writer_set_wide_decimal()).
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[in] field The number of the field for this writer (dxfg_v4_tape_writer_find_field()).
 * @param[in] value The value.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error, as
 * dxfg_v4_tape_writer_set_int().
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_set_long(dxfg_v4_tape_writer_t *writer, int32_t field, int64_t value);

/**
 * @brief Sets a `WIDE_DECIMAL` field of the open record (e.g. `BidPrice`) from its raw value, the `long` of the
 * `WideDecimal` class of QD.
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[in] field The number of the field for this writer (dxfg_v4_tape_writer_find_field()).
 * @param[in] raw The raw value of the WideDecimal.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error, as
 * dxfg_v4_tape_writer_set_int().
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_set_wide_decimal(dxfg_v4_tape_writer_t *writer, int32_t field, int64_t raw);

/**
 * @brief Sets a field of the open record from a UTF-8 string: a `UTF_CHAR_ARRAY` field (any string), a `UTF_CHAR`
 * field (one char, or the empty string for 0) or a `SHORT_STRING` field (up to 4 chars from U+0000 to U+00FF; the
 * U+0000 chars are skipped, as `ShortString.encode` of QD does).
 *
 * @param[in] writer The writer; must not be NULL.
 * @param[in] field The number of the field for this writer (dxfg_v4_tape_writer_find_field()).
 * @param[in] value The string, UTF-8 of `length` bytes (no NUL needed), copied by the call. NULL with the length 0 is
 * the null string of QD for a `UTF_CHAR_ARRAY` field (its value when it is not set) and the empty string for the
 * others; a non-NULL `value` with the length 0 is the empty string.
 * @param[in] length The length of the string in bytes, 0 or more.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error, as
 * dxfg_v4_tape_writer_set_int(), and also a negative length, a NULL `value` with a length or a string that is not
 * valid UTF-8 (#DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT) and no memory (#DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_set_string(dxfg_v4_tape_writer_t *writer, int32_t field, const char *value,
                                       int32_t length);

/**
 * @brief Ends the open record and writes it into the tape, or, when a call inside it failed, drops it and returns the
 * first of those errors. Either way no record is open after the call.
 *
 * @param[in] writer The writer; must not be NULL.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error: a NULL `writer`, no record
 * open or a closed writer (#DXFG_V4_TAPE_ERROR_INVALID_STATE), the error of a call inside the record, an error of the
 * file (#DXFG_V4_TAPE_ERROR_IO) or no memory (#DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_end_record(dxfg_v4_tape_writer_t *writer);

/**
 * @brief Ends a batch of records: the end of one `visitData` of QD. QD's heartbeats and messages follow the batches,
 * so the same records in the same batches make the same tape.
 *
 * A batch also ends by itself before a record once a message of the tape has 8000 bytes, as in QD. A batch without
 * records writes nothing.
 *
 * @param[in] writer The writer; must not be NULL.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error: a NULL `writer`, a record
 * open (#DXFG_V4_TAPE_ERROR_INVALID_STATE: that record then fails at its end), a closed writer
 * (#DXFG_V4_TAPE_ERROR_INVALID_STATE) or an error of the file (#DXFG_V4_TAPE_ERROR_IO).
 * @experimental
 * @since 3.20.0
 */
DXFG_EXPERIMENTAL
int32_t dxfg_v4_tape_writer_end_batch(dxfg_v4_tape_writer_t *writer);

/** @} */

#ifdef __cplusplus
}
#endif

#endif // DXFG_V4_TAPE_H
