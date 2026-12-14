// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The C API of the tape writer (dxfg_v4_tape.h). The functions are exported by the library next to the entry points of
// the native image: on Windows by __declspec(dllexport) (the image link takes the whole archive, see
// BuildTapeWriter.java), on Linux and macOS by the export list of native-image, to which the compiler wrapper of the
// build adds them. All the functions live in this file, so one object brings them all.

#include "dxfg_v4_tape.h"

#include "scheme.hpp"
#include "writer.hpp"

#include <cstring>

#ifdef _WIN32
// The header declares the functions without __declspec(dllexport), and MSVC rejects a definition that adds it, so the
// object asks the linker to export them. The static library of the SDK drops these directives (an application that
// links it exports nothing of the SDK).
#    define DXFG_TAPE_EXPORT extern "C"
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
using dxfg::tape::Writer;
namespace scheme = dxfg::tape::scheme;

// The library has the writer (dxfg_v4_tape_is_available(), the feature tape_writer of dxfg_v4_system.h).
constexpr int32_t AVAILABLE = 1;

Writer *toWriter(dxfg_v4_tape_writer_t *writer) {
    return reinterpret_cast<Writer *>(writer);
}

const scheme::Record *findRecord(int32_t record) {
    return record >= 0 && record < scheme::RECORD_COUNT ? &scheme::RECORDS[record] : nullptr;
}

const scheme::Field *findField(int32_t record, int32_t field) {
    const scheme::Record *found = findRecord(record);
    return found != nullptr && field >= 0 && field < found->fieldCount ? &found->fields[field] : nullptr;
}

} // namespace

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_is_available(int32_t *available) {
    if (available == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *available = AVAILABLE;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_qd_version(const char **version) {
    if (version == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *version = scheme::QD_VERSION;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_record_count(int32_t *count) {
    if (count == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *count = scheme::RECORD_COUNT;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_record_name(int32_t record, const char **name) {
    const scheme::Record *found = findRecord(record);

    if (found == nullptr || name == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *name = found->name;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_field_count(int32_t record, int32_t *count) {
    const scheme::Record *found = findRecord(record);

    if (found == nullptr || count == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *count = found->fieldCount;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_field_name(int32_t record, int32_t field, const char **name) {
    const scheme::Field *found = findField(record, field);

    if (found == nullptr || name == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *name = found->name;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_get_field_serial_type(int32_t record, int32_t field, int32_t *serialType) {
    const scheme::Field *found = findField(record, field);

    if (found == nullptr || serialType == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    *serialType = found->serialType;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_open(const char *address, char *error, int32_t errorSize,
                                                  dxfg_v4_tape_writer_t **writer) {
    Error failure;

    if (address == nullptr || writer == nullptr) {
        failure.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address and the writer must not be NULL");
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    Writer *opened = Writer::open(address, failure);

    if (opened == nullptr) {
        failure.copyMessage(error, errorSize);
        return DXFG_EXECUTE_FAIL;
    }

    *writer = reinterpret_cast<dxfg_v4_tape_writer_t *>(opened);
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_close(dxfg_v4_tape_writer_t *writer) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->close();
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_release(dxfg_v4_tape_writer_t *writer) {
    Writer::release(toWriter(writer));
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_get_error(dxfg_v4_tape_writer_t *writer, char *message,
                                                       int32_t messageSize, int32_t *code) {
    if (writer == nullptr || code == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    const Error &error = toWriter(writer)->error();
    error.copyMessage(message, messageSize);
    *code = error.code;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_find_record(const char *name, int32_t *record) {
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

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_find_field(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                        const char *name, int32_t *field) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->findField(record, name, field);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_find_fields(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                         const char *const *names, int32_t count, int32_t *fields) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->findFields(record, names, count, fields);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_get_field_serial_type(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                                   int32_t field, int32_t *serialType) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->fieldSerialType(record, field, serialType);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_begin_record(dxfg_v4_tape_writer_t *writer, int32_t record,
                                                          const char *symbol, int32_t symbolLength,
                                                          int32_t eventFlags, int64_t timeMillis) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->beginRecord(record, symbol, symbolLength, eventFlags, timeMillis);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_int(dxfg_v4_tape_writer_t *writer, int32_t field, int32_t value) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setInt(field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_long(dxfg_v4_tape_writer_t *writer, int32_t field, int64_t value) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setLong(field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_wide_decimal(dxfg_v4_tape_writer_t *writer, int32_t field,
                                                              int64_t raw) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setWideDecimal(field, raw);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_double(dxfg_v4_tape_writer_t *writer, int32_t field, double value) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setDouble(field, value);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_string(dxfg_v4_tape_writer_t *writer, int32_t field,
                                                        const char *value, int32_t length) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setString(field, value, length);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_set_bytes(dxfg_v4_tape_writer_t *writer, int32_t field,
                                                       const void *data, int32_t size) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->setBytes(field, data, size);
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_end_record(dxfg_v4_tape_writer_t *writer) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->endRecord();
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_end_batch(dxfg_v4_tape_writer_t *writer) {
    if (writer == nullptr) {
        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->endBatch();
}

DXFG_TAPE_EXPORT int32_t dxfg_v4_tape_writer_write_batch(dxfg_v4_tape_writer_t *writer,
                                                         const dxfg_v4_tape_record_t *records, int32_t count,
                                                         int32_t *errors, int32_t *failedCount) {
    if (writer == nullptr) {
        // No writer to keep the error: each record gets it.
        for (int32_t i = 0; errors != nullptr && i < count; i++) {
            errors[i] = DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT;
        }

        if (failedCount != nullptr) {
            *failedCount = count > 0 ? count : 0;
        }

        return DXFG_EXECUTE_FAIL;
    }

    return toWriter(writer)->writeBatch(records, count, errors, failedCount);
}
