// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "text_encoder.hpp"

#include "dxfg_v4_tape.h"
#include "encoding.hpp"
#include "platform.hpp"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

// The line separator of the platform (System.lineSeparator(), which TextQTPComposer writes).
#ifdef _WIN32
constexpr char EOL[] = "\r\n";
#else
constexpr char EOL[] = "\n";
#endif
constexpr std::size_t EOL_SIZE = sizeof(EOL) - 1;

// AbstractQTPComposer: a data message ends before a record once its payload has this many bytes.
constexpr std::size_t COMPOSER_THRESHOLD = 8000;

constexpr std::size_t INITIAL_CAPACITY = std::size_t{64} << 10;

// The room at the start of the buffer for a heartbeat line or the line "==RAW_DATA" that may precede a record.
constexpr std::size_t MESSAGE_START = 64;

// EventFlag of RAW_DATA (MASKS_BY_MESSAGE_TYPE) in the order of EventFlag.ALL_FLAGS, as named in a text tape. The
// flags are not masked by the option "hs" in the text format.
struct FlagName {
    std::int32_t flag;
    const char *name;
};

constexpr FlagName FLAG_NAMES[] = {{0x01, "TX_PENDING"},     {qd::REMOVE_EVENT, "REMOVE_EVENT"},
                                   {0x04, "SNAPSHOT_BEGIN"}, {0x08, "SNAPSHOT_END"},
                                   {0x10, "SNAPSHOT_SNIP"},  {0x40, "SNAPSHOT_MODE"}};

// "\tEventFlags=" and all the names with their commas.
constexpr std::size_t MAX_FLAGS_TEXT = 128;

char *putText(char *p, const char *text) {
    const std::size_t size = std::strlen(text);
    std::memcpy(p, text, size);
    return p + size;
}

std::size_t tokenBound(std::size_t size) {
    return size * text::MAX_TOKEN_PER_BYTE + text::TOKEN_QUOTES;
}

std::size_t tokenBound(const char *text) {
    return tokenBound(std::strlen(text));
}

} // namespace

TextEncoder::~TextEncoder() {
    std::free(message_);
    std::free(described_);
}

bool TextEncoder::init(const Config &config, Error &error) {
    config_ = config;
    // TimestampsType: usingEmbeddedTime and slipMessageOnTime; the composer writes heartbeats for MESSAGE only.
    heartbeats_ = config.time == TapeTime::MESSAGE;
    embeddedTime_ = config.time != TapeTime::NONE;
    slipMessageOnTime_ = config.time == TapeTime::MESSAGE;
    loadTimeZone();
    timeFormat_ = text::TimeFormat(config.zoneOffset);
    described_ = static_cast<unsigned char *>(std::calloc(static_cast<std::size_t>(scheme::RECORD_COUNT), 1));

    if (described_ == nullptr || !reserve(INITIAL_CAPACITY)) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the encoder");
        return false;
    }

    return true;
}

bool TextEncoder::grow(std::size_t capacity) {
    std::size_t newCapacity = capacity_ * 2;

    if (newCapacity < capacity) {
        newCapacity = capacity;
    }

    auto *grown = static_cast<char *>(std::realloc(message_, newCapacity));

    if (grown == nullptr) {
        return false;
    }

    message_ = grown;
    capacity_ = newCapacity;
    return true;
}

bool TextEncoder::writeRecord(const TextRecord &input) {
    const scheme::Record &record = scheme::RECORDS[input.record];
    // All the memory first, so that a failure changes nothing: the line of the record (after the end of the last
    // line), its description before it, and a heartbeat line or "==RAW_DATA" at the start of a new message.
    std::size_t bound = 2 * EOL_SIZE + tokenBound(record.name) + 1 + tokenBound(input.symbolSize) + 1 +
                        text::MAX_FIELD_TEXT + MAX_FLAGS_TEXT;

    for (std::int32_t i = 0; i < record.fieldCount; i++) {
        const bool string = record.fields[i].serialType == qd::UTF_CHAR_ARRAY &&
                            input.stringOffsets[i] != TextRecord::NULL_STRING;
        bound += 1 + (string ? tokenBound(input.stringSizes[i]) : text::MAX_FIELD_TEXT);
    }

    if (described_[input.record] == 0) {
        bound += 2 * EOL_SIZE + 1 + tokenBound(record.name) + 1 + tokenBound(qd::EVENT_SYMBOL) + 1 +
                 tokenBound(qd::EVENT_TIME);

        for (std::int32_t i = 0; i < record.fieldCount; i++) {
            bound += 1 + tokenBound(record.fields[i].name);
        }
    }

    const std::size_t start = position_ > MESSAGE_START ? position_ : MESSAGE_START;

    if (bound > SIZE_MAX / 2 - start || !reserve(start + bound)) {
        return false;
    }

    placeRecord(input.record, input.eventTimeSequence);

    // TextQTPComposer.writeRecordHeader and writeRecordPayload: the name, the symbol, EventTime with time=field, the
    // fields (all of them, REMOVE_EVENT too) and the event flags.
    writeln();
    char *p = message_ + position_;
    p = text::putToken(p, record.name, std::strlen(record.name));
    *p++ = '\t';
    p = text::putToken(p, input.symbol, input.symbolSize);

    if (config_.time == TapeTime::FIELD) {
        const std::int64_t timeSequence =
            input.eventTimeSequence != 0 ? input.eventTimeSequence : lastPayloadTimeSequence_;
        *p++ = '\t';
        p = timeFormat_.format(p, encoding::millisOfTimeSequence(timeSequence), true);
    }

    for (std::int32_t i = 0; i < record.fieldCount; i++) {
        *p++ = '\t';
        p = putField(p, input, i, record.fields[i].serialType);
    }

    if (input.eventFlags != 0) {
        bool any = false;

        for (const FlagName &flag : FLAG_NAMES) {
            if ((input.eventFlags & flag.flag) != 0) {
                p = putText(p, any ? "," : "\tEventFlags=");
                p = putText(p, flag.name);
                any = true;
            }
        }
    }

    position_ = static_cast<std::size_t>(p - message_);
    newLine_ = false;
    return true;
}

char *TextEncoder::putField(char *p, const TextRecord &input, std::int32_t field, std::int32_t serialType) {
    // DataField.getString of each serial type of QD.
    const std::int64_t value = input.values[field];
    const auto intValue = static_cast<std::int32_t>(value);

    switch (serialType) {
    case qd::UTF_CHAR:
        return text::putUtfChar(p, intValue);
    case qd::UTF_CHAR_ARRAY:
        if (input.stringOffsets[field] == TextRecord::NULL_STRING) {
            return text::putNullToken(p);
        }

        return text::putToken(p, reinterpret_cast<const char *>(input.strings + input.stringOffsets[field]),
                              input.stringSizes[field]);
    case qd::DECIMAL:
        return text::putDecimal(p, intValue);
    case qd::SHORT_STRING:
        return text::putShortString(p, intValue);
    case qd::TIME_SECONDS:
        return timeFormat_.format(p, std::int64_t{intValue} * 1000, false);
    case qd::SEQUENCE:
        return text::putSequence(p, intValue);
    case qd::DATE:
        return text::putDate(p, intValue);
    case qd::LONG:
        return text::putLong(p, value);
    case qd::WIDE_DECIMAL:
        return text::putWideDecimal(p, value);
    case qd::TIME_MILLIS:
        return timeFormat_.format(p, value, true);
    default: // COMPACT_INT
        return text::putLong(p, intValue);
    }
}

void TextEncoder::placeRecord(std::int32_t record, std::int64_t eventTimeSequence) {
    // The record provider of QD checks the capacity of the composer before each record.
    if (!inBatch_) {
        inBatch_ = true;
        first_ = true;
        beginMessage();
    } else if (position_ - payloadStart_ >= COMPOSER_THRESHOLD) {
        endBatch();
        inBatch_ = true;
        first_ = true;
        beginMessage();
    }

    // FileWriterImpl.TimestampedSink.append.
    if (eventTimeSequence != lastEventTimeSequence_) {
        lastEventTimeSequence_ = eventTimeSequence;
        lastEventTimeMillis_ = encoding::millisOfTimeSequence(eventTimeSequence);
    }

    if (eventTimeSequence != 0 && lastIncomingTime_ != lastEventTimeMillis_) {
        lastIncomingTime_ = lastEventTimeMillis_;

        if (slipMessageOnTime_ && curTime_ != lastIncomingTime_) {
            endMessage();
            writeData();
            updateCurTime();
            beginMessage();
        }
    } else if (first_) {
        endMessage(); // an empty message collapses
        updateCurTime();
        beginMessage();
    }

    first_ = false;

    // AbstractQTPComposer.beginRecord and TextQTPComposer.describeRecord: the description goes with the data.
    if (described_[record] == 0) {
        writeln();
        putDescription(scheme::RECORDS[record]);
        writeln();
        described_[record] = 1;
    }
}

void TextEncoder::putDescription(const scheme::Record &record) {
    // TextQTPComposer.writeDescribeRecordLine: "=" and the name, EventSymbol, EventTime with time=field and the
    // property names of the fields (the int fields, then the object ones, without the VOID halves).
    char *p = message_ + position_;
    p = text::putToken(p, "=", record.name, std::strlen(record.name));
    *p++ = '\t';
    p = text::putToken(p, qd::EVENT_SYMBOL, std::strlen(qd::EVENT_SYMBOL));

    if (config_.time == TapeTime::FIELD) {
        *p++ = '\t';
        p = text::putToken(p, qd::EVENT_TIME, std::strlen(qd::EVENT_TIME));
    }

    for (std::int32_t i = 0; i < record.fieldCount; i++) {
        *p++ = '\t';
        p = text::putToken(p, record.fields[i].name, std::strlen(record.fields[i].name));
    }

    position_ = static_cast<std::size_t>(p - message_);
    newLine_ = false;
}

void TextEncoder::writeln() {
    if (!newLine_) {
        std::memcpy(message_ + position_, EOL, EOL_SIZE);
        position_ += EOL_SIZE;
        newLine_ = true;
    }
}

void TextEncoder::beginMessage() {
    // TextQTPComposer.writeMessageHeader: "==RAW_DATA" unless it is the current message type already.
    position_ = 0;
    inMessage_ = true;
    newLine_ = true;
    prevRaw_ = raw_;

    if (!raw_) {
        raw_ = true;
        char *p = putText(message_, "==RAW_DATA");
        position_ = static_cast<std::size_t>(p - message_);
        newLine_ = false;
        writeln();
    }

    payloadStart_ = position_;
}

void TextEncoder::endMessage() {
    if (!inMessage_) {
        return;
    }

    inMessage_ = false;

    if (position_ == payloadStart_) {
        raw_ = prevRaw_; // an empty message collapses (undoWriteMessageHeaderStateChange)
        return;
    }

    writeln(); // finishComposingMessage
    emit();
}

void TextEncoder::emit() {
    if (!headerWritten_) {
        writeHeader();
    }

    config_.output.write(config_.output.context, reinterpret_cast<const unsigned char *>(message_), position_);
    composed_ = true;
}

void TextEncoder::writeData() {
    // FileWriterImpl.writeData: the first bytes open the file, and opening it resets lastTime, so the next
    // updateCurTime repeats the heartbeat.
    if (!composed_) {
        return;
    }

    composed_ = false;

    if (!opened_) {
        opened_ = true;
        lastTime_ = 0;
    }
}

void TextEncoder::writeHeader() {
    // FileWriterImpl.writeHeader with TextQTPComposer.writeDescribeProtocolMessage: "==DXP3", the properties type,
    // version, opt and time (none for time=none), and RAW_DATA to send.
    char line[512];
    char *p = putText(line, "==DXP3\ttype=tape\t");
    p = text::putToken(p, "version=", scheme::QD_VERSION, std::strlen(scheme::QD_VERSION));
    *p++ = '\t';
    p = text::putToken(p, "opt=", config_.opt, std::strlen(config_.opt));

    if (config_.time != TapeTime::NONE) {
        p = putText(p, config_.time == TapeTime::MESSAGE ? "\ttime=message" : "\ttime=field");
    }

    p = putText(p, "\t+RAW_DATA");
    p = putText(p, EOL);
    headerWritten_ = true;
    config_.output.write(config_.output.context, reinterpret_cast<const unsigned char *>(line),
                         static_cast<std::size_t>(p - line));
}

void TextEncoder::updateCurTime() {
    // FileWriterImpl.updateCurTime: the time of the last record, else the wall clock; a new time goes to the composer
    // (AbstractQTPComposer.visitHeartbeat), which writes a heartbeat line for time=message, outside of a message.
    curTime_ = lastIncomingTime_;

    if (curTime_ == 0) {
        curTime_ = config_.clock();
    }

    if (embeddedTime_ && curTime_ != lastTime_) {
        lastPayloadTimeSequence_ = encoding::timeSequenceOfMillis(curTime_);

        if (heartbeats_) {
            // TextQTPComposer.writeHeartbeatMessage: "==" and the token "time=" of HeartbeatPayload.
            char *p = putText(message_, "==\ttime=");
            p = timeFormat_.format(p, curTime_, true);
            p = putText(p, EOL);
            position_ = static_cast<std::size_t>(p - message_);
            emit();
        }

        lastTime_ = curTime_;
    }
}

void TextEncoder::endBatch() {
    if (!inBatch_) {
        return;
    }

    endMessage();
    writeData();
    inBatch_ = false;
}

void TextEncoder::finish() {
    endBatch();

    if (headerWritten_) {
        // composeEmptyHeartbeat: TextQTPComposer.writeEmptyHeartbeatMessage.
        char footer[8];
        char *p = putText(footer, "==");
        p = putText(p, EOL);
        config_.output.write(config_.output.context, reinterpret_cast<const unsigned char *>(footer),
                             static_cast<std::size_t>(p - footer));
    }
}

} // namespace dxfg::tape
