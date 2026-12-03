// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_TEXT_ENCODER_HPP
#define DXFG_TAPE_TEXT_ENCODER_HPP

#include "binary_encoder.hpp"
#include "error.hpp"
#include "text_format.hpp"

#include <cstddef>
#include <cstdint>

namespace dxfg::tape {

/// A record for the text format: its symbol and the values of its fields as set (the encoder formats them).
struct TextRecord {
    /// The offset of a null string in stringOffsets.
    static constexpr std::size_t NULL_STRING = SIZE_MAX;

    /// The number of the record in scheme::RECORDS.
    std::int32_t record = 0;
    /// The event flags as given.
    std::int32_t eventFlags = 0;
    /// The time sequence of the event, 0 without a time.
    std::int64_t eventTimeSequence = 0;
    /// The symbol: valid UTF-8.
    const char *symbol = nullptr;
    std::size_t symbolSize = 0;
    /// The values of the fields of the record by its field: an int sign-extended or a long (unused for a string).
    const std::int64_t *values = nullptr;
    /// The strings (valid UTF-8) of the UTF_CHAR_ARRAY fields by the field: at strings + stringOffsets[i] with
    /// stringSizes[i] bytes, or NULL_STRING for the null string.
    const unsigned char *strings = nullptr;
    const std::size_t *stringOffsets = nullptr;
    const std::size_t *stringSizes = nullptr;
};

/// The text format of a QD tape, byte for byte as QD's FileWriterImpl with TextQTPComposer writes it: the header line
/// "==DXP3" before the first message, "==RAW_DATA" once, a description line "=Record" before the first record of each
/// record, one tab-separated line per record, heartbeat lines "==<tab>time=" for time=message and the footer "==".
/// The lines end with the line separator of the platform (CR LF on Windows); the times are in the local time zone.
/// The messages, the batches and the times follow the same rules as BinaryEncoder.
class TextEncoder {
  public:
    struct Config {
        TapeTime time = TapeTime::FIELD;
        /// The value of the property "opt" of the header ("hs" or empty).
        const char *opt = "hs";
        Output output;
        /// The offset of the local time zone.
        text::ZoneOffset zoneOffset = &text::localZoneOffset;
        /// The allocation function of the buffers.
        Reallocate reallocate = nullptr;
    };

    TextEncoder() = default;
    TextEncoder(const TextEncoder &) = delete;
    TextEncoder &operator=(const TextEncoder &) = delete;
    ~TextEncoder();

    /// Reads the local time zone anew (loadTimeZone()) and allocates the buffers.
    bool init(const Config &config, Error &error);

    /// The wall clock in milliseconds for the next records, read where FileWriterImpl.updateCurTime reads the clock.
    void setClock(std::int64_t millis) {
        clock_ = millis;
    }

    /// Writes a record; false (out of memory) leaves the tape and the state as they were.
    bool writeRecord(const TextRecord &record);

    /// The end of a batch (one FileWriterImpl.visitData): the open data message goes to the output.
    void endBatch();

    /// The end of the tape: the batch ends and the footer follows the header.
    void finish();

  private:
    bool reserve(std::size_t capacity) {
        return capacity <= capacity_ || grow(capacity);
    }

    bool grow(std::size_t capacity);
    void placeRecord(std::int32_t record, std::int64_t eventTimeSequence);
    void beginMessage();
    void endMessage();
    void emit();
    void writeData();
    void writeHeader();
    void updateCurTime();
    void writeln();
    char *putField(char *p, const TextRecord &input, std::int32_t field, std::int32_t serialType);
    void putDescription(const scheme::Record &record);

    Config config_;
    bool heartbeats_ = true;
    bool embeddedTime_ = true;
    bool slipMessageOnTime_ = true;
    // The message being composed (or a heartbeat line).
    char *message_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t position_ = 0;
    std::size_t payloadStart_ = 0;
    bool inMessage_ = false;
    // TextQTPComposer: whether the last line is ended (the end of a line is written before the next one), whether
    // "==RAW_DATA" is written (the current message type) and its value before the current message.
    bool newLine_ = true;
    bool raw_ = false;
    bool prevRaw_ = false;
    // Records described in the tape so far, by the number of scheme::RECORDS.
    unsigned char *described_ = nullptr;
    // By the number of scheme::RECORDS: the token of the name (in names_) and the part of the bound of the line that
    // does not depend on the values, with the strings left out; read once per record instead of encoded again.
    struct RecordText {
        std::size_t bound;
        std::uint32_t nameOffset;
        std::uint32_t nameSize;
        bool strings;
    };
    RecordText *recordTexts_ = nullptr;
    char *names_ = nullptr;
    // FileWriterImpl and AbstractQTPComposer.
    bool headerWritten_ = false;
    bool composed_ = false;
    bool opened_ = false;
    bool inBatch_ = false;
    bool first_ = false;
    std::int64_t lastEventTimeSequence_ = 0;
    std::int64_t lastEventTimeMillis_ = 0;
    std::int64_t lastIncomingTime_ = 0;
    std::int64_t curTime_ = 0;
    std::int64_t lastTime_ = 0;
    std::int64_t lastPayloadTimeSequence_ = 0;
    std::int64_t clock_ = 0;
    text::TimeFormat timeFormat_;
    // The text of the last DATE field (a tape has few days), dateSize_ chars; 0 before the first one.
    std::int32_t dayId_ = 0;
    std::size_t dateSize_ = 0;
    char date_[16] = {};
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_TEXT_ENCODER_HPP
