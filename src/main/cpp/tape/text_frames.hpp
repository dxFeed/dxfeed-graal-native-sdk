// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_TEXT_FRAMES_HPP
#define DXFG_TAPE_TEXT_FRAMES_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>

/// The frames of a text tape on their way from the calling thread to the file thread, which formats them: the writer
/// puts them into the buffers of the FileSink as the binary format puts its bytes, and the file thread takes them in
/// order. A frame may cross the end of a buffer and be longer than a buffer. The numbers are in the byte order of the
/// platform: both ends are the same process.
namespace dxfg::tape::frames {

/// The first byte of a frame.
enum Kind : unsigned char {
    /// A record: the kind, the size of the whole frame (8 bytes), the number of the record (4), the event flags (4),
    /// the time sequence of the event (8), the size of the symbol (8) and its UTF-8 bytes, a slot of 8 bytes for each
    /// field of the record (the value, or the size of a string field, NULL_STRING for null), then the UTF-8 bytes of
    /// the strings in the order of their fields.
    RECORD = 1,
    /// The wall clock in milliseconds (8) for the records after it (TextEncoder::setClock()).
    CLOCK = 2,
    /// The end of a batch (TextEncoder::endBatch()).
    BATCH_END = 3,
    /// The end of the tape (TextEncoder::finish()).
    FINISH = 4,
};

/// The size of a string slot for the null string.
constexpr std::uint64_t NULL_STRING = ~std::uint64_t{0};

constexpr std::size_t SIZE_AT = 1;
constexpr std::size_t RECORD_AT = 9;
constexpr std::size_t EVENT_FLAGS_AT = 13;
constexpr std::size_t TIME_SEQUENCE_AT = 17;
constexpr std::size_t SYMBOL_SIZE_AT = 25;
/// The size of the header of a record frame, before the bytes of its symbol.
constexpr std::size_t RECORD_HEADER = 33;
/// The size of the slot of a field.
constexpr std::size_t SLOT_SIZE = 8;
constexpr std::size_t CLOCK_AT = 1;
constexpr std::size_t CLOCK_SIZE = 9;

template <typename T>
inline T load(const unsigned char *p) {
    T value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

template <typename T>
inline void store(unsigned char *p, T value) {
    std::memcpy(p, &value, sizeof(value));
}

/// The offset of the slots in a record frame whose symbol has symbolSize bytes.
constexpr std::size_t slotsAt(std::size_t symbolSize) {
    return RECORD_HEADER + symbolSize;
}

/// The size of a record frame.
constexpr std::size_t recordSize(std::size_t symbolSize, std::size_t fieldCount, std::size_t stringBytes) {
    return slotsAt(symbolSize) + fieldCount * SLOT_SIZE + stringBytes;
}

/// Puts the header of a record frame (RECORD_HEADER bytes) at p.
inline void storeRecordHeader(unsigned char *p, std::size_t size, std::int32_t record, std::int32_t eventFlags,
                              std::int64_t timeSequence, std::size_t symbolSize) {
    p[0] = RECORD;
    store<std::uint64_t>(p + SIZE_AT, size);
    store<std::int32_t>(p + RECORD_AT, record);
    store<std::int32_t>(p + EVENT_FLAGS_AT, eventFlags);
    store<std::int64_t>(p + TIME_SEQUENCE_AT, timeSequence);
    store<std::uint64_t>(p + SYMBOL_SIZE_AT, symbolSize);
}

/// Puts a clock frame (CLOCK_SIZE bytes) at p.
inline void storeClock(unsigned char *p, std::int64_t millis) {
    p[0] = CLOCK;
    store<std::int64_t>(p + CLOCK_AT, millis);
}

/// The wall clock of the clock frame at p.
inline std::int64_t loadClock(const unsigned char *p) {
    return load<std::int64_t>(p + CLOCK_AT);
}

/// The size of the frame that starts at p, or 0 while fewer bytes than its size needs are available.
inline std::size_t frameSize(const unsigned char *p, std::size_t available) {
    switch (p[0]) {
    case RECORD:
        return available >= RECORD_AT ? static_cast<std::size_t>(load<std::uint64_t>(p + SIZE_AT)) : 0;
    case CLOCK:
        return CLOCK_SIZE;
    default: // BATCH_END, FINISH
        return 1;
    }
}

} // namespace dxfg::tape::frames

#endif // DXFG_TAPE_TEXT_FRAMES_HPP
