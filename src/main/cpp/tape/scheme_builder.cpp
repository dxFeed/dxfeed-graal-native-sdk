// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "scheme_builder.hpp"

#include "dxfg_v4_qtp_writer.h"
#include "qd_constants.hpp"

#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace dxfg::tape {
namespace {
// The tag of the placement form of operator new below.
struct InPlace {};
} // namespace
} // namespace dxfg::tape

// Constructs an object in memory from malloc, without <new> (see writer.cpp: with MSVC it names the C++ standard
// library as a default library of the object).
inline void *operator new(std::size_t, void *memory, dxfg::tape::InPlace) noexcept {
    return memory;
}

// The pair of the operator new above, never called (no exceptions); MSVC wants it (C4291).
[[maybe_unused]] inline void operator delete(void *, void *, dxfg::tape::InPlace) noexcept {
}

namespace dxfg::tape {

namespace {

// The prefix of the names of the event fields (BuiltinFields.EVENT_FIELDS_PREFIX of QD).
constexpr char EVENT_FIELDS_PREFIX[] = "Event";

// The longest name of a record or field that the builder takes, so that an error message can quote it whole.
constexpr std::size_t MAX_NAME_LENGTH = 256;

// The serial types that the writer writes (the ones of GenerateTapeScheme.java).
constexpr std::int32_t SUPPORTED_TYPES[] = {qd::UTF_CHAR, qd::COMPACT_INT,  qd::UTF_CHAR_ARRAY, qd::TIME_SECONDS,
                                            qd::SEQUENCE, qd::DATE,         qd::DECIMAL,        qd::SHORT_STRING,
                                            qd::WIDE_DECIMAL, qd::LONG,     qd::TIME_MILLIS,    qd::SERIAL_OBJECT};

bool isPrintableAscii(const char *text, std::size_t length) {
    for (std::size_t i = 0; i < length; i++) {
        const auto c = static_cast<unsigned char>(text[i]);

        if (c < 0x20 || c >= 0x7F) {
            return false;
        }
    }

    return true;
}

// The name of a record or field: printable ASCII of 1 to MAX_NAME_LENGTH chars; what describes it in error messages.
bool checkName(const char *name, const char *what, Error &error) {
    if (name == nullptr) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The name of the %s must not be NULL", what);
        return false;
    }

    const std::size_t length = std::strlen(name);

    if (length == 0 || length > MAX_NAME_LENGTH) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The name of the %s must have 1 to %d chars: %zu", what,
                  static_cast<int>(MAX_NAME_LENGTH), length);
        return false;
    }

    if (!isPrintableAscii(name, length)) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT,
                  "The name of the %s must be printable ASCII, as the writer writes it byte by byte", what);
        return false;
    }

    return true;
}

char *copyName(const char *name) {
    const std::size_t size = std::strlen(name) + 1;
    auto *copy = static_cast<char *>(std::malloc(size));

    if (copy != nullptr) {
        std::memcpy(copy, name, size);
    }

    return copy;
}

} // namespace

bool isSupportedSerialType(std::int32_t serialType) {
    for (const std::int32_t supported : SUPPORTED_TYPES) {
        if (supported == serialType) {
            return true;
        }
    }

    return false;
}

bool isObjectSerialType(std::int32_t serialType) {
    return serialType == qd::UTF_CHAR_ARRAY || serialType == qd::SERIAL_OBJECT;
}

// A record as it is added: its name and fields, each field name allocated with malloc.
struct SchemeBuilder::Entry {
    char *name;
    std::int32_t qdId;
    bool hasTime;
    scheme::Field *fields;
    std::int32_t fieldCount;
    std::int32_t fieldCapacity;
    // The int fields of QD so far (VOID ones included), the object fields so far.
    std::int32_t intCount;
    std::int32_t objectCount;
    // Whether the last int field is a 64-bit one, whose VOID second half comes next.
    bool tailDue;
};

SchemeBuilder *SchemeBuilder::create() {
    void *memory = std::malloc(sizeof(SchemeBuilder));
    return memory != nullptr ? new (memory, InPlace{}) SchemeBuilder() : nullptr;
}

void SchemeBuilder::release(SchemeBuilder *builder) {
    if (builder != nullptr) {
        // The qualified call: with "builder->~SchemeBuilder()" MSVC emits the deleting destructor, which needs
        // operator delete (see Writer::release).
        builder->SchemeBuilder::~SchemeBuilder();
        std::free(builder);
    }
}

SchemeBuilder::~SchemeBuilder() {
    for (std::int32_t r = 0; r < count_; r++) {
        for (std::int32_t f = 0; f < entries_[r].fieldCount; f++) {
            std::free(const_cast<char *>(entries_[r].fields[f].name));
        }

        std::free(entries_[r].fields);
        std::free(entries_[r].name);
    }

    std::free(entries_);
}

bool SchemeBuilder::addRecord(const char *name, std::int32_t qdId, bool hasTime, std::int32_t &record, Error &error) {
    if (!checkName(name, "record", error)) {
        return false;
    }

    if (qdId < 0) {
        // DefaultRecord: the id of a record is not negative.
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The id of the record %s is negative: %d", name, qdId);
        return false;
    }

    for (std::int32_t r = 0; r < count_; r++) {
        if (std::strcmp(entries_[r].name, name) == 0) {
            error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The scheme has the record %s already", name);
            return false;
        }

        if (entries_[r].qdId == qdId) {
            // DefaultScheme: a record has the id of its index, so two records never share one.
            error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The record %s has the id %d of the record %s", name, qdId,
                      entries_[r].name);
            return false;
        }
    }

    if (count_ == capacity_) {
        if (capacity_ > INT32_MAX / 2) {
            error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "Too many records in the scheme");
            return false;
        }

        const std::int32_t capacity = capacity_ == 0 ? 64 : capacity_ * 2;
        auto *grown = static_cast<Entry *>(std::realloc(entries_, static_cast<std::size_t>(capacity) * sizeof(Entry)));

        if (grown == nullptr) {
            error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for a record of the scheme");
            return false;
        }

        entries_ = grown;
        capacity_ = capacity;
    }

    char *copy = copyName(name);

    if (copy == nullptr) {
        error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for a record of the scheme");
        return false;
    }

    entries_[count_] = Entry{copy, qdId, hasTime, nullptr, 0, 0, 0, 0, false};
    record = count_++;
    return true;
}

bool SchemeBuilder::fieldNamed(const Entry &entry, const char *name) const {
    for (std::int32_t f = 0; f < entry.fieldCount; f++) {
        if (std::strcmp(entry.fields[f].name, name) == 0) {
            return true;
        }
    }

    return false;
}

bool SchemeBuilder::addField(std::int32_t record, const char *name, std::int32_t serialType, Error &error) {
    if (record < 0 || record >= count_) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The scheme has no record %d", record);
        return false;
    }

    Entry &entry = entries_[record];

    if (!checkName(name, "field", error)) {
        return false;
    }

    if (std::strcmp(name, qd::EVENT_SYMBOL) == 0) {
        // DefaultRecord.putFieldByName: the symbol of a record has this name.
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The field %s.%s takes the name of the symbol", entry.name,
                  name);
        return false;
    }

    const bool isVoid = serialType == qd::VOID;
    const bool object = isObjectSerialType(serialType);

    if (!object && entry.objectCount > 0) {
        // DataRecord: the int fields come first, and the tape has the fields in that order.
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT,
                  "The int field %s.%s follows an object field: give the int fields of a record first, as QD has them",
                  entry.name, name);
        return false;
    }

    if (entry.tailDue && !isVoid) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The field %s.%s follows the 64-bit field %s without its VOID "
                  "second half: give every int field of a record as QD has it, the VOID ones included", entry.name,
                  name, entry.fields[entry.fieldCount - 1].name);
        return false;
    }

    if (isVoid) {
        // A VOID int field (the second half of a 64-bit field, or a time field that the record does not have) takes
        // its index in the record of QD and has no bytes in a tape: the tape does not describe it.
        entry.intCount++;
        entry.tailDue = false;
        return true;
    }

    if (fieldNamed(entry, name)) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The record %s has the field %s already", entry.name, name);
        return false;
    }

    if (!isSupportedSerialType(serialType)) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT,
                  "The serial type %d (0x%X) of the field %s.%s is not one that the writer writes: VOID (0), "
                  "UTF_CHAR (2), COMPACT_INT (8), UTF_CHAR_ARRAY (10), DECIMAL (24), SHORT_STRING (40), "
                  "TIME_SECONDS (56), SEQUENCE (72), DATE (88), LONG (104), WIDE_DECIMAL (120), TIME_MILLIS (152) or "
                  "SERIAL_OBJECT (249)",
                  serialType, static_cast<unsigned>(serialType), entry.name, name);
        return false;
    }

    if (entry.fieldCount >= MAX_SCHEME_FIELDS) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The record %s has %d fields, the most that the writer takes",
                  entry.name, static_cast<int>(MAX_SCHEME_FIELDS));
        return false;
    }

    if (entry.fieldCount == entry.fieldCapacity) {
        const std::int32_t capacity = entry.fieldCapacity == 0 ? 16 : entry.fieldCapacity * 2;
        auto *grown = static_cast<scheme::Field *>(
            std::realloc(entry.fields, static_cast<std::size_t>(capacity) * sizeof(scheme::Field)));

        if (grown == nullptr) {
            error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for a field of the scheme");
            return false;
        }

        entry.fields = grown;
        entry.fieldCapacity = capacity;
    }

    char *copy = copyName(name);

    if (copy == nullptr) {
        error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for a field of the scheme");
        return false;
    }

    // The QD index: among the int fields, VOID ones included, or among the object fields.
    const std::int32_t qdIndex = object ? entry.objectCount : entry.intCount;

    if (object) {
        entry.objectCount++;
    } else {
        entry.intCount++;
        entry.tailDue = qd::isLongType(serialType);
    }

    entry.fields[entry.fieldCount++] = scheme::Field{copy, serialType, qdIndex, object};
    return true;
}

bool SchemeBuilder::freeze(FrozenScheme &frozen, Error &error) const {
    std::size_t fieldCount = 0;
    std::size_t nameBytes = 0;

    // count_ <= 0 rather than == 0: GCC 10 cannot see that count_ is never negative (-Walloc-size-larger-than).
    if (count_ <= 0) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The scheme has no records: a writer of it could write nothing");
        return false;
    }

    for (std::int32_t r = 0; r < count_; r++) {
        const Entry &entry = entries_[r];

        if (entry.tailDue) {
            error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT,
                      "The 64-bit field %s.%s has no VOID second half: give every int field of a record as QD has it, "
                      "the VOID ones included",
                      entry.name, entry.fields[entry.fieldCount - 1].name);
            return false;
        }

        // DefaultRecord: the time of a record is its first two int fields.
        if (entry.hasTime && entry.intCount < 2) {
            error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT,
                      "The record %s has time but %s: a record with time has at least two int fields, as in QD",
                      entry.name, entry.intCount == 0 ? "no int field" : "one int field");
            return false;
        }

        fieldCount += static_cast<std::size_t>(entry.fieldCount);
        nameBytes += std::strlen(entry.name) + 1;

        for (std::int32_t f = 0; f < entry.fieldCount; f++) {
            nameBytes += std::strlen(entry.fields[f].name) + 1;
        }
    }

    const std::size_t recordBytes = static_cast<std::size_t>(count_) * sizeof(scheme::Record);
    const std::size_t fieldBytes = fieldCount * sizeof(scheme::Field);
    void *block = std::malloc(recordBytes + fieldBytes + nameBytes);

    if (block == nullptr) {
        error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for the scheme of a writer");
        return false;
    }

    auto *records = static_cast<scheme::Record *>(block);
    auto *fields = reinterpret_cast<scheme::Field *>(static_cast<char *>(block) + recordBytes);
    char *names = static_cast<char *>(block) + recordBytes + fieldBytes;

    const auto copyInto = [&names](const char *name) {
        const std::size_t size = std::strlen(name) + 1;
        std::memcpy(names, name, size);
        const char *copy = names;
        names += size;
        return copy;
    };

    for (std::int32_t r = 0; r < count_; r++) {
        const Entry &entry = entries_[r];
        scheme::Field *recordFields = fields;
        std::int32_t eventFieldCount = 0;

        for (std::int32_t f = 0; f < entry.fieldCount; f++) {
            const scheme::Field &field = entry.fields[f];
            *fields++ = scheme::Field{copyInto(field.name), field.serialType, field.qdIndex, field.isObject};

            // BinaryRecordDesc.countEventFields: the leading fields named "Event...".
            if (eventFieldCount == f && std::strncmp(field.name, EVENT_FIELDS_PREFIX,
                                                     sizeof(EVENT_FIELDS_PREFIX) - 1) == 0) {
                eventFieldCount++;
            }
        }

        // A record of a scheme built at run time is never conflatable: a network part drops it under pressure.
        records[r] = scheme::Record{copyInto(entry.name), entry.qdId, entry.hasTime, recordFields, entry.fieldCount,
                                    eventFieldCount, false};
    }

    frozen.block = block;
    frozen.records = records;
    frozen.recordCount = count_;
    return true;
}

} // namespace dxfg::tape
