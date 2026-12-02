// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_QD_CONSTANTS_HPP
#define DXFG_TAPE_QD_CONSTANTS_HPP

#include <cstdint>

/// The constants of QD that the encoder and the writer share: the serial types of the fields, the virtual time fields
/// of time=field, the name of the symbol of a text tape, the event flag REMOVE_EVENT and the byte of a null string.
namespace dxfg::tape::qd {

/// The identifiers of the serial types of QD (SerialFieldType.getId()).
constexpr std::int32_t UTF_CHAR = 0x02;
constexpr std::int32_t COMPACT_INT = 0x08;
constexpr std::int32_t UTF_CHAR_ARRAY = 0x0A;
constexpr std::int32_t DECIMAL = 0x18;
constexpr std::int32_t SHORT_STRING = 0x28;
constexpr std::int32_t TIME_SECONDS = 0x38;
constexpr std::int32_t SEQUENCE = 0x48;
constexpr std::int32_t DATE = 0x58;
constexpr std::int32_t LONG = 0x68;
constexpr std::int32_t WIDE_DECIMAL = 0x78;
constexpr std::int32_t TIME_MILLIS = 0x98;

/// Whether the value of a field of the serial type is a long of QD (two int fields), else an int.
constexpr bool isLongType(std::int32_t serialType) {
    return serialType == LONG || serialType == WIDE_DECIMAL || serialType == TIME_MILLIS;
}

/// The virtual time fields of time=field (BuiltinFields): EventTime of TIME_SECONDS and EventSequence of SEQUENCE.
constexpr const char *EVENT_TIME = "EventTime";
constexpr const char *EVENT_SEQUENCE = "EventSequence";

/// The name of the symbol in the description of a record of a text tape (BuiltinFields.EVENT_SYMBOL_FIELD_NAME).
constexpr const char *EVENT_SYMBOL = "EventSymbol";

/// EventFlag.REMOVE_EVENT: the record keeps only its leading "Event..." fields and the time of the record.
constexpr std::int32_t REMOVE_EVENT = 0x02;

/// The null string of a UTF_CHAR_ARRAY field (IOUtil.writeCharArray): the compact int -1.
constexpr unsigned char NULL_STRING_BYTE = 0x7F;

} // namespace dxfg::tape::qd

#endif // DXFG_TAPE_QD_CONSTANTS_HPP
