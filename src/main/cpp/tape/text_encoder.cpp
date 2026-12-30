// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "text_encoder.hpp"

#include "dxfg_v4_qtp_writer.h"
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

// The room at the start of the buffer for a heartbeat line or the line of the data message type ("==RAW_DATA") that
// may precede a record.
constexpr std::size_t MESSAGE_START = 64;

// EventFlag of a data message type (MASKS_BY_MESSAGE_TYPE, the same for each) in the order of EventFlag.ALL_FLAGS,
// as named in a text tape. The flags are not masked by the option "hs" in the text format.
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

// A line of the text format in the csv one (TextDelimiters.COMMA_SEPARATED, TextQTPComposer.write): the tokens
// separated by commas, and quoted when they have a comma too (the text format quotes a token with a space and an empty
// one, and escapes a tab, so the tabs separate its tokens). The line grows by the quotes: two for each such token,
// within the room of its token (tokenBound() has the quotes, a field up to MAX_FIELD_TEXT less).
char *toCsvLine(char *begin, char *end) {
    std::size_t quotes = 0;

    for (char *token = begin; token < end;) {
        auto *tab = static_cast<char *>(std::memchr(token, '\t', static_cast<std::size_t>(end - token)));
        char *const tokenEnd = tab != nullptr ? tab : end;

        if (*token != '"' && std::memchr(token, ',', static_cast<std::size_t>(tokenEnd - token)) != nullptr) {
            quotes += 2;
        }

        token = tokenEnd + 1;
    }

    // From the end on, each token moves by the quotes before it, up to the first token quoted.
    char *const newEnd = end + quotes;
    char *out = newEnd;
    char *tokenEnd = end;

    while (quotes != 0) {
        char *tokenStart = tokenEnd;

        while (tokenStart > begin && tokenStart[-1] != '\t') {
            tokenStart--;
        }

        const auto size = static_cast<std::size_t>(tokenEnd - tokenStart);
        const bool quote = size != 0 && *tokenStart != '"' && std::memchr(tokenStart, ',', size) != nullptr;

        if (quote) {
            *--out = '"';
        }

        out -= size;
        std::memmove(out, tokenStart, size);

        if (quote) {
            *--out = '"';
            quotes -= 2;

            if (quotes == 0) {
                break; // the rest stays in place
            }
        }

        *--out = ','; // the tab before the token (there is one: a token before it is quoted)
        tokenEnd = tokenStart - 1;
    }

    for (char *c = begin; c < out; c++) {
        *c = *c == '\t' ? ',' : *c;
    }

    return newEnd;
}

// The chars that writeRecord() copies of the token of a name whatever its size, when it is not longer.
constexpr std::size_t NAME_COPY = 32;

// The operations of the plan of the fields: one per serial type of QD, dense so that putField() switches by a table.
enum Op : unsigned char {
    OP_COMPACT_INT,
    OP_UTF_CHAR,
    OP_STRING,
    OP_DECIMAL,
    OP_SHORT_STRING,
    OP_TIME_SECONDS,
    OP_SEQUENCE,
    OP_DATE,
    OP_LONG,
    OP_WIDE_DECIMAL,
    OP_TIME_MILLIS
};

Op opOf(std::int32_t serialType) {
    switch (serialType) {
    case qd::UTF_CHAR:
        return OP_UTF_CHAR;
    case qd::UTF_CHAR_ARRAY:
        return OP_STRING;
    case qd::DECIMAL:
        return OP_DECIMAL;
    case qd::SHORT_STRING:
        return OP_SHORT_STRING;
    case qd::TIME_SECONDS:
        return OP_TIME_SECONDS;
    case qd::SEQUENCE:
        return OP_SEQUENCE;
    case qd::DATE:
        return OP_DATE;
    case qd::LONG:
        return OP_LONG;
    case qd::WIDE_DECIMAL:
        return OP_WIDE_DECIMAL;
    case qd::TIME_MILLIS:
        return OP_TIME_MILLIS;
    default:
        // SERIAL_OBJECT gets here too, but is never formatted: the writer rejects its records in a text tape.
        return OP_COMPACT_INT;
    }
}

} // namespace

TextEncoder::~TextEncoder() {
    std::free(message_);
    std::free(described_);
    std::free(recordTexts_);
    std::free(names_);
    std::free(ops_);
}

bool TextEncoder::init(const Config &config, Error &error) {
    config_ = config;
    // TimestampsType: usingTimeFile, usingEmbeddedTime and slipMessageOnTime; the composer writes heartbeats for
    // MESSAGE only, and none in csv (no message type prefix).
    heartbeats_ = config.time == TapeTime::MESSAGE && !config.csv;
    embeddedTime_ = config.time == TapeTime::MESSAGE || config.time == TapeTime::FIELD;
    slipMessageOnTime_ = config.time == TapeTime::MESSAGE || usesTimeFile(config.time);
    timeFile_ = usesTimeFile(config.time);
    nextSplitTime_ = config.split != 0 ? 0 : INT64_MAX;
    // FileWriterImpl.visitData: saveAs if it is a data type, else the type of the data (RAW_DATA here).
    dataTypeName_ = config.saveAs->data ? config.saveAs->name : qd::RAW_DATA.name;
    loadTimeZone();
    timeFormat_ = text::TimeFormat(config.zoneOffset);
    const auto recordCount = static_cast<std::size_t>(config_.recordCount);
    std::size_t namesSize = NAME_COPY;
    std::size_t opCount = 1;

    for (std::size_t r = 0; r < recordCount; r++) {
        namesSize += tokenBound(config_.records[r].name);
        opCount += static_cast<std::size_t>(config_.records[r].fieldCount);
    }

    described_ = static_cast<unsigned char *>(reallocate(config.reallocate, nullptr, recordCount));
    recordTexts_ = static_cast<RecordText *>(reallocate(config.reallocate, nullptr, recordCount * sizeof(RecordText)));
    names_ = static_cast<char *>(reallocate(config.reallocate, nullptr, namesSize));
    ops_ = static_cast<unsigned char *>(reallocate(config.reallocate, nullptr, opCount));

    if (described_ == nullptr || recordTexts_ == nullptr || names_ == nullptr || ops_ == nullptr ||
        !reserve(INITIAL_CAPACITY)) {
        error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for the encoder");
        return false;
    }

    std::memset(described_, 0, recordCount);
    std::memset(names_, 0, namesSize);

    // The tokens of the names, and the bounds: the ends of the lines, the name, the tabs, EventTime with time=field,
    // the fields but the strings, the flags; writeRecord() adds the symbol and the strings. The plans of the fields
    // follow one another in ops_.
    char *name = names_;
    std::size_t opsOffset = 0;

    for (std::size_t r = 0; r < recordCount; r++) {
        const scheme::Record &record = config_.records[r];
        RecordText &text = recordTexts_[r];
        char *const end = text::putToken(name, record.name, std::strlen(record.name));
        text.nameOffset = static_cast<std::uint32_t>(name - names_);
        text.nameSize = static_cast<std::uint32_t>(end - name);
        text.opsOffset = static_cast<std::uint32_t>(opsOffset);
        text.fieldCount = static_cast<std::uint32_t>(record.fieldCount);
        text.bound = 2 * EOL_SIZE + text.nameSize + text::TOKEN_QUOTES + 1 + 1 + text::MAX_FIELD_TEXT + MAX_FLAGS_TEXT;
        text.strings = false;

        for (std::int32_t i = 0; i < record.fieldCount; i++) {
            const Op op = opOf(record.fields[i].serialType);
            const bool string = op == OP_STRING;
            ops_[opsOffset++] = op;
            text.bound += 1 + (string ? 0 : text::MAX_FIELD_TEXT);
            text.strings = text.strings || string;
        }

        name = end;
    }

    return true;
}

bool TextEncoder::grow(std::size_t capacity) {
    std::size_t newCapacity = capacity_ * 2;

    if (newCapacity < capacity) {
        newCapacity = capacity;
    }

    auto *grown = static_cast<char *>(reallocate(config_.reallocate, message_, newCapacity));

    if (grown == nullptr) {
        return false;
    }

    message_ = grown;
    capacity_ = newCapacity;
    return true;
}

DXFG_TAPE_INLINE char *TextEncoder::putField(char *p, std::int64_t value, const unsigned char *&strings, unsigned op) {
    // DataField.getString of each serial type of QD.
    const auto intValue = static_cast<std::int32_t>(value);

    switch (op) {
    case OP_UTF_CHAR:
        return text::putUtfChar(p, intValue);
    case OP_STRING: {
        if (static_cast<std::uint64_t>(value) == TextRecord::NULL_STRING) {
            return text::putNullToken(p);
        }

        const auto size = static_cast<std::size_t>(value);
        const char *const string = reinterpret_cast<const char *>(strings);
        strings += size;
        return text::putToken(p, string, size);
    }
    case OP_DECIMAL:
        return text::putDecimal(p, intValue);
    case OP_SHORT_STRING:
        return text::putShortString(p, intValue);
    case OP_TIME_SECONDS:
        return timeFormat_.format(p, std::int64_t{intValue} * 1000, false);
    case OP_SEQUENCE:
        return text::putSequence(p, intValue);
    case OP_DATE:
        if (intValue != dayId_ || dateSize_ == 0) {
            dayId_ = intValue;
            dateSize_ = static_cast<std::size_t>(text::putDate(date_, intValue) - date_);
        }

        // All of date_ (up to 11 chars of an int and slack), within the MAX_FIELD_TEXT of the field.
        static_assert(sizeof(date_) <= text::MAX_FIELD_TEXT, "the text of a date fits a field");
        std::memcpy(p, date_, sizeof(date_));
        return p + dateSize_;
    case OP_LONG:
        return text::putLong(p, value);
    case OP_WIDE_DECIMAL:
        return text::putWideDecimal(p, value);
    case OP_TIME_MILLIS:
        return timeFormat_.format(p, value, true);
    default: // OP_COMPACT_INT
        return text::putLong(p, intValue);
    }
}

bool TextEncoder::writeRecord(const TextRecord &input) {
    const scheme::Record &record = config_.records[input.record];
    // All the memory first, so that a failure changes nothing: the line of the record (after the end of the last
    // line), its description before it, and a heartbeat line or "==RAW_DATA" at the start of a new message.
    const RecordText &recordText = recordTexts_[input.record];
    const unsigned char *const ops = ops_ + recordText.opsOffset;
    const std::int32_t fieldCount = static_cast<std::int32_t>(recordText.fieldCount);
    std::size_t bound = recordText.bound + tokenBound(input.symbolSize);

    if (recordText.strings) {
        for (std::int32_t i = 0; i < fieldCount; i++) {
            if (ops[i] == OP_STRING) {
                const auto size = static_cast<std::uint64_t>(input.value(i));
                bound += size == TextRecord::NULL_STRING ? text::MAX_FIELD_TEXT
                                                         : tokenBound(static_cast<std::size_t>(size));
            }
        }
    }

    if (described_[input.record] == 0) {
        bound += 2 * EOL_SIZE + 2 + tokenBound(record.name) + 1 + tokenBound(qd::EVENT_SYMBOL) + 1 +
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
    char *const line = message_ + position_;
    char *p = line;
    const char *const name = names_ + recordText.nameOffset;

    if (recordText.nameSize <= NAME_COPY) {
        std::memcpy(p, name, NAME_COPY); // within the bound of the line, and names_ has NAME_COPY chars at its end
    } else {
        std::memcpy(p, name, recordText.nameSize);
    }

    p += recordText.nameSize;
    *p++ = '\t';
    p = text::putToken(p, input.symbol, input.symbolSize);

    if (config_.time == TapeTime::FIELD) {
        const std::int64_t timeSequence =
            input.eventTimeSequence != 0 ? input.eventTimeSequence : lastPayloadTimeSequence_;
        *p++ = '\t';
        p = timeFormat_.format(p, encoding::millisOfTimeSequence(timeSequence), true);
    }

    const unsigned char *strings = input.strings;
    const unsigned char *slot = input.slots;

    for (std::int32_t i = 0; i < fieldCount; i++, slot += sizeof(std::int64_t)) {
        std::int64_t value;
        std::memcpy(&value, slot, sizeof(value));
        *p++ = '\t';
        p = putField(p, value, strings, ops[i]);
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

    if (config_.csv) {
        p = toCsvLine(line, p);
    }

    position_ = static_cast<std::size_t>(p - message_);
    newLine_ = false;
    return true;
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

        // A new file of a split tape, or a new time in its own message.
        if (lastIncomingTime_ >= nextSplitTime_ || (slipMessageOnTime_ && curTime_ != lastIncomingTime_)) {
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
        putDescription(config_.records[record]);
        writeln();
        described_[record] = 1;
    }
}

void TextEncoder::putDescription(const scheme::Record &record) {
    // TextQTPComposer.writeDescribeRecordLine: "=" ("#=" in csv) and the name, EventSymbol, EventTime with time=field
    // and the property names of the fields (the int fields, then the object ones, without the VOID halves).
    char *const line = message_ + position_;
    char *p = text::putToken(line, config_.csv ? "#=" : "=", record.name, std::strlen(record.name));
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

    if (config_.csv) {
        p = toCsvLine(line, p);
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
    // TextQTPComposer.writeMessageHeader: "==RAW_DATA" (or the data type of saveAs) unless it is the current message
    // type already; nothing in csv (no message type prefix).
    position_ = 0;
    inMessage_ = true;
    newLine_ = true;
    prevDataTypeWritten_ = dataTypeWritten_;

    if (!dataTypeWritten_ && !config_.csv) {
        dataTypeWritten_ = true;
        char *p = putText(putText(message_, "=="), dataTypeName_);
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
        dataTypeWritten_ = prevDataTypeWritten_; // an empty message collapses (undoWriteMessageHeaderStateChange)
        return;
    }

    writeln(); // finishComposingMessage
    emit();
}

void TextEncoder::emit() {
    if (!headerWritten_) {
        writeHeader();
    }

    put(message_, position_);
    composed_ = true;
}

void TextEncoder::put(const char *data, std::size_t size) {
    config_.output.write(config_.output.context, reinterpret_cast<const unsigned char *>(data), size);
    written_ += size;
}

void TextEncoder::writeData() {
    // FileWriterImpl.writeData: the first bytes open the file, and opening it resets lastTime, so the next
    // updateCurTime repeats the heartbeat. With a time file a new time is marked at the position of these bytes (the
    // messages since the last writeData), after the header.
    if (!composed_) {
        return;
    }

    composed_ = false;

    // reopenFilesIfNeeded, as in BinaryEncoder::writeData().
    if (!opened_) {
        opened_ = true;
        lastTime_ = 0;

        if (config_.split != 0) {
            nextSplitTime_ = nextSplitTimeOf(curTime_, config_.split);
        }
    } else if (config_.split != 0 && curTime_ >= nextSplitTime_) {
        nextSplitTime_ = nextSplitTimeOf(curTime_, config_.split);
        lastTime_ = 0;
    }

    if (timeFile_ && curTime_ != lastTime_) {
        config_.timeMarks.mark(config_.timeMarks.context, curTime_, dataStart_);
        lastTime_ = curTime_;
    }

    dataStart_ = written_;
}

void TextEncoder::writeHeader() {
    // FileWriterImpl.writeHeader with TextQTPComposer.writeDescribeProtocolMessage: "==DXP3", the properties type,
    // version, opt and time (none for time=none), and saveAs to send (FileWriterImpl adds it as the only one). A split
    // tape opens its next file first, whose positions start at 0.
    if (config_.split != 0) {
        config_.files.open(config_.files.context, splitNameTimeOf(curTime_, config_.split, !opened_), clock_);
        written_ = 0;
    }

    if (config_.csv) {
        // FileWriterImpl.writeHeader writes nothing for a bare-bones format.
        headerWritten_ = true;
        dataStart_ = written_;
        return;
    }

    char line[512];
    char *p = putText(line, "==DXP3\ttype=tape\t");
    p = text::putToken(p, "version=", scheme::QD_VERSION, std::strlen(scheme::QD_VERSION));
    *p++ = '\t';
    p = text::putToken(p, "opt=", config_.opt, std::strlen(config_.opt));

    if (config_.time != TapeTime::NONE) {
        p = putText(putText(p, "\ttime="), timeNameOf(config_.time));
    }

    p = putText(putText(p, "\t+"), config_.saveAs->name);
    p = putText(p, EOL);
    headerWritten_ = true;
    put(line, static_cast<std::size_t>(p - line));
    // The data of the tape starts after the header.
    dataStart_ = written_;
}

void TextEncoder::updateCurTime() {
    // FileWriterImpl.updateCurTime: the time of the last record, else the wall clock (the sample that the writer took
    // on the calling thread, setClock()); a new time goes to the composer (AbstractQTPComposer.visitHeartbeat), which
    // writes a heartbeat line for time=message, outside of a message.
    curTime_ = lastIncomingTime_;

    if (curTime_ == 0) {
        curTime_ = clock_;
    }

    if (config_.split != 0 && curTime_ >= nextSplitTime_) {
        resetSession();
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

void TextEncoder::resetSession() {
    // TextQTPComposer.resetSession at a new period of a split tape: the records are described again and the line of
    // the data message type is written again, in the next file; the current file ends here (BinaryEncoder).
    std::memset(described_, 0, static_cast<std::size_t>(config_.recordCount));
    dataTypeWritten_ = false;
    newLine_ = true;
    writeFooter(true);
}

void TextEncoder::writeFooter(bool closeFile) {
    if (!headerWritten_) {
        return;
    }

    // composeEmptyHeartbeat: TextQTPComposer.writeEmptyHeartbeatMessage; FileWriterImpl.writeFooter writes nothing for
    // a bare-bones format.
    if (!config_.csv) {
        char footer[8];
        char *p = putText(footer, "==");
        p = putText(p, EOL);
        put(footer, static_cast<std::size_t>(p - footer));
    }

    if (closeFile) {
        headerWritten_ = false;
        config_.files.close(config_.files.context);
    }
}

void TextEncoder::finish() {
    // The sink closes the last file.
    endBatch();
    writeFooter(false);
}

void TextEncoder::idleClose() {
    // The session ends with the file (BinaryEncoder).
    resetSession();
    opened_ = false;
    lastTime_ = 0;
}

} // namespace dxfg::tape
