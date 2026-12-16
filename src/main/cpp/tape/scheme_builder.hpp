// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_SCHEME_BUILDER_HPP
#define DXFG_TAPE_SCHEME_BUILDER_HPP

#include "error.hpp"
#include "scheme.hpp"

#include <cstdint>

namespace dxfg::tape {

/// The most fields of a record of a scheme built at run time: the writer numbers the fields of a record, its virtual
/// time fields and its end in 16 bits.
constexpr std::int32_t MAX_SCHEME_FIELDS = 32000;

/// A scheme frozen for a writer: the records of scheme.hpp, their fields and names in one block of malloc that the
/// writer owns (std::free releases it all).
struct FrozenScheme {
    void *block = nullptr;
    const scheme::Record *records = nullptr;
    std::int32_t recordCount = 0;
};

/// A scheme built at run time (dxfg_v4_qtp_scheme_t): the records and fields that a writer writes instead of those of
/// the default scheme, as a DataScheme of QD has them. A record is numbered as it is added, from 0, and has the id of
/// its record in QD (DataRecord.getId()), which the tape writes; a scheme may have a part of the records of QD, each
/// with its own id. Its fields are given as a DataRecord lists them: every int field, the VOID ones included (the
/// second half of a 64-bit field, a time field that the record does not have), then the object fields. The builder
/// keeps the fields that a tape describes, without the VOID ones, and derives their QD indices and the leading
/// "Event..." fields as QD does.
///
/// It is allocated with malloc and constructed in place (no C++ runtime library), and checks each record and field as
/// it is added, so that a scheme that builds is one the writer writes: names of printable ASCII (the writer writes them
/// byte by byte), unique record names and ids, ids not negative, unique field names in a record, the serial types
/// that the writer writes, int fields before object fields and a VOID field after each 64-bit one.
class SchemeBuilder {
  public:
    /// A new empty scheme, or nullptr when there is no memory.
    static SchemeBuilder *create();

    /// Releases a scheme; nullptr does nothing.
    static void release(SchemeBuilder *builder);

    /// Adds a record with no fields: its name, its id in QD and whether it has time; on success record gets its number.
    bool addRecord(const char *name, std::int32_t qdId, bool hasTime, std::int32_t &record, Error &error);

    /// Adds a field to the end of the fields of a record.
    bool addField(std::int32_t record, const char *name, std::int32_t serialType, Error &error);

    std::int32_t recordCount() const {
        return count_;
    }

    /// Checks the scheme as a whole (a record with time has at least two int fields, as QD's DefaultRecord demands;
    /// the last 64-bit field of a record has its VOID half) and copies it into one block for a writer. The builder
    /// stays as it was and may be frozen again.
    bool freeze(FrozenScheme &frozen, Error &error) const;

    SchemeBuilder(const SchemeBuilder &) = delete;
    SchemeBuilder &operator=(const SchemeBuilder &) = delete;

  private:
    struct Entry;

    SchemeBuilder() = default;
    ~SchemeBuilder();

    bool fieldNamed(const Entry &entry, const char *name) const;

    Entry *entries_ = nullptr;
    std::int32_t count_ = 0;
    std::int32_t capacity_ = 0;
};

/// Whether the writer writes a field of the serial type (a SerialFieldType.getId() of QD).
bool isSupportedSerialType(std::int32_t serialType);

/// Whether the serial type is that of an object field of QD (UTF_CHAR_ARRAY, SERIAL_OBJECT), else of an int field.
bool isObjectSerialType(std::int32_t serialType);

} // namespace dxfg::tape

#endif // DXFG_TAPE_SCHEME_BUILDER_HPP
