// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_TEXT_ENCODER_HPP
#define DXFG_TAPE_TEXT_ENCODER_HPP

#include "binary_encoder.hpp"
#include "error.hpp"
#include "text_format.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dxfg::tape {

/// A record for the text format: its symbol and the values of its fields as set (the encoder formats them), read in
/// place from a record frame of text_frames.hpp.
struct TextRecord {
    /// The size in the slot of a null string.
    static constexpr std::uint64_t NULL_STRING = ~std::uint64_t{0};

    /// The number of the record in scheme::RECORDS.
    std::int32_t record = 0;
    /// The event flags as given.
    std::int32_t eventFlags = 0;
    /// The time sequence of the event, 0 without a time.
    std::int64_t eventTimeSequence = 0;
    /// The symbol: valid UTF-8.
    const char *symbol = nullptr;
    std::size_t symbolSize = 0;
    /// A slot of 8 bytes for each field of the record, in the byte order of the platform and not aligned: the value (an
    /// int sign-extended or a long), or the size of the string of a UTF_CHAR_ARRAY field (NULL_STRING for null).
    const unsigned char *slots = nullptr;
    /// The strings (valid UTF-8) of the UTF_CHAR_ARRAY fields one after another in the order of their fields.
    const unsigned char *strings = nullptr;

    /// The value in the slot of a field.
    std::int64_t value(std::int32_t field) const {
        std::int64_t value;
        std::memcpy(&value, slots + static_cast<std::size_t>(field) * 8, sizeof(value));
        return value;
    }
};

/// The text format of a QD tape, byte for byte as QD's FileWriterImpl with TextQTPComposer writes it: the header line
/// "==DXP3" before the first message, "==RAW_DATA" (or "==<saveAs>" of a data type) once, a description line
/// "=Record" before the first record of each record, one tab-separated line per record, heartbeat lines "==<tab>time="
/// for time=message and the footer "==". The lines end with the line separator of the platform (CR LF on Windows); the
/// times are in the local time zone. The messages, the batches and the times follow the same rules as BinaryEncoder.
/// The csv format (TextDelimiters.COMMA_SEPARATED) has the same records with commas instead of tabs, a token with a
/// comma quoted too, and the description lines "#=Record"; it has no header, footer, heartbeats or "==RAW_DATA".
class TextEncoder {
  public:
    struct Config {
        /// The csv format instead of the text one.
        bool csv = false;
        TapeTime time = TapeTime::FIELD;
        /// The value of the property "opt" of the header ("hs" or empty).
        const char *opt = "hs";
        /// The option saveAs, as in BinaryEncoder::Config.
        const qd::MessageType *saveAs = &qd::RAW_DATA;
        /// The records of the scheme of the tape (scheme::recordsOf() or a scheme built at run time) and their count.
        const scheme::Record *records = scheme::RECORDS;
        std::int32_t recordCount = scheme::RECORD_COUNT;
        Output output;
        /// The offset of the local time zone.
        text::ZoneOffset zoneOffset = &text::localZoneOffset;
        /// The allocation function of the buffers.
        Reallocate reallocate = nullptr;
        /// The time marks of time=long and time=text, at positions in bytes of the text.
        TimeMarks timeMarks;
        /// The period of the files of a split tape in milliseconds, 0 for a tape of one file, and its files (called on
        /// the thread of the encoder).
        std::int64_t split = 0;
        SplitFileCalls files;
    };

    TextEncoder() = default;
    TextEncoder(const TextEncoder &) = delete;
    TextEncoder &operator=(const TextEncoder &) = delete;
    ~TextEncoder();

    /// Reads the local time zone anew (loadTimeZone()) and allocates the buffers.
    bool init(const Config &config, Error &error);

    /// The records of the scheme of the tape.
    const scheme::Record *records() const {
        return config_.records;
    }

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

    /// The idle close of a split tape between batches, as BinaryEncoder::idleClose().
    void idleClose();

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
    void resetSession();
    void writeFooter(bool closeFile);
    void writeln();
    void put(const char *data, std::size_t size);
    char *putField(char *p, std::int64_t value, const unsigned char *&strings, unsigned op);
    void putDescription(const scheme::Record &record);

    Config config_;
    bool heartbeats_ = true;
    bool embeddedTime_ = true;
    bool slipMessageOnTime_ = true;
    bool timeFile_ = false;
    // The message being composed (or a heartbeat line).
    char *message_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t position_ = 0;
    std::size_t payloadStart_ = 0;
    bool inMessage_ = false;
    // TextQTPComposer: whether the last line is ended (the end of a line is written before the next one), whether
    // the line of the data message type is written (the current message type) and its value before the current
    // message.
    bool newLine_ = true;
    bool dataTypeWritten_ = false;
    bool prevDataTypeWritten_ = false;
    // The line of the data message type: "==RAW_DATA", or "==" and saveAs if it is a data type.
    const char *dataTypeName_ = qd::RAW_DATA.name;
    // Records described in the tape so far, by the number of scheme::RECORDS.
    unsigned char *described_ = nullptr;
    // By the number of scheme::RECORDS: the token of the name (in names_), the part of the bound of the line that does
    // not depend on the values (with the strings left out), and the plan of the fields: an operation (Op) per field in
    // ops_ from opsOffset, fieldCount of them; read once per record instead of the scheme.
    struct RecordText {
        std::size_t bound;
        std::uint32_t nameOffset;
        std::uint32_t nameSize;
        std::uint32_t opsOffset;
        std::uint32_t fieldCount;
        bool strings;
    };
    RecordText *recordTexts_ = nullptr;
    char *names_ = nullptr;
    unsigned char *ops_ = nullptr;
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
    // FileWriterImpl.nextSplitTime, as in BinaryEncoder.
    std::int64_t nextSplitTime_ = INT64_MAX;
    // The bytes put to the output, and their number at the start of the data of the next writeData() (the position
    // of FileWriterImpl, whose time mark it writes).
    std::uint64_t written_ = 0;
    std::uint64_t dataStart_ = 0;
    text::TimeFormat timeFormat_;
    // The text of the last DATE field (a tape has few days), dateSize_ chars; 0 before the first one.
    std::int32_t dayId_ = 0;
    std::size_t dateSize_ = 0;
    char date_[16] = {};
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_TEXT_ENCODER_HPP
