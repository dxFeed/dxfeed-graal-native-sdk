// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The C API of the QTP writer (dxfg_v4_qtp_writer.h) and the deprecated one of the tape writer (dxfg_v4_tape.h), which
// forwards to it. The functions are exported by the library next to the entry points of the native image: on Windows by __declspec(dllexport) (the image link takes the whole archive, see
// BuildTapeWriter.java), on Linux and macOS by the export list of native-image, to which the compiler wrapper of the
// build adds them. All the functions live in this file, so one object brings them all.

#include "dxfg_v4_qtp_writer.h"
#include "dxfg_v4_tape.h"

#include "scheme.hpp"
#include "writer.hpp"

#include <cstddef>
#include <cstring>

#ifdef _WIN32
// The header declares the functions without __declspec(dllexport), and MSVC rejects a definition that adds it, so the
// object asks the linker to export them. The static library of the SDK drops these directives (an application that
// links it exports nothing of the SDK).
#    define DXFG_TAPE_EXPORT extern "C"
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_is_available")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_get_qd_version")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_get_record_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_get_record_name")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_get_field_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_get_field_name")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_get_field_serial_type")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_find_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_scheme_new")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_scheme_add_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_scheme_add_field")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_scheme_release")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_open")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_open_with_scheme")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_close")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_release")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_error")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_record_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_record_name")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_find_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_field_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_field_name")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_find_field")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_find_fields")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_field_serial_type")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_begin_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_set_int")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_set_long")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_set_wide_decimal")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_set_double")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_set_string")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_set_bytes")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_end_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_end_batch")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_write_batch")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_part_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_part_status")
#    pragma comment(linker, "/EXPORT:dxfg_v4_qtp_writer_get_part_error")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_is_available")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_get_qd_version")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_get_record_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_get_record_name")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_get_field_count")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_get_field_name")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_get_field_serial_type")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_find_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_open")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_close")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_release")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_get_error")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_find_field")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_find_fields")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_get_field_serial_type")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_begin_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_set_int")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_set_long")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_set_wide_decimal")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_set_double")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_set_string")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_set_bytes")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_end_record")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_end_batch")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_write_batch")
#else
#    define DXFG_TAPE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

using dxfg::tape::Error;
using dxfg::tape::SchemeBuilder;
using dxfg::tape::Writer;
namespace scheme = dxfg::tape::scheme;

// The tape group is the QTP one under other names: the same codes and the same layouts.
static_assert(DXFG_V4_TAPE_ERROR_NONE == DXFG_V4_QTP_ERROR_NONE &&
                  DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT == DXFG_V4_QTP_ERROR_INVALID_ARGUMENT &&
                  DXFG_V4_TAPE_ERROR_INVALID_STATE == DXFG_V4_QTP_ERROR_INVALID_STATE &&
                  DXFG_V4_TAPE_ERROR_IO == DXFG_V4_QTP_ERROR_IO &&
                  DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY == DXFG_V4_QTP_ERROR_OUT_OF_MEMORY &&
                  DXFG_V4_TAPE_RECORD_DISCARDED == DXFG_V4_QTP_RECORD_DISCARDED,
              "the codes of the tape group");
static_assert(sizeof(dxfg_v4_tape_value_t) == sizeof(dxfg_v4_qtp_value_t) &&
                  offsetof(dxfg_v4_tape_value_t, string) == offsetof(dxfg_v4_qtp_value_t, string),
              "the layout of dxfg_v4_tape_value_t");
static_assert(sizeof(dxfg_v4_tape_record_t) == sizeof(dxfg_v4_qtp_record_t) &&
                  offsetof(dxfg_v4_tape_record_t, record) == offsetof(dxfg_v4_qtp_record_t, record) &&
                  offsetof(dxfg_v4_tape_record_t, symbol) == offsetof(dxfg_v4_qtp_record_t, symbol) &&
                  offsetof(dxfg_v4_tape_record_t, symbol_length) == offsetof(dxfg_v4_qtp_record_t, symbol_length) &&
                  offsetof(dxfg_v4_tape_record_t, event_flags) == offsetof(dxfg_v4_qtp_record_t, event_flags) &&
                  offsetof(dxfg_v4_tape_record_t, time_millis) == offsetof(dxfg_v4_qtp_record_t, time_millis) &&
                  offsetof(dxfg_v4_tape_record_t, instrument_id) == offsetof(dxfg_v4_qtp_record_t, instrument_id) &&
                  offsetof(dxfg_v4_tape_record_t, flags) == offsetof(dxfg_v4_qtp_record_t, flags) &&
                  offsetof(dxfg_v4_tape_record_t, value_count) == offsetof(dxfg_v4_qtp_record_t, value_count) &&
                  offsetof(dxfg_v4_tape_record_t, values) == offsetof(dxfg_v4_qtp_record_t, values),
              "the layout of dxfg_v4_tape_record_t");

// The library has the writer (dxfg_v4_qtp_is_available(), the feature tape_writer of dxfg_v4_system.h).
constexpr int32_t AVAILABLE = 1;

Writer *toWriter(dxfg_v4_qtp_writer_t *writer) {
    return reinterpret_cast<Writer *>(writer);
}

SchemeBuilder *toBuilder(dxfg_v4_qtp_scheme_t *scheme) {
    return reinterpret_cast<SchemeBuilder *>(scheme);
}

// Opens a writer of the default scheme (scheme NULL) or of a scheme built at run time.
int32_t openWriter(const char *address, const SchemeBuilder *scheme, char *error, int32_t errorSize,
                   dxfg_v4_qtp_writer_t **writer) {
    Error failure;
    Writer *opened = Writer::open(address, failure, nullptr, scheme);

    if (opened == nullptr) {
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    *writer = reinterpret_cast<dxfg_v4_qtp_writer_t *>(opened);
    return DXFG_EXECUTE_SUCCESSFULLY;
}

dxfg_v4_qtp_writer_t *toQtp(dxfg_v4_tape_writer_t *writer) {
    return reinterpret_cast<dxfg_v4_qtp_writer_t *>(writer);
}

const scheme::Record *findRecord(int32_t record) {
    return record >= 0 && record < scheme::RECORD_COUNT ? &scheme::RECORDS[record] : nullptr;
}

const scheme::Field *findField(int32_t record, int32_t field) {
    const scheme::Record *found = findRecord(record);
    return found != nullptr && field >= 0 && field < found->fieldCount ? &found->fields[field] : nullptr;
}

} // namespace

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_is_available(int32_t *available) {
    if (available == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *available = AVAILABLE;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_get_qd_version(const char **version) {
    if (version == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *version = scheme::QD_VERSION;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_get_record_count(int32_t *count) {
    if (count == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *count = scheme::RECORD_COUNT;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_get_record_name(int32_t record, const char **name) {
    const scheme::Record *found = findRecord(record);

    if (found == nullptr || name == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *name = found->name;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_get_field_count(int32_t record, int32_t *count) {
    const scheme::Record *found = findRecord(record);

    if (found == nullptr || count == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *count = found->fieldCount;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_get_field_name(int32_t record, int32_t field, const char **name) {
    const scheme::Field *found = findField(record, field);

    if (found == nullptr || name == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *name = found->name;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_get_field_serial_type(int32_t record, int32_t field, int32_t *serialType) {
    const scheme::Field *found = findField(record, field);

    if (found == nullptr || serialType == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *serialType = found->serialType;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_find_record(const char *name, int32_t *record) {
    if (name == nullptr || record == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    for (int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, name) == 0) {
            *record = i;
            return DXFG_EXECUTE_SUCCESSFULLY;
        }
    }

    return DXFG_EXECUTE_FAIL;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_open(const char *address, char *error, int32_t errorSize,
                                                 dxfg_v4_qtp_writer_t **writer) {
    Error failure;

    if (address == nullptr || writer == nullptr) {
        failure.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The address and the writer must not be NULL");
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    return openWriter(address, nullptr, error, errorSize, writer);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_scheme_new(dxfg_v4_qtp_scheme_t **scheme) {
    if (scheme == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    SchemeBuilder *created = SchemeBuilder::create();

    if (created == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *scheme = reinterpret_cast<dxfg_v4_qtp_scheme_t *>(created);
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_scheme_add_record(dxfg_v4_qtp_scheme_t *scheme, const char *name, int32_t qdId,
                                                       int32_t hasTime, char *error, int32_t errorSize,
                                                       int32_t *record) {
    Error failure;

    if (scheme == nullptr || record == nullptr) {
        failure.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The scheme and the result must not be NULL");
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    if (!toBuilder(scheme)->addRecord(name, qdId, hasTime != 0, *record, failure)) {
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_scheme_add_field(dxfg_v4_qtp_scheme_t *scheme, int32_t record, const char *name,
                                                      int32_t serialType, char *error, int32_t errorSize) {
    Error failure;

    if (scheme == nullptr) {
        failure.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The scheme must not be NULL");
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    if (!toBuilder(scheme)->addField(record, name, serialType, failure)) {
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_scheme_release(dxfg_v4_qtp_scheme_t *scheme) {
    SchemeBuilder::release(toBuilder(scheme));
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_open_with_scheme(const char *address, const dxfg_v4_qtp_scheme_t *scheme,
                                                             char *error, int32_t errorSize,
                                                             dxfg_v4_qtp_writer_t **writer) {
    if (address == nullptr || scheme == nullptr || writer == nullptr) {
        Error failure;
        failure.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The address, the scheme and the writer must not be NULL");
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    return openWriter(address, reinterpret_cast<const SchemeBuilder *>(scheme), error, errorSize, writer);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_record_count(dxfg_v4_qtp_writer_t *writer, int32_t *count) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->getRecordCount(count);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_record_name(dxfg_v4_qtp_writer_t *writer, int32_t record,
                                                            const char **name) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->getRecordName(record, name);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_find_record(dxfg_v4_qtp_writer_t *writer, const char *name,
                                                        int32_t *record) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->findRecord(name, record);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_field_count(dxfg_v4_qtp_writer_t *writer, int32_t record,
                                                            int32_t *count) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->getFieldCount(record, count);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_field_name(dxfg_v4_qtp_writer_t *writer, int32_t record,
                                                           int32_t field, const char **name) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->getFieldName(record, field, name);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_close(dxfg_v4_qtp_writer_t *writer) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->close();
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_release(dxfg_v4_qtp_writer_t *writer) {
    Writer::release(toWriter(writer));
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_error(dxfg_v4_qtp_writer_t *writer, char *message, int32_t messageSize,
                                                      int32_t *code) {
    if (writer == nullptr || code == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    const Error &error = toWriter(writer)->error();
    error.copyMessage(message, messageSize);
    *code = error.code;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_find_field(dxfg_v4_qtp_writer_t *writer, int32_t record, const char *name,
                                                       int32_t *field) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->findField(record, name, field);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_find_fields(dxfg_v4_qtp_writer_t *writer, int32_t record,
                                                        const char *const *names, int32_t count, int32_t *fields) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->findFields(record, names, count, fields);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_field_serial_type(dxfg_v4_qtp_writer_t *writer, int32_t record,
                                                                  int32_t field, int32_t *serialType) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->fieldSerialType(record, field, serialType);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_begin_record(dxfg_v4_qtp_writer_t *writer, int32_t record,
                                                         const char *symbol, int32_t symbolLength, int32_t eventFlags,
                                                         int64_t timeMillis) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->beginRecord(record, symbol, symbolLength, eventFlags, timeMillis);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_set_int(dxfg_v4_qtp_writer_t *writer, int32_t field, int32_t value) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setInt(field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_set_long(dxfg_v4_qtp_writer_t *writer, int32_t field, int64_t value) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setLong(field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_set_wide_decimal(dxfg_v4_qtp_writer_t *writer, int32_t field, int64_t raw) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setWideDecimal(field, raw);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_set_double(dxfg_v4_qtp_writer_t *writer, int32_t field, double value) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setDouble(field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_set_string(dxfg_v4_qtp_writer_t *writer, int32_t field, const char *value,
                                                       int32_t length) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setString(field, value, length);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_set_bytes(dxfg_v4_qtp_writer_t *writer, int32_t field, const void *data,
                                                      int32_t size) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setBytes(field, data, size);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_end_record(dxfg_v4_qtp_writer_t *writer) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->endRecord();
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_end_batch(dxfg_v4_qtp_writer_t *writer) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->endBatch();
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_write_batch(dxfg_v4_qtp_writer_t *writer,
                                                        const dxfg_v4_qtp_record_t *records, int32_t count,
                                                        int32_t *errors, int32_t *failedCount) {
    if (writer == nullptr) {
        // No writer to keep the error: each record gets it.
        for (int32_t i = 0; errors != nullptr && i < count; i++) {
            errors[i] = DXFG_V4_QTP_ERROR_INVALID_ARGUMENT;
        }

        if (failedCount != nullptr) {
            *failedCount = count > 0 ? count : 0;
        }

        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->writeBatch(records, count, errors, failedCount);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_part_count(dxfg_v4_qtp_writer_t *writer, int32_t *count) {
    if (writer == nullptr || count == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *count = toWriter(writer)->partCount();
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_part_status(dxfg_v4_qtp_writer_t *writer, int32_t part,
                                                            dxfg_v4_qtp_part_status_t *status) {
    if (writer == nullptr || status == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    dxfg_v4_qtp_part_status_t found{};

    if (!toWriter(writer)->partStatus(part, found)) {
        return DXFG_EXECUTE_FAIL;
    }

    *status = found;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_qtp_writer_get_part_error(dxfg_v4_qtp_writer_t *writer, int32_t part, char *message,
                                                           int32_t messageSize) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    Error error;

    if (!toWriter(writer)->partError(part, error)) {
        return DXFG_EXECUTE_FAIL;
    }

    error.copyMessage(message, messageSize);
    return DXFG_EXECUTE_SUCCESSFULLY;
}

// The deprecated tape group: each function is its QTP one.

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_is_available(int32_t *available) {
    return dxfg_v4_qtp_is_available(available);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_qd_version(const char **version) {
    return dxfg_v4_qtp_get_qd_version(version);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_record_count(int32_t *count) {
    return dxfg_v4_qtp_get_record_count(count);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_record_name(int32_t record, const char **name) {
    return dxfg_v4_qtp_get_record_name(record, name);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_field_count(int32_t record, int32_t *count) {
    return dxfg_v4_qtp_get_field_count(record, count);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_field_name(int32_t record, int32_t field, const char **name) {
    return dxfg_v4_qtp_get_field_name(record, field, name);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_field_serial_type(int32_t record, int32_t field, int32_t *serialType) {
    return dxfg_v4_qtp_get_field_serial_type(record, field, serialType);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_find_record(const char *name, int32_t *record) {
    return dxfg_v4_qtp_find_record(name, record);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_open(const char *address, char *error, int32_t errorSize,
                                                  dxfg_v4_tape_writer_t **writer) {
    return dxfg_v4_qtp_writer_open(address, error, errorSize, reinterpret_cast<dxfg_v4_qtp_writer_t **>(writer));
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_close(dxfg_v4_tape_writer_t *writer) {
    return dxfg_v4_qtp_writer_close(toQtp(writer));
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_release(dxfg_v4_tape_writer_t *writer) {
    return dxfg_v4_qtp_writer_release(toQtp(writer));
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_get_error(dxfg_v4_tape_writer_t *writer, char *message,
                                                       int32_t messageSize, int32_t *code) {
    return dxfg_v4_qtp_writer_get_error(toQtp(writer), message, messageSize, code);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_find_field(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                        const char *name, int32_t *field) {
    return dxfg_v4_qtp_writer_find_field(toQtp(writer), record, name, field);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_find_fields(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                         const char *const *names, int32_t count, int32_t *fields) {
    return dxfg_v4_qtp_writer_find_fields(toQtp(writer), record, names, count, fields);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_get_field_serial_type(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                                   int32_t field, int32_t *serialType) {
    return dxfg_v4_qtp_writer_get_field_serial_type(toQtp(writer), record, field, serialType);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_begin_record(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                          const char *symbol, int32_t symbolLength,
                                                          int32_t eventFlags, int64_t timeMillis) {
    return dxfg_v4_qtp_writer_begin_record(toQtp(writer), record, symbol, symbolLength, eventFlags, timeMillis);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_int(dxfg_v4_tape_writer_t *writer, int32_t field, int32_t value) {
    return dxfg_v4_qtp_writer_set_int(toQtp(writer), field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_long(dxfg_v4_tape_writer_t *writer, int32_t field, int64_t value) {
    return dxfg_v4_qtp_writer_set_long(toQtp(writer), field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_wide_decimal(dxfg_v4_tape_writer_t *writer, int32_t field,
                                                              int64_t raw) {
    return dxfg_v4_qtp_writer_set_wide_decimal(toQtp(writer), field, raw);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_double(dxfg_v4_tape_writer_t *writer, int32_t field, double value) {
    return dxfg_v4_qtp_writer_set_double(toQtp(writer), field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_string(dxfg_v4_tape_writer_t *writer, int32_t field,
                                                        const char *value, int32_t length) {
    return dxfg_v4_qtp_writer_set_string(toQtp(writer), field, value, length);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_bytes(dxfg_v4_tape_writer_t *writer, int32_t field,
                                                       const void *data, int32_t size) {
    return dxfg_v4_qtp_writer_set_bytes(toQtp(writer), field, data, size);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_end_record(dxfg_v4_tape_writer_t *writer) {
    return dxfg_v4_qtp_writer_end_record(toQtp(writer));
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_end_batch(dxfg_v4_tape_writer_t *writer) {
    return dxfg_v4_qtp_writer_end_batch(toQtp(writer));
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_write_batch(dxfg_v4_tape_writer_t *writer,
                                                         const dxfg_v4_tape_record_t *records, int32_t count,
                                                         int32_t *errors, int32_t *failedCount) {
    return dxfg_v4_qtp_writer_write_batch(toQtp(writer), reinterpret_cast<const dxfg_v4_qtp_record_t *>(records),
                                          count, errors, failedCount);
}
