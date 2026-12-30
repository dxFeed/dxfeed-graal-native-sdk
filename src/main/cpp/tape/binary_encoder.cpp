// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "binary_encoder.hpp"

#include "dxfg_v4_qtp_writer.h"
#include "encoding.hpp"
#include "qtp_session.hpp"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

namespace enc = encoding;

// MessageType ids.
constexpr int HEARTBEAT = 0;
constexpr int DESCRIBE_PROTOCOL = 1;
constexpr int DESCRIBE_RECORDS = 2;

// AbstractQTPComposer: a data message ends before a record once its payload has this many bytes.
constexpr std::size_t COMPOSER_THRESHOLD = 8000;

// The room for the length of a message in front of its type id (a compact long).
constexpr std::size_t TYPE_START = enc::MAX_COMPACT_LONG;

constexpr std::size_t INITIAL_CAPACITY = std::size_t{64} << 10;

// EventFlag.getSupportedEventFlags for a data message type (RAW_DATA, TICKER_DATA, STREAM_DATA or HISTORY_DATA) with
// the option "hs": TX_PENDING, REMOVE_EVENT, SNAPSHOT_BEGIN, SNAPSHOT_END, SNAPSHOT_SNIP and SNAPSHOT_MODE; nothing
// without the option.
constexpr std::int32_t HISTORY_SNAPSHOT_FLAGS = 0x01 | qd::REMOVE_EVENT | 0x04 | 0x08 | 0x10 | 0x40;

// The bytes of the flags of a record: F9 and a compact int.
constexpr std::size_t MAX_FLAGS = 1 + enc::MAX_COMPACT_INT;


unsigned char *putUtfString(unsigned char *p, const char *text, std::size_t size) {
    // BufferedOutput.writeUTFString of ASCII (the generator checks the names): the length and the bytes.
    p = enc::putCompactLong(p, static_cast<std::int64_t>(size));
    std::memcpy(p, text, size);
    return p + size;
}

unsigned char *putUtfString(unsigned char *p, const char *text) {
    return putUtfString(p, text, std::strlen(text));
}

// A list of messages of DESCRIBE_PROTOCOL (ProtocolDescriptor.writeMessageListTo): the count, then the id, the name and
// no properties of each.
unsigned char *putMessageList(unsigned char *p, const qd::MessageType *types, std::size_t count) {
    p = enc::putCompactInt(p, static_cast<std::int32_t>(count));

    for (std::size_t i = 0; i < count; i++) {
        p = enc::putCompactInt(p, types[i].id);
        p = putUtfString(p, types[i].name);
        p = enc::putCompactInt(p, 0);
    }

    return p;
}

std::size_t utfStringBound(const char *text) {
    return enc::MAX_COMPACT_LONG + std::strlen(text);
}

} // namespace

BinaryEncoder::~BinaryEncoder() {
    std::free(message_);
    std::free(described_);
    std::free(blobSymbol_);
}

bool BinaryEncoder::init(const Config &config, Error &error) {
    config_ = config;

    if (config_.network) {
        // A connection carries no times, no split and one data type, whatever the options say.
        config_.time = TapeTime::NONE;
        config_.saveAs = &qd::RAW_DATA;
        config_.split = 0;
        config_.blobRecord = -1;
    }

    // BlobQTPComposer: the symbol encoded as the writer encodes the symbols of its records (PentaCodec), to compare.
    blob_ = config_.blobRecord >= 0;
    std::free(blobSymbol_);
    blobSymbol_ = nullptr;
    blobSymbolSize_ = 0;
    blobCipher_ = 0;

    if (blob_) {
        blobCipher_ = enc::pentaCipher(config_.blobSymbol, config_.blobSymbolSize);

        if (blobCipher_ == 0) {
            enc::Utf16Measure measure;
            enc::measureUtf8(config_.blobSymbol, config_.blobSymbolSize, measure); // checked by the writer
            blobSymbol_ = static_cast<unsigned char *>(std::malloc(1 + enc::MAX_COMPACT_INT + measure.bytes));

            if (blobSymbol_ == nullptr) {
                error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for the encoder");
                return false;
            }

            unsigned char *p = blobSymbol_;
            *p++ = 0xFD;
            p = enc::putCompactInt(p, static_cast<std::int32_t>(measure.units));
            p = enc::putCesu8(p, config_.blobSymbol, config_.blobSymbolSize);
            blobSymbolSize_ = static_cast<std::size_t>(p - blobSymbol_);
        }
    }

    config_.blobSymbol = nullptr; // in the memory of the caller
    config_.blobSymbolSize = 0;
    historySnapshot_ = std::strcmp(config.opt, "hs") == 0;
    // BlobQTPComposer.writeRecordHeader keeps no event flags: the records keep all their fields.
    dataFlags_ = historySnapshot_ && !blob_ ? HISTORY_SNAPSHOT_FLAGS : 0;
    // FileWriterImpl.visitData: saveAs if it is a data type, else the type of the data (RAW_DATA here).
    dataType_ = config.saveAs->data ? config.saveAs->id : qd::RAW_DATA.id;
    // TimestampsType: usingTimeFile, usingEmbeddedTime and slipMessageOnTime; the composer writes heartbeats for
    // MESSAGE only, and none in a blob.
    heartbeats_ = config.time == TapeTime::MESSAGE && !blob_;
    embeddedTime_ = config.time == TapeTime::MESSAGE || config.time == TapeTime::FIELD;
    slipMessageOnTime_ = config.time == TapeTime::MESSAGE || usesTimeFile(config.time);
    timeFile_ = usesTimeFile(config.time);
    nextSplitTime_ = config.split != 0 ? 0 : INT64_MAX;
    described_ = static_cast<unsigned char *>(std::calloc(static_cast<std::size_t>(config_.recordCount), 1));

    if (described_ == nullptr || !reserve(INITIAL_CAPACITY)) {
        error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for the encoder");
        return false;
    }

    return true;
}

bool BinaryEncoder::grow(std::size_t capacity) {
    std::size_t newCapacity = capacity_ * 2;

    if (newCapacity < capacity) {
        newCapacity = capacity;
    }

    auto *grown = static_cast<unsigned char *>(std::realloc(message_, newCapacity));

    if (grown == nullptr) {
        return false;
    }

    message_ = grown;
    capacity_ = newCapacity;
    return true;
}

bool BinaryEncoder::writeBlobRecord(const EncodedRecord &input) {
    // BlobQTPComposer.writeRecordHeader: the record and the symbol of the blob only (the cipher, or the string without
    // one), whose records keep nothing but their fields.
    if (input.record != config_.blobRecord || input.cipher != blobCipher_ ||
        (blobCipher_ == 0 &&
         (input.symbolSize != blobSymbolSize_ || std::memcmp(input.symbol, blobSymbol_, blobSymbolSize_) != 0))) {
        return true;
    }

    const std::size_t start = position_ > TYPE_START + 1 ? position_ : TYPE_START + 1;

    if (!reserve(start + input.fieldsSize)) {
        return false;
    }

    placeRecord(input.record, input.eventTimeSequence);

    if (input.fieldsSize != 0) {
        std::memcpy(message_ + position_, input.fields, input.fieldsSize);
        position_ += input.fieldsSize;
    }

    return true;
}

bool BinaryEncoder::writeRecord(const EncodedRecord &input) {
    if (blob_) {
        return writeBlobRecord(input);
    }

    if (input.removedFields != nullptr && (recordFlags(input.eventFlags) & qd::REMOVE_EVENT) != 0) {
        // BinaryRecordDesc.writeFields with REMOVE_EVENT: the form that keeps only the leading fields and the time.
        EncodedRecord removed = input;
        removed.fields = input.removedFields;
        removed.fieldsSize = input.removedFieldsSize;
        removed.removedFields = nullptr;
        removed.removedFieldsSize = 0;
        return writeRecord(removed);
    }

    const std::int32_t cipher = input.cipher;
    // All the memory first, so that a failure changes nothing: the record goes into the current message or into a
    // new one, after a description of the record in a message of its own.
    const std::size_t recordBound = MAX_FLAGS + (cipher != 0 ? enc::MAX_PENTA : input.symbolSize) +
                                    enc::MAX_COMPACT_INT + 2 * enc::MAX_COMPACT_LONG + input.fieldsSize;
    std::size_t start = position_ > TYPE_START + 1 ? position_ : TYPE_START + 1;

    if (described_[input.record] == 0) {
        const scheme::Record &record = config_.records[input.record];
        std::size_t describeBound = 2 * enc::MAX_COMPACT_INT + utfStringBound(record.name) +
                                    utfStringBound(qd::EVENT_TIME) + utfStringBound(qd::EVENT_SEQUENCE) +
                                    2 * enc::MAX_COMPACT_INT;

        for (std::int32_t i = 0; i < record.fieldCount; i++) {
            describeBound += utfStringBound(record.fields[i].name) + enc::MAX_COMPACT_INT;
        }

        start = position_ > TYPE_START + 1 + describeBound ? position_ : TYPE_START + 1 + describeBound;
    }

    if (!reserve(start + recordBound)) {
        return false;
    }

    // Most records go on with the message, where placeRecord() would change nothing.
    const std::int64_t eventTimeSequence = input.eventTimeSequence;

    if (!inBatch_ || first_ || position_ - payloadStart_ >= COMPOSER_THRESHOLD ||
        eventTimeSequence != lastEventTimeSequence_ ||
        (eventTimeSequence != 0 && lastIncomingTime_ != lastEventTimeMillis_) || described_[input.record] == 0) {
        placeRecord(input.record, eventTimeSequence);
    }

    // BinaryQTPComposer.writeRecordHeader and writeRecordPayload.
    const std::int32_t eventFlags = input.eventFlags & supportedFlags_;
    unsigned char *p = message_ + position_;

    if (eventFlags != 0) {
        if (eventFlags == mruEventFlags_) {
            *p++ = 0xF8;
        } else {
            *p++ = 0xF9;
            p = enc::putCompactInt(p, eventFlags);
            mruEventFlags_ = eventFlags;
        }
    }

    // PentaCodec.WriterImpl.writeSymbol: FF repeats the last symbol of the message. The encoded forms of two symbols
    // without a cipher are equal when the symbols are.
    if (cipher == lastCipher_ &&
        (cipher != 0 || (hasLastSymbol_ && lastSymbolSize_ == input.symbolSize &&
                         enc::equalShort(message_ + lastSymbolOffset_, input.symbol, input.symbolSize)))) {
        *p++ = 0xFF;
    } else if (cipher != 0) {
        p = enc::putPenta(p, cipher);
        lastCipher_ = cipher;
        hasLastSymbol_ = false;
    } else {
        lastSymbolOffset_ = static_cast<std::size_t>(p - message_);
        enc::copyShort(p, input.symbol, input.symbolSize);
        p += input.symbolSize;
        lastCipher_ = 0;
        hasLastSymbol_ = true;
        lastSymbolSize_ = input.symbolSize;
    }

    // The bound has the room of a compact long here (the time fields and the fields follow).
    p = enc::putCompactWide(p, config_.records[input.record].qdId);

    // BinaryRecordDesc.writeFields: the virtual time fields first.
    if (config_.time == TapeTime::FIELD) {
        const std::int64_t timeSequence =
            input.eventTimeSequence != 0 ? input.eventTimeSequence : lastPayloadTimeSequence_;
        p = enc::putCompactLong(p, static_cast<std::int32_t>(static_cast<std::uint64_t>(timeSequence) >> 32));
        p = enc::putCompactLong(p, static_cast<std::int32_t>(static_cast<std::uint32_t>(timeSequence)));
    }

    enc::copyShort(p, input.fields, input.fieldsSize);
    position_ = static_cast<std::size_t>(p - message_) + input.fieldsSize;
    return true;
}

void BinaryEncoder::placeRecord(std::int32_t record, std::int64_t eventTimeSequence) {
    // The record provider of QD checks the capacity of the composer before each record.
    if (!inBatch_) {
        inBatch_ = true;
        first_ = true;
        beginMessage(dataType_);
    } else if (position_ - payloadStart_ >= COMPOSER_THRESHOLD) {
        endBatch();
        inBatch_ = true;
        first_ = true;
        beginMessage(dataType_);
    }

    // FileWriterImpl.TimestampedSink.append.
    if (eventTimeSequence != lastEventTimeSequence_) {
        lastEventTimeSequence_ = eventTimeSequence;
        lastEventTimeMillis_ = enc::millisOfTimeSequence(eventTimeSequence);
    }

    if (eventTimeSequence != 0 && lastIncomingTime_ != lastEventTimeMillis_) {
        lastIncomingTime_ = lastEventTimeMillis_;

        // A new file of a split tape, or a new time in its own message.
        if (lastIncomingTime_ >= nextSplitTime_ || (slipMessageOnTime_ && curTime_ != lastIncomingTime_)) {
            endMessage();
            writeData();
            updateCurTime();
            beginMessage(dataType_);
        }
    } else if (first_) {
        endMessage(); // an empty message collapses
        updateCurTime();
        beginMessage(dataType_);
    }

    first_ = false;

    // AbstractQTPComposer.beginRecord and BinaryQTPComposer.describeRecord (BlobQTPComposer describes none).
    if (described_[record] == 0 && !blob_) {
        endMessage();
        beginMessage(DESCRIBE_RECORDS);
        putDescription(config_.records[record]);
        endMessage();
        beginMessage(dataType_);
        described_[record] = 1;
    }
}

void BinaryEncoder::putDescription(const scheme::Record &record) {
    const bool timeFields = config_.time == TapeTime::FIELD;
    unsigned char *p = message_ + position_;
    p = enc::putCompactInt(p, record.qdId);
    p = putUtfString(p, record.name);
    p = enc::putCompactInt(p, record.fieldCount + (timeFields ? 2 : 0));

    if (timeFields) {
        p = putUtfString(p, qd::EVENT_TIME);
        p = enc::putCompactInt(p, qd::TIME_SECONDS);
        p = putUtfString(p, qd::EVENT_SEQUENCE);
        p = enc::putCompactInt(p, qd::SEQUENCE);
    }

    for (std::int32_t i = 0; i < record.fieldCount; i++) {
        p = putUtfString(p, record.fields[i].name);
        p = enc::putCompactInt(p, record.fields[i].serialType);
    }

    position_ = static_cast<std::size_t>(p - message_);
}

void BinaryEncoder::beginMessage(int type) {
    position_ = TYPE_START;
    message_[position_++] = static_cast<unsigned char>(type);
    payloadStart_ = position_;
    inMessage_ = true;
    // BinaryQTPComposer.writeMessageHeader resets the symbol writer and takes the flags of the message type.
    supportedFlags_ = type == dataType_ ? dataFlags_ : 0;
    lastCipher_ = 0;
    hasLastSymbol_ = false;
    mruEventFlags_ = 1;
}

void BinaryEncoder::endMessage() {
    if (!inMessage_) {
        return;
    }

    inMessage_ = false;

    if (position_ == payloadStart_) {
        return; // an empty message collapses
    }

    if (!headerWritten_) {
        writeHeader();
    }

    if (blob_) {
        // BlobQTPComposer frames nothing: the payload alone.
        put(message_ + payloadStart_, position_ - payloadStart_);
        composed_ = true;
        return;
    }

    const auto body = static_cast<std::int64_t>(position_ - TYPE_START);
    unsigned char length[enc::MAX_COMPACT_LONG];
    const auto lengthSize = static_cast<std::size_t>(enc::putCompactLong(length, body) - length);
    unsigned char *start = message_ + TYPE_START - lengthSize;
    std::memcpy(start, length, lengthSize);
    put(start, lengthSize + static_cast<std::size_t>(body));
    composed_ = true;
}

void BinaryEncoder::put(const unsigned char *data, std::size_t size) {
    config_.output.write(config_.output.context, data, size);
    written_ += size;
}

void BinaryEncoder::writeData() {
    // FileWriterImpl.writeData: the first bytes open the file, and opening it resets lastTime, so the next
    // updateCurTime repeats the heartbeat. With a time file a new time is marked at the position of these bytes (the
    // messages since the last writeData), after the header.
    if (!composed_) {
        return;
    }

    composed_ = false;

    // reopenFilesIfNeeded: the first file (or the first one after an idle close), or a new file of a split tape
    // when the time has reached its next period; updateCurTime() has closed the old one then and the header opened
    // the new one.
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

void BinaryEncoder::writeHeader() {
    // FileWriterImpl.writeHeader: DESCRIBE_PROTOCOL with the properties type, version, opt and time (none for
    // time=none), saveAs to send (FileWriterImpl adds it as the only one) and nothing to receive. A split tape opens
    // its next file first (reopenFiles), whose positions start at 0.
    if (config_.split != 0) {
        config_.files.open(config_.files.context, splitNameTimeOf(curTime_, config_.split, !opened_), config_.clock());
        written_ = 0;
    }

    if (blob_) {
        // FileWriterImpl.writeHeader writes nothing for a bare-bones format.
        headerWritten_ = true;
        dataStart_ = written_;
        return;
    }

    unsigned char payload[1024];
    unsigned char *p = payload;
    *p++ = DESCRIBE_PROTOCOL;
    std::memcpy(p, qtp::PROTOCOL_MAGIC, qtp::PROTOCOL_MAGIC_SIZE);
    p += qtp::PROTOCOL_MAGIC_SIZE;

    if (config_.network) {
        // The properties type, version and opt (opt only when there is one), then what the part sends and what it
        // receives.
        const bool hasOpt = config_.opt[0] != '\0';
        p = enc::putCompactInt(p, hasOpt ? 3 : 2);
        p = putUtfString(p, "type");
        p = putUtfString(p, qtp::PROTOCOL_TYPE);
        p = putUtfString(p, "version");
        p = putUtfString(p, scheme::QD_VERSION);

        if (hasOpt) {
            p = putUtfString(p, "opt");
            p = putUtfString(p, config_.opt);
        }

        p = putMessageList(p, qtp::SEND_MESSAGES, sizeof(qtp::SEND_MESSAGES) / sizeof(qtp::SEND_MESSAGES[0]));
        p = putMessageList(p, qtp::RECEIVE_MESSAGES, sizeof(qtp::RECEIVE_MESSAGES) / sizeof(qtp::RECEIVE_MESSAGES[0]));
    } else {
        p = enc::putCompactInt(p, config_.time == TapeTime::NONE ? 3 : 4);
        p = putUtfString(p, "type");
        p = putUtfString(p, "tape");
        p = putUtfString(p, "version");
        p = putUtfString(p, scheme::QD_VERSION);
        p = putUtfString(p, "opt");
        p = putUtfString(p, config_.opt);

        if (config_.time != TapeTime::NONE) {
            p = putUtfString(p, "time");
            p = putUtfString(p, timeNameOf(config_.time));
        }

        p = putMessageList(p, config_.saveAs, 1);
        p = enc::putCompactInt(p, 0);
    }

    headerWritten_ = true;
    unsigned char length[enc::MAX_COMPACT_LONG];
    const auto body = static_cast<std::size_t>(p - payload);
    const auto lengthSize =
        static_cast<std::size_t>(enc::putCompactLong(length, static_cast<std::int64_t>(body)) - length);
    put(length, lengthSize);
    put(payload, body);
    // The data of the tape starts after the header.
    dataStart_ = written_;
}

void BinaryEncoder::updateCurTime() {
    if (config_.network) {
        return; // no times, and no clock
    }

    // FileWriterImpl.updateCurTime: the time of the last record, else the wall clock; a new time goes to the composer
    // (AbstractQTPComposer.visitHeartbeat), which writes a heartbeat for time=message.
    curTime_ = lastIncomingTime_;

    if (curTime_ == 0) {
        curTime_ = config_.clock();
    }

    if (config_.split != 0 && curTime_ >= nextSplitTime_) {
        resetSession();
    }

    if (embeddedTime_ && curTime_ != lastTime_) {
        lastPayloadTimeSequence_ = enc::timeSequenceOfMillis(curTime_);

        if (heartbeats_) {
            beginMessage(HEARTBEAT);
            unsigned char *p = message_ + position_;
            *p++ = 1; // HeartbeatPayload: the time in milliseconds follows
            p = enc::putCompactLong(p, curTime_);
            position_ = static_cast<std::size_t>(p - message_);
            endMessage();
        }

        lastTime_ = curTime_;
    }
}

void BinaryEncoder::endBatch() {
    if (!inBatch_) {
        return;
    }

    endMessage();
    writeData();
    inBatch_ = false;
}

void BinaryEncoder::resetSession() {
    // AbstractQTPComposer.resetSession at a new period of a split tape: the records are described again, in the next
    // file. The current file ends here: QD writes its footer at the next writeData (reopenFiles), but takes the bytes
    // composed after this point for the new file first, so the old file gets nothing more.
    std::memset(described_, 0, static_cast<std::size_t>(config_.recordCount));
    writeFooter(true);
}

void BinaryEncoder::writeFooter(bool closeFile) {
    // A connection has no end marker.
    if (!headerWritten_ || config_.network) {
        return;
    }

    // composeEmptyHeartbeat; FileWriterImpl.writeFooter writes nothing for a bare-bones format.
    if (!blob_) {
        const unsigned char footer = 0;
        put(&footer, 1);
    }

    if (closeFile) {
        headerWritten_ = false;
        config_.files.close(config_.files.context);
    }
}

void BinaryEncoder::finish() {
    // The sink closes the last file.
    endBatch();
    writeFooter(false);
}

void BinaryEncoder::idleClose() {
    // The session ends with the file; the next record opens a new one, named by its own time.
    resetSession();
    opened_ = false;
    lastTime_ = 0;
}

} // namespace dxfg::tape
