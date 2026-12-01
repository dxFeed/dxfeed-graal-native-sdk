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
 *  (dxfg_v4_tape_writer_close()) and released (dxfg_v4_tape_writer_release()). The functions that write the records
 *  come in a later release. Until then dxfg_v4_tape_is_available() returns 0 and a tape stays empty.
 *
 *  Each function returns #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error. The error of a
 *  function of a writer is kept by the writer: dxfg_v4_tape_writer_get_error() returns its code (the
 *  `DXFG_V4_TAPE_ERROR_` macros) and its message. No C++ exception leaves a function.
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
 * @brief The handle of a tape writer (dxfg_v4_tape_writer_open()), released with dxfg_v4_tape_writer_release().
 * @experimental
 * @since 3.20.0
 */
typedef struct dxfg_v4_tape_writer_t dxfg_v4_tape_writer_t;

/**
 * @brief Tells whether the writer of this library writes records.
 *
 * It returns 0 until the functions that write records are complete; the library still has the scheme functions and
 * the functions that open and close a writer.
 *
 * @param[out] available 1 when the writer writes records, else 0. It is written on success only.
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
 * @brief Returns the name of a record, e.g. `Quote`, `Quote&Q` or `Trade.1m`.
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
 * @brief Opens a writer of a tape: creates or truncates its file.
 *
 * The address is the one of a QD tape: an optional `tape:` prefix, the name of the file (UTF-8) and its options in
 * square brackets, separated by commas or in several brackets, e.g. `tape:quotes.qds[format=text,time=none]`:
 *  - `format`: `binary` (the default) or `text`;
 *  - `time`: `message`, `none` or `field`;
 *  - `saveAs`: `raw_data`;
 *  - `opt`: the options of the protocol, e.g. `hs`.
 *
 * Another option or another value is an error. The file is created now, so a wrong path fails here; no byte is
 * written before the first record.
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
 * @brief Closes a writer: writes what it has not written yet and closes the file of the tape.
 *
 * A closed writer can only be asked for its error and released. A second call does nothing and returns the result
 * of the first one.
 *
 * @param[in] writer The writer; must not be NULL.
 * @return #DXFG_EXECUTE_SUCCESSFULLY (0) on success or #DXFG_EXECUTE_FAIL (-1) on error: a NULL `writer` or an error
 * of the file (dxfg_v4_tape_writer_get_error() tells which).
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

/** @} */

#ifdef __cplusplus
}
#endif

#endif // DXFG_V4_TAPE_H
