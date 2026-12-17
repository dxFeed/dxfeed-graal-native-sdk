// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_QD_CONSTANTS_HPP
#define DXFG_TAPE_QD_CONSTANTS_HPP

#include <cstdint>

/// The constants of QD that the encoder and the writer share: the serial types of the fields, the virtual time fields
/// of time=field, the name of the symbol of a text tape, the event flag REMOVE_EVENT, the byte of a null string and the
/// message types.
namespace dxfg::tape::qd {

/// The identifiers of the serial types of QD (SerialFieldType.getId()).
constexpr std::int32_t VOID = 0x00;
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
/// A serialized Java object (BYTE_ARRAY with FLAG_SERIAL_OBJECT): the fields of Message and Configuration.
constexpr std::int32_t SERIAL_OBJECT = 0xF9;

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

/// The null string of a UTF_CHAR_ARRAY field (IOUtil.writeCharArray) and the null object of a SERIAL_OBJECT field
/// (IOUtil.writeByteArray): the compact int -1.
constexpr unsigned char NULL_STRING_BYTE = 0x7F;

/// A message type of QD (MessageType): its id, its name and whether it carries data (isData()).
struct MessageType {
    std::int32_t id;
    const char *name;
    bool data;
};

/// MessageType.values() of QD, which the option saveAs names in any case (ConfigUtil upper-cases an enum).
inline constexpr MessageType MESSAGE_TYPES[] = {
    {0, "HEARTBEAT", false},
    {1, "DESCRIBE_PROTOCOL", false},
    {2, "DESCRIBE_RECORDS", false},
    {3, "DESCRIBE_RESERVED", false},
    {4, "PART", false},
    {5, "RAW_DATA", true},
    {10, "TICKER_DATA", true},
    {11, "TICKER_ADD_SUBSCRIPTION", false},
    {12, "TICKER_REMOVE_SUBSCRIPTION", false},
    {15, "STREAM_DATA", true},
    {16, "STREAM_ADD_SUBSCRIPTION", false},
    {17, "STREAM_REMOVE_SUBSCRIPTION", false},
    {20, "HISTORY_DATA", true},
    {21, "HISTORY_ADD_SUBSCRIPTION", false},
    {22, "HISTORY_REMOVE_SUBSCRIPTION", false},
    {49, "RMI_ADVERTISE_SERVICES", false},
    {50, "RMI_DESCRIBE_SUBJECT", false},
    {51, "RMI_DESCRIBE_OPERATION", false},
    {52, "RMI_REQUEST", false},
    {53, "RMI_CANCEL", false},
    {56, "RMI_RESPONSE", false},
    {54, "RMI_RESULT", false},
    {55, "RMI_ERROR", false},
    {61, "TEXT_FORMAT", false},
};

/// MessageType.RAW_DATA: the type of the data messages unless saveAs names another data type.
inline constexpr const MessageType &RAW_DATA = MESSAGE_TYPES[5];

/// MessageType.HISTORY_DATA: the other data type of a blob tape (BlobQTPParser reads a blob tape as it).
inline constexpr const MessageType &HISTORY_DATA = MESSAGE_TYPES[12];

static_assert(RAW_DATA.id == 5 && HISTORY_DATA.id == 20, "MESSAGE_TYPES lost its order");

} // namespace dxfg::tape::qd

#endif // DXFG_TAPE_QD_CONSTANTS_HPP
