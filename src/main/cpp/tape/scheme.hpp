// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_SCHEME_HPP
#define DXFG_TAPE_SCHEME_HPP

#include <cstdint>

/// The default dxFeed scheme of the bundled QD and its variants by the dxscheme. properties of QD: tables that
/// src/build/GenerateTapeScheme.java generates from QD at build time (target/tape-writer/generated/tape_scheme.cpp).
/// Nothing here is written by hand.
namespace dxfg::tape::scheme {

/// A field of a record that a tape carries (the VOID halves of the 64-bit fields are left out).
struct Field {
    /// The property name of QD, the name of the header of a text tape, e.g. "BidPrice".
    const char *name;
    /// The identifier of the QD serial type (SerialFieldType.getId()).
    std::int32_t serialType;
    /// The index of the field among the int fields of QD, or among the object fields when isObject is set.
    std::int32_t qdIndex;
    /// Whether it is an object field of QD (UTF_CHAR_ARRAY), else an int field.
    bool isObject;
};

/// A record of the scheme that the writer supports.
struct Record {
    /// The name of QD, e.g. "Quote&Q".
    const char *name;
    /// The identifier of the record in the scheme of QD (DataRecord.getId()).
    std::int32_t qdId;
    /// Whether the record has the time fields of QD (DataRecord.hasTime()).
    bool hasTime;
    const Field *fields;
    std::int32_t fieldCount;
    /// The number of the leading fields named "Event..." (BinaryRecordDesc.countEventFields), the fields that a
    /// record with the REMOVE_EVENT flag keeps.
    std::int32_t eventFieldCount;
    /// Whether a network part under pressure may keep only the latest value of each symbol of the record: its dxFeed
    /// events are published to the ticker contract and it has no time. A network part drops the other records that do not
    /// fit its buffer. A record built at run time, outside these tables, is not conflatable.
    bool conflatable;
};

/// The version of QD as written into the header of a tape (QDFactory.getVersion()), e.g. "QDS-3.358": printable
/// ASCII of at most MAX_VERSION_LENGTH chars (the generator checks it).
extern const char QD_VERSION[];
constexpr int MAX_VERSION_LENGTH = 64;

/// The records that the writer supports, in the order of the scheme.
extern const Record RECORDS[];
extern const std::int32_t RECORD_COUNT;

/// The records of the scheme with the property dxscheme.bat=millis of QD: the same records and fields in the same order
/// as RECORDS, with the Bid and Ask times (BidTime and AskTime of Quote, its regional records and MarketMaker) of the
/// serial type TIME_MILLIS instead of TIME_SECONDS.
extern const Record RECORDS_BAT_MILLIS[];

/// The precision of the Bid and Ask times: the property dxscheme.bat of QD.
enum class BidAskTime { SECONDS, MILLIS };

/// The records of the scheme with the precision of the Bid and Ask times.
inline const Record *recordsOf(BidAskTime bidAskTime) {
    return bidAskTime == BidAskTime::MILLIS ? RECORDS_BAT_MILLIS : RECORDS;
}

} // namespace dxfg::tape::scheme

#endif // DXFG_TAPE_SCHEME_HPP
