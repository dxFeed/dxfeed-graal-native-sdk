// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_BINARY_ENCODER_HPP
#define DXFG_TAPE_BINARY_ENCODER_HPP

#include "error.hpp"
#include "qd_constants.hpp"
#include "scheme.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace dxfg::tape {

/// Where the encoder puts the bytes of the tape; the call never fails (the file layer keeps its own errors).
struct Output {
    void *context = nullptr;
    void (*write)(void *context, const unsigned char *data, std::size_t size) = nullptr;
};

/// Where the encoder puts the time marks of the time file (time=long and time=text): the time of the data from a
/// position of the tape on, in bytes of the tape from its start (QD's TimestampedPosition).
struct TimeMarks {
    void *context = nullptr;
    void (*mark)(void *context, std::int64_t timeMillis, std::uint64_t position) = nullptr;
};

/// An allocation function shaped as realloc, whose memory free() releases: the seam of the tests on running out of
/// memory, nullptr for realloc.
using Reallocate = void *(*)(void *memory, std::size_t size);

inline void *reallocate(Reallocate function, void *memory, std::size_t size) {
    return function != nullptr ? function(memory, size) : std::realloc(memory, size);
}

/// A record whose symbol and fields are encoded already (the writer encodes them as its calls come): the encoder adds
/// the header and copies them.
struct EncodedRecord {
    /// The number of the record in scheme::RECORDS.
    std::int32_t record = 0;
    /// The event flags as given; the encoder masks them as QD does (see BinaryEncoder::recordFlags()).
    std::int32_t eventFlags = 0;
    /// The time sequence of the event, 0 without a time.
    std::int64_t eventTimeSequence = 0;
    /// The cipher of the symbol (encoding::pentaCipher), or 0 for a symbol written as a string.
    std::int32_t cipher = 0;
    /// A symbol written as a string: FD, its length in UTF-16 units and its CESU-8 bytes (PentaCodec.WriterImpl).
    const unsigned char *symbol = nullptr;
    std::size_t symbolSize = 0;
    /// The fields after the virtual time fields of time=field, encoded: all of them, or with REMOVE_EVENT the leading
    /// "Event..." ones and the time of the record (BinaryRecordDesc.writeFields).
    const unsigned char *fields = nullptr;
    std::size_t fieldsSize = 0;
    /// A record with REMOVE_EVENT for consumers that differ in whether they keep the flag (the parts of a writer of
    /// several parts): `fields` has all the fields, and these the form of REMOVE_EVENT. An encoder whose recordFlags()
    /// keep REMOVE_EVENT writes these; NULL when the record has one form.
    const unsigned char *removedFields = nullptr;
    std::size_t removedFieldsSize = 0;
};

/// RecordCursor.getTime(): the long of the int fields 0 and 1 of QD, 0 for a record without time; valueOf(i) is the
/// value of the field i of the record (an int sign-extended, or a long).
template <typename ValueOf>
std::int64_t recordTime(const scheme::Record &record, ValueOf valueOf) {
    if (!record.hasTime) {
        return 0;
    }

    std::uint32_t high = 0;
    std::uint32_t low = 0;

    for (std::int32_t i = 0; i < record.fieldCount; i++) {
        const scheme::Field &field = record.fields[i];

        if (field.isObject) {
            continue;
        }

        const bool isLong = qd::isLongType(field.serialType);
        const std::int64_t value = valueOf(i);

        if (field.qdIndex == 0) {
            if (isLong) {
                return value;
            }

            high = static_cast<std::uint32_t>(value);
        } else if (field.qdIndex == 1) {
            // The high half of a long field that starts at 1, else the int.
            const auto bits = static_cast<std::uint64_t>(value);
            low = static_cast<std::uint32_t>(isLong ? bits >> 32 : bits);
        }
    }

    return static_cast<std::int64_t>(static_cast<std::uint64_t>(high) << 32 | low);
}

/// How the times of the records go into the tape (QD TimestampsType): heartbeat messages, nothing, the virtual
/// fields EventTime and EventSequence in front of the fields of each record, or the lines of a time file next to the
/// tape with the time in milliseconds (LONG) or as text (TEXT).
enum class TapeTime : std::uint8_t { MESSAGE, NONE, FIELD, LONG, TEXT };

/// Whether the times go into a time file (TimestampsType.isUsingTimeFile).
constexpr bool usesTimeFile(TapeTime time) {
    return time == TapeTime::LONG || time == TapeTime::TEXT;
}

/// The value of the property "time" of the header (TimestampsType.toString() in lower case); NONE has none.
constexpr const char *timeNameOf(TapeTime time) {
    return time == TapeTime::MESSAGE ? "message"
           : time == TapeTime::FIELD ? "field"
           : time == TapeTime::LONG  ? "long"
           : time == TapeTime::TEXT  ? "text"
                                     : "none";
}

/// The number of the virtual time fields (EventTime and EventSequence) in front of the fields of a record.
constexpr std::int32_t virtualFieldCountOf(TapeTime time) {
    return time == TapeTime::FIELD ? 2 : 0;
}

/// The files of a split tape as the encoders turn them (FileWriterImpl.reopenFiles and closeCurrentFiles): a file
/// opens before its header and closes after its footer.
struct SplitFileCalls {
    void *context = nullptr;
    /// A new file, named by a time (TimestampedFilenameFilter.getPathForTime); the clock dates the entry of a zip file.
    void (*open)(void *context, std::int64_t nameTime, std::int64_t clockMillis) = nullptr;
    /// The end of the file, after its footer.
    void (*close)(void *context) = nullptr;
};

/// FileWriterImpl.reopenFilesIfNeeded: the end of the period of a split tape that holds a time, with the long
/// arithmetic of Java (it wraps around).
inline std::int64_t nextSplitTimeOf(std::int64_t time, std::int64_t split) {
    return static_cast<std::int64_t>((static_cast<std::uint64_t>(time / split) + 1) * static_cast<std::uint64_t>(split));
}

/// The time that names the file of a split tape opened at a time: the time itself for the first file (and the first
/// one after an idle close), else the start of its period (FileWriterImpl.reopenFilesIfNeeded).
inline std::int64_t splitNameTimeOf(std::int64_t time, std::int64_t split, bool first) {
    return first ? time
                 : static_cast<std::int64_t>(static_cast<std::uint64_t>(nextSplitTimeOf(time, split)) -
                                             static_cast<std::uint64_t>(split));
}

/// The binary QTP format of a QD tape, byte for byte as QD's FileWriterImpl with BinaryQTPComposer writes it: the
/// header (DESCRIBE_PROTOCOL) in front of the first message, DESCRIBE_RECORDS before the first record of each record,
/// data messages (RAW_DATA, or the data type of saveAs) ended at the end of a batch or before a record once 8000 bytes
/// are composed, heartbeats by the time rules of FileWriterImpl and the empty heartbeat as the footer.
class BinaryEncoder {
  public:
    struct Config {
        TapeTime time = TapeTime::MESSAGE;
        /// The value of the property "opt" of the header ("hs" or empty); "hs" lets the event flags through.
        const char *opt = "hs";
        /// The option saveAs: the message type that the header names to send, and the type of the data messages if it
        /// is a data type (FileWriterImpl.visitData), else they stay RAW_DATA.
        const qd::MessageType *saveAs = &qd::RAW_DATA;
        /// The records of the scheme of the tape (scheme::recordsOf() or a scheme built at run time) and their count.
        const scheme::Record *records = scheme::RECORDS;
        std::int32_t recordCount = scheme::RECORD_COUNT;
        Output output;
        /// The wall clock in milliseconds, read when a batch has no time (FileWriterImpl.updateCurTime).
        std::int64_t (*clock)() = nullptr;
        /// The time marks of time=long and time=text.
        TimeMarks timeMarks;
        /// The period of the files of a split tape in milliseconds, 0 for a tape of one file, and its files.
        std::int64_t split = 0;
        SplitFileCalls files;
        /// The header of a network part (a connection of QTP) instead of that of a tape: DESCRIBE_PROTOCOL of type
        /// "qtp" that sends RAW_DATA and receives the subscription messages (qtp_session.hpp), no times (time, saveAs
        /// and split are ignored: the encoder works as for time=none and saveAs=RAW_DATA), no heartbeats, no footer
        /// and no clock needed. The data messages and the descriptions of the records are those of a tape. One encoder
        /// serves one connection: take a new one, or init() again, for the next, so that the records are described
        /// again and the symbol state starts over. The property "opt" is left out of the header when it is empty.
        bool network = false;
        /// The blob format (format=blob:<record>:<symbol>, BlobQTPComposer of QD): the number of the record in records,
        /// -1 for the binary format, and the symbol (UTF-8, valid; the encoder keeps it encoded). A blob tape holds the
        /// encoded fields of the records of that record and symbol and nothing else: no header, footer, heartbeats,
        /// descriptions of the records or framing of the messages, and of each record no event flags, symbol, record
        /// id or time fields (time=field adds none). The times still end messages and mark the time file (time=long,
        /// time=text) as in the binary format. The records of other records or symbols are skipped (QD fails the
        /// batch on them). The data type is RAW_DATA or HISTORY_DATA and the tape is not split (the writer checks).
        std::int32_t blobRecord = -1;
        const char *blobSymbol = nullptr;
        std::size_t blobSymbolSize = 0;
    };

    BinaryEncoder() = default;
    BinaryEncoder(const BinaryEncoder &) = delete;
    BinaryEncoder &operator=(const BinaryEncoder &) = delete;
    ~BinaryEncoder();

    bool init(const Config &config, Error &error);

    /// Writes a record whose symbol and fields are encoded; false (out of memory) leaves the tape and the state as
    /// they were.
    bool writeRecord(const EncodedRecord &record);

    /// The event flags that a record keeps in the tape: with the option "hs" those of EventFlag for a data message
    /// type (the same for each of them), else none.
    std::int32_t recordFlags(std::int32_t eventFlags) const {
        return eventFlags & dataFlags_;
    }

    /// The network mode: writes the header now, not with the first data, so that the peer learns what the part receives
    /// (the subscription messages) before there is anything to send. Does nothing once the header is written, and in the
    /// mode of a tape.
    void writeNetworkHeader() {
        if (config_.network && !headerWritten_) {
            writeHeader();
        }
    }

    /// The end of a batch (one FileWriterImpl.visitData): the open data message goes to the output.
    void endBatch();

    /// The end of the tape: the batch ends and the footer follows the header. In the network mode the batch ends and
    /// nothing follows (the connection has no end marker).
    void finish();

    /// The idle close of a split tape between batches (FileWriterImpl.FlushThread): the footer and the end of the file.
    /// Unlike QD, the next file starts a new session (its records described again and the time repeated), as each
    /// file after a crossing does.
    void idleClose();

    /// The number of the fields of a record in the tape: the virtual time fields of time=field and its own fields.
    std::int32_t virtualFieldCount() const {
        return virtualFieldCountOf(config_.time);
    }

  private:
    bool reserve(std::size_t capacity) {
        return capacity <= capacity_ || grow(capacity);
    }

    bool grow(std::size_t capacity);
    bool writeBlobRecord(const EncodedRecord &input);
    void placeRecord(std::int32_t record, std::int64_t eventTimeSequence);
    void beginMessage(int type);
    void endMessage();
    void writeData();
    void writeHeader();
    void updateCurTime();
    void resetSession();
    void writeFooter(bool closeFile);
    void putDescription(const scheme::Record &record);
    void put(const unsigned char *data, std::size_t size);

    Config config_;
    // The blob format, and its symbol as EncodedRecord has it: the cipher, else FD, the length and the CESU-8 bytes.
    bool blob_ = false;
    std::int32_t blobCipher_ = 0;
    unsigned char *blobSymbol_ = nullptr;
    std::size_t blobSymbolSize_ = 0;
    bool historySnapshot_ = true;
    bool heartbeats_ = true;
    bool embeddedTime_ = true;
    bool slipMessageOnTime_ = true;
    bool timeFile_ = false;
    std::int32_t dataFlags_ = 0;
    // The type id of the data messages: RAW_DATA, or saveAs if it is a data type.
    int dataType_ = qd::RAW_DATA.id;
    // The message being composed; its type id starts at TYPE_START, after room for its length.
    unsigned char *message_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t position_ = 0;
    std::size_t payloadStart_ = 0;
    bool inMessage_ = false;
    std::int32_t supportedFlags_ = 0;
    // The symbol writer (PentaCodec.WriterImpl), reset at every message: the last symbol written as a string is the
    // encoded one at lastSymbolOffset_ in the message.
    std::int32_t lastCipher_ = 0;
    std::int32_t mruEventFlags_ = 1;
    std::size_t lastSymbolOffset_ = 0;
    std::size_t lastSymbolSize_ = 0;
    bool hasLastSymbol_ = false;
    // Records described in the tape so far, by the number of scheme::RECORDS.
    unsigned char *described_ = nullptr;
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
    // FileWriterImpl.nextSplitTime: 0 for a split tape before its first file, Long.MAX_VALUE for a tape of one file.
    std::int64_t nextSplitTime_ = INT64_MAX;
    // The bytes put to the output, and their number at the start of the data of the next writeData() (the position
    // of FileWriterImpl, whose time mark it writes).
    std::uint64_t written_ = 0;
    std::uint64_t dataStart_ = 0;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_BINARY_ENCODER_HPP
