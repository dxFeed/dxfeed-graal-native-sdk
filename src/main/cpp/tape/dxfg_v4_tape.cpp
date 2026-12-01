// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The C API of the tape writer (dxfg_v4_tape.h). The functions are exported by the library next to the entry points of
// the native image: on Windows by __declspec(dllexport) (the image link takes the whole archive, see
// BuildTapeWriter.java), on Linux and macOS by the export list of native-image, to which the compiler wrapper of the
// build adds them. All the functions live in this file, so one object brings them all.

#include "dxfg_v4_tape.h"

#include "scheme.hpp"
#include "writer.hpp"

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
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_open")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_close")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_release")
#    pragma comment(linker, "/EXPORT:dxfg_v4_tape_writer_get_error")
#else
#    define DXFG_TAPE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {

using dxfg::tape::Error;
using dxfg::tape::Writer;
namespace scheme = dxfg::tape::scheme;

// The writer does not write records yet (see dxfg_v4_tape_is_available()).
constexpr int32_t AVAILABLE = 0;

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
