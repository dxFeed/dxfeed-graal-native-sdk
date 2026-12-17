// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_WRITER_HPP
#define DXFG_TAPE_WRITER_HPP

#include "binary_encoder.hpp"
#include "decimal.hpp"
#include "dxfg_v4_qtp_writer.h"
#include "dxfg_v4_tape.h"
#include "encoding.hpp"
#include "error.hpp"
#include "file_sink.hpp"
#include "net_address.hpp"
#include "net_part.hpp"
#include "qd_constants.hpp"
#include "scheme_builder.hpp"
#include "text_encoder.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(__GNUC__) || defined(__clang__)
#    define DXFG_TAPE_LIKELY(condition) __builtin_expect(!!(condition), 1)
#else
#    define DXFG_TAPE_LIKELY(condition) (condition)
#endif

namespace dxfg::tape {

/// The format of a tape (QD's FileFormat): binary, text, csv (the text of TextDelimiters.COMMA_SEPARATED, without a
/// header, footer, heartbeats or message types) or blob (the fields of one record of one symbol, BlobQTPComposer).
enum class Format : std::uint8_t { BINARY, TEXT, CSV, BLOB };

/// Whether the format is a text one, whose records the writer formats as text (text and csv).
constexpr bool isTextFormat(Format format) {
    return format == Format::TEXT || format == Format::CSV;
}

enum class TimeMode : std::uint8_t { DEFAULT, MESSAGE, NONE, FIELD, LONG, TEXT };

/// The options of a tape address.
struct Options {
    static constexpr int OPT_SIZE = 8;

    Format format = Format::BINARY;
    /// The record and the symbol of format=blob:<record>:<symbol>, in the address until the tape opens (it resolves
    /// them and clears these).
    const char *blobRecord = nullptr;
    std::size_t blobRecordSize = 0;
    const char *blobSymbol = nullptr;
    std::size_t blobSymbolSize = 0;
    TimeMode time = TimeMode::DEFAULT;
    /// Whether "opt" is given, and its value: "hs" or empty.
    bool optGiven = false;
    char opt[OPT_SIZE] = {};
    /// "dxscheme.bat": whether it is given, and the precision of the Bid and Ask times of the scheme.
    bool bidAskTimeGiven = false;
    scheme::BidAskTime bidAskTime = scheme::BidAskTime::SECONDS;
    /// "saveAs": the message type that the header names, and the type of the data messages if it is a data type.
    const qd::MessageType *saveAs = &qd::RAW_DATA;
    /// "compression": whether it is given, and its kind and level; else the extension of the file tells the kind.
    bool compressionGiven = false;
    Compression compression = Compression::NONE;
    int compressionLevel = -1;
    /// "split": the period of the files of a split tape in milliseconds, 0 for none; UNLIMITED for "inf".
    std::int64_t split = 0;
    /// "tmpDir": the directory of the files while they are written (trimmed), empty for none.
    const char *tmpDir = nullptr;
    std::size_t tmpDirSize = 0;
    /// "storageTime" and "storageSize": the retention of the files of a split tape, UNLIMITED for none.
    std::int64_t storageTime = INT64_MAX;
    std::int64_t storageSize = INT64_MAX;
    /// "bufferSize" of a network part: the size of its ring in bytes, 0 for the default.
    std::size_t bufferSize = 0;
};

/// Parses a tape address: an optional "tape:" prefix, the file name and the options in square brackets at its end.
/// On success path gets the file name allocated with malloc (the caller frees it). With network, it parses a network
/// part instead: "host:port" or ":port" (into path) and its options, bufferSize and dxscheme.bat.
bool parseAddress(const char *address, char *&path, Options &options, Error &error, bool network = false);

/// The settings of a writer that only the tests change.
struct WriterConfig {
    /// The size of each of the two buffers of the file, 0 for the default.
    std::size_t bufferSize = 0;
    /// The seam on the file layer: before the bytes of the tape are written (or compressed).
    WriteHook hook;
    /// The seam on the file: before each write to it, compressed or not.
    WriteHook fileHook;
    /// The seam on the time file of time=long and time=text: before each write to it, compressed or not.
    WriteHook timeFileHook;
    /// The wall clock in milliseconds, nullptr for the clock of the system.
    std::int64_t (*clock)() = nullptr;
    /// The allocations after the open (the stage of a long record, the encoder of the text format and its file
    /// thread, the compression), nullptr for realloc.
    Reallocate reallocate = nullptr;
    /// The longest wait of compressed bytes for their flush to the file in milliseconds, 0 for a second (as QD).
    std::int64_t syncFlushMillis = 0;
    /// The seams of a split tape: the clock of the idle close (one that only goes forward, in milliseconds), how often
    /// the file thread checks it (0 for a second), and the move from tmpDir by a copy and a delete. The retention
    /// reads the wall clock (clock).
    std::int64_t (*idleClock)() = nullptr;
    std::int64_t idleCheckMillis = 0;
    bool moveByCopy = false;
    /// The times of the network parts, nullptr for those of QD.
    const NetPartTiming *netTiming = nullptr;
};

struct TapePart;

/// A writer of an address of one or more parts: one tape is its own (the first text tape, else the first tape), each
/// record goes to the other tapes and to the network parts too. It is allocated with malloc and constructed in place,
/// so the writer needs no C++ runtime library (operator new lives there). Each function that returns int32_t returns
/// DXFG_EXECUTE_SUCCESSFULLY, DXFG_EXECUTE_FAIL with the error in error(), or a documented positive code.
///
/// The calls of a record encode it as they come, into the stage: the symbol first, then each field set in the order
/// of the record, so that the end of the record only adds the header and copies the bytes into the message. The
/// common calls are inline (the exported functions call them), the rest is in writer.cpp. A field set out of order
/// (or twice) turns the record to the stored form: the values are kept by field and encoded at the end of the record.
/// A record of the text format takes the same calls with its symbol and strings as given (UTF-8): the values are kept
/// by field either way (the bytes staged in order are not used), and its end packs them into a frame
/// (text_frames.hpp) that the file thread formats with the TextEncoder; the binary one goes to the BinaryEncoder.
/// A writer with a text tape and other parts takes the calls as for text: the frame goes to each text tape, and the
/// end of a record encodes the binary form from the values for the binary tapes and the network parts.
class Writer {
  public:
    /// Opens a writer of the address; with a scheme, the writer writes its records (a copy of it, frozen now) instead
    /// of those of the default scheme.
    static Writer *open(const char *address, Error &error, const WriterConfig *config = nullptr,
                        const SchemeBuilder *scheme = nullptr);
    static void release(Writer *writer);

    int32_t close();

    /// dxfg_v4_qtp_writer_get_record_count() and the next ones: the records of the scheme of the writer and their
    /// fields, numbered as the setters of this writer number them (the virtual time fields of time=field first).
    int32_t getRecordCount(int32_t *count);
    int32_t getRecordName(int32_t record, const char **name);
    int32_t findRecord(const char *name, int32_t *record);
    int32_t getFieldCount(int32_t record, int32_t *count);
    int32_t getFieldName(int32_t record, int32_t field, const char **name);

    int32_t findField(int32_t record, const char *name, int32_t *field);

    /// dxfg_v4_tape_writer_find_fields(): findField() of each name, -1 for a name that is not a field.
    int32_t findFields(int32_t record, const char *const *names, int32_t count, int32_t *fields);

    /// dxfg_v4_tape_writer_get_field_serial_type(): the serial type of a field numbered for this writer.
    int32_t fieldSerialType(int32_t record, int32_t field, int32_t *serialType);

    DXFG_TAPE_INLINE int32_t beginRecord(int32_t record, const char *symbol, int32_t symbolLength, int32_t eventFlags,
                        int64_t timeMillis) {
        const auto size = static_cast<std::uint32_t>(symbolLength);

        if (DXFG_TAPE_LIKELY(state_ == State::IDLE && static_cast<std::uint32_t>(record) < recordCount_ &&
                             size <= FAST_SYMBOL_SIZE && (symbol != nullptr || size == 0) && !sink_.failed()) &&
            DXFG_TAPE_LIKELY(binary_ ? stageSymbol(symbol, size)
                                     : (textRecords_[record] & TEXT_HAS_BYTES) == 0 && stageTextSymbol(symbol, size))) {
            openRecord(record, eventFlags, timeMillis);
            return DXFG_TAPE_SUCCESS;
        }

        return beginRecordSlow(record, symbol, symbolLength, eventFlags, timeMillis);
    }

    DXFG_TAPE_INLINE int32_t setInt(int32_t field, int32_t value) {
        const auto index = static_cast<std::uint32_t>(field);

        if (DXFG_TAPE_LIKELY(index == next_ && !sink_.failed())) {
            const FieldInfo info = fields_[index];

            if (DXFG_TAPE_LIKELY((info.setters & SET_INT) != 0)) {
                unsigned char *p = stage_ + stageSize_;

                if (info.kind <= Kind::SHORT_STRING) {
                    p = encoding::putCompactWide(p, value);
                } else if (info.kind == Kind::UTF_CHAR && static_cast<std::uint32_t>(value) <= 0x7F) {
                    *p++ = static_cast<unsigned char>(value); // an ASCII char; the others take the slow path
                } else {
                    return setSlow(field, value, Setter::INT);
                }

                values_[index] = value;
                stageSize_ = static_cast<std::size_t>(p - stage_);
                next_ = index + 1;
                return DXFG_TAPE_SUCCESS;
            }
        }

        return setSlow(field, value, Setter::INT);
    }

    DXFG_TAPE_INLINE int32_t setLong(int32_t field, int64_t value) {
        return setLongField(field, value, SET_LONG, Setter::LONG);
    }

    DXFG_TAPE_INLINE int32_t setWideDecimal(int32_t field, int64_t raw) {
        return setLongField(field, raw, SET_WIDE_DECIMAL, Setter::WIDE_DECIMAL);
    }

    /// A WIDE_DECIMAL field from WideDecimal.composeWide(value), a DECIMAL one from Decimal.compose(value), as QD
    /// rounds them; in order inline as setWideDecimal() and setInt(), else by setDoubleSlow().
    DXFG_TAPE_INLINE int32_t setDouble(int32_t field, double value) {
        const auto index = static_cast<std::uint32_t>(field);

        if (DXFG_TAPE_LIKELY(index == next_ && !sink_.failed())) {
            const std::uint8_t setters = fields_[index].setters;

            if (DXFG_TAPE_LIKELY((setters & SET_WIDE_DECIMAL) != 0)) {
                return setLongField(field, decimal::composeWide(value), SET_WIDE_DECIMAL, Setter::WIDE_DECIMAL);
            }

            if ((setters & SET_DECIMAL) != 0) {
                return setInt(field, decimal::composeDecimal(value));
            }
        }

        return setDoubleSlow(field, value);
    }

    int32_t setString(int32_t field, const char *value, int32_t length);

    /// dxfg_v4_tape_writer_set_bytes(): a SERIAL_OBJECT field from the bytes of the serialized object
    /// (Marshalled.getBytes()), written as IOUtil.writeByteArray writes them; NULL data is the null object.
    int32_t setBytes(int32_t field, const void *data, int32_t size);

    DXFG_TAPE_INLINE int32_t endRecord() {
        if (DXFG_TAPE_LIKELY(next_ != NO_FIELD && binary_ && (eventFlags_ & removeEvent_) == 0 && !sink_.failed())) {
            // The fields that are not set: 0, a null string or a null object (-1) for a string or bytes.
            unsigned char *p = stage_ + stageSize_;

            for (auto i = static_cast<std::uint32_t>(next_); i < fieldEnd_; i++) {
                *p++ = isArray(fields_[i].kind) ? qd::NULL_STRING_BYTE : 0x00;
            }

            stageSize_ = static_cast<std::size_t>(p - stage_);
            return writeStaged(fieldStart_);
        }

        if (DXFG_TAPE_LIKELY(!binary_ && next_ != NO_FIELD && !sink_.failed())) {
            return writeText();
        }

        return endRecordSlow();
    }

    int32_t endBatch();

    /// dxfg_v4_tape_writer_write_batch(): the calls of each record, then endBatch(). The errors and the failed count
    /// may be NULL.
    int32_t writeBatch(const dxfg_v4_qtp_record_t *records, int32_t count, int32_t *errors, int32_t *failedCount);

    const Error &error() const {
        return error_;
    }

    /// The parts of the writer in the order of its address (dxfg_v4_qtp_writer_get_part_count() and the next ones);
    /// these may be called from any thread while the writer is not released.
    int32_t partCount() const {
        return partCount_;
    }

    bool partStatus(int32_t part, dxfg_v4_qtp_part_status_t &status) const;
    bool partError(int32_t part, Error &error) const;

  private:
    // OUTSIDE_BATCH: a split tape between batches, where the file thread may close an idle file (FileSink::enterBatch()
    // and leaveBatch()); the first record of a batch enters it through the slow path, otherwise it is IDLE.
    enum class State : std::uint8_t { IDLE, IN_RECORD, FAILED, CLOSED, OUTSIDE_BATCH };

    // The kind of a call that sets a field.
    enum class Setter : std::uint8_t { INT, LONG, WIDE_DECIMAL, STRING, DOUBLE, BYTES };

    // How a field is encoded: a compact number (a SHORT_STRING too, which a string can also set), a UTF char, a char
    // array, a byte array (a SERIAL_OBJECT), one of the virtual time fields of time=field (not encoded with the
    // fields), or the DECIMAL field Shares of the record Profile in the binary format, which QD writes converted
    // (decimal::decimalToShares) and keeps as it is for the text format. NUMBER and SHORT_STRING come first: the
    // inline setInt() takes them by one comparison.
    enum class Kind : std::uint8_t { NUMBER, SHORT_STRING, UTF_CHAR, CHAR_ARRAY, BYTE_ARRAY, VIRTUAL, SHARES };

    // A char array or a byte array: the compact length (-1 for null) and the bytes, staged by the setter.
    static constexpr bool isArray(Kind kind) {
        return kind == Kind::CHAR_ARRAY || kind == Kind::BYTE_ARRAY;
    }

    // The setters that a field takes.
    static constexpr std::uint8_t SET_INT = 1;
    static constexpr std::uint8_t SET_LONG = 2;
    static constexpr std::uint8_t SET_WIDE_DECIMAL = 4;
    static constexpr std::uint8_t SET_STRING = 8;
    // A DECIMAL field: an int sets its raw value, a double goes through Decimal.compose (a WIDE_DECIMAL field takes a
    // double by SET_WIDE_DECIMAL).
    static constexpr std::uint8_t SET_DECIMAL = 16;
    static constexpr std::uint8_t SET_BYTES = 32;

    // The fields of a record of a text tape: string fields; bytes (a SERIAL_OBJECT field), which a text tape rejects,
    // as it would need the text of the object (QD writes Java's deepToString of it).
    static constexpr unsigned char TEXT_HAS_STRINGS = 1;
    static constexpr unsigned char TEXT_HAS_BYTES = 2;

    struct FieldInfo {
        Kind kind;
        std::uint8_t setters;
    };

    // The fields of a record for the writer (with the virtual ones first) at fieldStart in fieldInfo_, then a field
    // that no setter takes (the end).
    struct RecordInfo {
        std::uint32_t fieldStart;
        std::uint16_t fieldEnd;
        std::uint16_t eventFieldEnd;
    };

    static constexpr int32_t DXFG_TAPE_SUCCESS = 0;
    // Wider than a field index, so that no index (not even that of the field -1) matches it.
    static constexpr std::uint64_t NO_FIELD = ~std::uint64_t{0};
    // The longest symbol that beginRecord() stages without the slow path; the stage always has room for it.
    static constexpr std::uint32_t FAST_SYMBOL_SIZE = 256;
    // The room of the stage for the end of a record (the time of the record of REMOVE_EVENT), with slack.
    static constexpr std::size_t STAGE_TAIL = 32;
    static constexpr std::size_t NULL_STRING = SIZE_MAX;

    Writer() = default;
    ~Writer();

    // A part of the address: the writer's own tape (sink_ and encoder_ or textEncoder_: tape and net are NULL), another
    // tape or a network part.
    struct Part {
        int32_t kind;
        TapePart *tape;
        NetPart *net;
    };

    bool openParts(const RawArray<AddressPart> &list, const WriterConfig &config, bool runtimeScheme, Error &error);
    void abandonOpen();
    bool init(const char *path, const Options &options, const WriterConfig &config, Error &error);
    int32_t writeParts(const EncodedRecord &record);
    int32_t writeOtherParts(const EncodedRecord &record, bool encoded);
    int32_t writeTextParts(const unsigned char *frame, std::size_t size, const unsigned char *header);
    int32_t writeBinaryParts();
    unsigned char *putBinaryFields(unsigned char *p, std::uint32_t begin, std::uint32_t end) const;
    bool extraTapeFailed();
    void enterBatches();
    void closeParts(bool &failed);

    // The virtual time fields of time=field come first in the fields of a writer.
    int32_t virtualFieldCount() const {
        return virtualFieldCountOf(time_);
    }

    DXFG_TAPE_INLINE int32_t setLongField(int32_t field, int64_t value, std::uint8_t setter, Setter kind) {
        const auto index = static_cast<std::uint32_t>(field);

        if (DXFG_TAPE_LIKELY(index == next_ && !sink_.failed() && (fields_[index].setters & setter) != 0)) {
            values_[index] = value;
            stageSize_ = static_cast<std::size_t>(encoding::putCompactWide(stage_ + stageSize_, value) - stage_);
            next_ = index + 1;
            return DXFG_TAPE_SUCCESS;
        }

        return setSlow(field, value, kind);
    }

    // Stages the symbol when it has a cipher or is ASCII: FD, the length and the chars (CESU-8 of ASCII is ASCII).
    DXFG_TAPE_INLINE bool stageSymbol(const char *symbol, std::uint32_t size) {
        const std::int32_t cipher = size <= 7 ? encoding::pentaCipher(symbol, size) : 0;
        cipher_ = cipher;

        if (cipher != 0) {
            stageSize_ = 0;
            return true;
        }

        unsigned char *p = stage_;
        *p++ = 0xFD;
        p = encoding::putCompactInt(p, static_cast<std::int32_t>(size));
        stageSize_ = static_cast<std::size_t>(p - stage_) + size;
        return encoding::copyAscii(p, symbol, size);
    }

    // The text format: stages an ASCII symbol as it is (the frame carries its UTF-8 to the TextEncoder).
    DXFG_TAPE_INLINE bool stageTextSymbol(const char *symbol, std::uint32_t size) {
        cipher_ = 0;
        stageSize_ = size;
        return encoding::copyAscii(stage_, symbol, size);
    }

    DXFG_TAPE_INLINE void openRecord(int32_t record, int32_t eventFlags, int64_t timeMillis) {
        const RecordInfo &info = records_[record];
        record_ = record;
        eventFlags_ = eventFlags;
        timeMillis_ = timeMillis;
        fields_ = fieldInfo_ + info.fieldStart;
        fieldEnd_ = info.fieldEnd;
        eventFieldEnd_ = info.eventFieldEnd;
        fieldStart_ = stageSize_;
        recordFailed_ = false;
        direct_ = true;
        state_ = State::IN_RECORD;

        if (time_ == TapeTime::FIELD) {
            // time=field: the virtual fields start with the time of the record (TimeSequenceUtil).
            eventTime_ = encoding::secondsOf(timeMillis);
            eventSequence_ = encoding::millisOf(timeMillis) << 22;
            next_ = 2;
        } else {
            next_ = 0;
        }
    }

    // The time sequence of the event: from the virtual fields with time=field, else from the time of the record.
    int64_t eventTimeSequence() {
        if (time_ == TapeTime::FIELD) {
            return encoding::timeSequence(eventTime_, eventSequence_);
        }

        if (timeMillis_ != lastTimeMillis_) {
            lastTimeMillis_ = timeMillis_;
            lastTimeSequence_ = timeMillis_ != 0 ? encoding::timeSequenceOfMillis(timeMillis_) : 0;
        }

        return lastTimeSequence_;
    }

    // Writes the open record: the symbol at the start of the stage, the fields from fieldsStart to fieldsEnd (the end
    // of the stage by default), and from fieldsEnd to the end of the stage the form of REMOVE_EVENT for the parts that
    // keep the flag (EncodedRecord::removedFields).
    int32_t writeStaged(std::size_t fieldsStart, std::size_t fieldsEnd = SIZE_MAX) {
        state_ = State::IDLE;
        next_ = NO_FIELD;
        EncodedRecord record;
        record.record = record_;
        record.eventFlags = eventFlags_;
        record.eventTimeSequence = eventTimeSequence();
        record.cipher = cipher_;
        record.symbol = stage_;
        record.symbolSize = cipher_ != 0 ? 0 : fieldStart_;
        record.fields = stage_ + fieldsStart;

        if (DXFG_TAPE_LIKELY(fieldsEnd == SIZE_MAX)) {
            record.fieldsSize = stageSize_ - fieldsStart;
        } else {
            record.fieldsSize = fieldsEnd - fieldsStart;
            record.removedFields = stage_ + fieldsEnd;
            record.removedFieldsSize = stageSize_ - fieldsEnd;
        }

        // One tape: the encoder of the tape; several parts or a network one: each of them.
        if (DXFG_TAPE_LIKELY(!fanOut_)) {
            if (DXFG_TAPE_LIKELY(encoder_.writeRecord(record))) {
                return DXFG_TAPE_SUCCESS;
            }

            return failEncode();
        }

        return writeParts(record);
    }

#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    int32_t fail(int32_t code, const char *format, ...);

    bool checkIo();
    int32_t checkCall(const char *call, bool inRecord);
    int32_t failRecord();
    int32_t failEncode();
    int32_t prepareField(int32_t field, Setter setter, Kind &kind);
    int32_t beginRecordSlow(int32_t record, const char *symbol, int32_t symbolLength, int32_t eventFlags,
                            int64_t timeMillis);
    int32_t setSlow(int32_t field, int64_t value, Setter setter);
    int32_t setDoubleSlow(int32_t field, double value);
    int32_t fieldNumber(int32_t record, const char *name) const;
    int32_t storeValue(std::uint32_t field, int64_t value);
    void toStored();
    bool reserveStage(std::size_t size);
    int32_t endRecordSlow();
    // The stored form of the fields begin to end, and the time of a record of REMOVE_EVENT, at p in the stage.
    unsigned char *putStored(unsigned char *p, std::uint32_t begin, std::uint32_t end) const;
    unsigned char *putRecordTime(unsigned char *p, std::uint32_t virtualCount) const;
    int32_t writeText();
    void writeTextSlow(FileSink &sink, const unsigned char *header, std::size_t fieldCount, std::size_t virtualCount);
    void sampleClock();
    void leaveRecord(State state);
    int32_t writeBatchRecord(const dxfg_v4_qtp_record_t &record, int32_t stride);
    int32_t setValueSlow(int32_t field, const dxfg_v4_qtp_value_t &value);

    // A value of a batch (field below fieldEnd_): a number by the inline setters, the null string of a zeroed slot in
    // order inline too (as setString with NULL), the rest by setValueSlow.
    DXFG_TAPE_INLINE int32_t setValue(int32_t field, const dxfg_v4_qtp_value_t &value) {
        const auto index = static_cast<std::uint32_t>(field);

        if (DXFG_TAPE_LIKELY(value.string == nullptr)) {
            const FieldInfo info = fields_[index];

            if ((info.setters & SET_LONG) != 0) {
                return setLong(field, value.value);
            }

            if (isArray(info.kind)) {
                if (DXFG_TAPE_LIKELY(value.value == 0 && index == next_ && !sink_.failed())) {
                    stringOffsets_[index] = NULL_STRING;
                    stage_[stageSize_++] = qd::NULL_STRING_BYTE;
                    next_ = index + 1;
                    return DXFG_TAPE_SUCCESS;
                }
            } else if (DXFG_TAPE_LIKELY(value.value == static_cast<int32_t>(value.value))) {
                return setInt(field, static_cast<int32_t>(value.value));
            }
        }

        return setValueSlow(field, value);
    }

    // The fast path of the calls inside a record (keep these together): the field that the next set may encode in
    // order, NO_FIELD when the calls go to the slow path (no record open, the stored form, a failed call).
    std::uint64_t next_ = NO_FIELD;
    std::uint32_t fieldEnd_ = 0;
    std::uint32_t eventFieldEnd_ = 0;
    int32_t eventFlags_ = 0;
    // The stage of the open record: the symbol (when it has no cipher; its UTF-8 for text) up to fieldStart_, the
    // fields after it.
    unsigned char *stage_ = nullptr;
    std::size_t stageSize_ = 0;
    std::size_t fieldStart_ = 0;
    const FieldInfo *fields_ = nullptr;
    // The values of the fields set (by the number of the writer): an int sign-extended, a long, a char.
    int64_t *values_ = nullptr;
    State state_ = State::IDLE;
    bool binary_ = false;
    bool recordFailed_ = false;
    // Whether the fields of the open record are encoded in order in the stage, else stored by field.
    bool direct_ = false;
    TapeTime time_ = TapeTime::MESSAGE;
    std::uint32_t recordCount_ = 0;
    int32_t record_ = 0;
    int32_t cipher_ = 0;
    int64_t timeMillis_ = 0;
    int32_t eventTime_ = 0;
    int32_t eventSequence_ = 0;
    int64_t lastTimeMillis_ = 0;
    int64_t lastTimeSequence_ = 0;
    std::size_t stageCapacity_ = 0;
    // The strings set: where their encoded bytes (the UTF-8 ones for text) are in the stage and their size,
    // NULL_STRING for null.
    std::size_t *stringOffsets_ = nullptr;
    std::size_t *stringSizes_ = nullptr;
    // The records of the scheme of the writer (the default one by dxscheme.bat, or the frozen copy of a scheme built at
    // run time, which ownedScheme_ holds), and the writer's tables of their fields.
    const scheme::Record *scheme_ = scheme::RECORDS;
    int32_t schemeCount_ = scheme::RECORD_COUNT;
    FrozenScheme ownedScheme_;
    const RecordInfo *records_ = nullptr;
    const FieldInfo *fieldInfo_ = nullptr;
    void *tables_ = nullptr;
    std::size_t maxFieldEnd_ = 0;
    Reallocate reallocate_ = nullptr;
    // The text format: the fields of a record (by its number), TEXT_HAS_STRINGS and TEXT_HAS_BYTES, and the slots of a
    // record frame that does not fit the buffer of the sink.
    unsigned char *textRecords_ = nullptr;
    std::int64_t *frameSlots_ = nullptr;
    // The wall clock, and the samples of it that the file thread takes (FileWriterImpl.updateCurTime reads it where
    // the time of the last record is 0): that time as the encoder will have it, the bytes of frames since the last
    // sample, whether the batch needs a sample, whether a record was written since the end of the last batch.
    std::int64_t (*clock_)() = nullptr;
    std::int64_t lastIncomingTime_ = 0;
    std::size_t sinceSample_ = 0;
    bool needsSample_ = true;
    bool batchHasRecords_ = false;
    // Whether a text tape writes times (its time is not none): the samples go to each such tape.
    bool textClock_ = false;
    // Whether error_ is the error of the file thread or of the file: it stays.
    bool fileFailed_ = false;
    // REMOVE_EVENT when a part keeps the flag (such a record takes the stored form), else 0.
    int32_t removeEvent_ = 0;
    // The parts: whether the writer has its own tape (a writer of network parts only has none), whether it has other
    // parts (the records then go to each by writeParts(), or by writeTextParts() for the text format), and whether a
    // tape is split (the batches then enter and leave the file threads).
    bool hasTape_ = true;
    bool fanOut_ = false;
    bool anySplit_ = false;
    // A writer of the text format with other parts: whether it has a binary tape or a network part (the end of a record
    // then encodes the binary form into binaryStage_ for them).
    bool binaryParts_ = false;
    // Whether the binary form takes Profile.Shares as it is: the binary consumers of the writer are blob tapes only
    // (BlobQTPComposer writes the field by its DataField), not binary tapes or network parts (BinaryRecordDesc divides
    // it by 1000).
    bool rawShares_ = false;
    unsigned char *binaryStage_ = nullptr;
    std::size_t binaryStageCapacity_ = 0;
    Part *parts_ = nullptr;
    int32_t partCount_ = 0;

    Options options_;
    FileSink sink_;
    BinaryEncoder encoder_;
    TextEncoder textEncoder_;
    Error error_;
    int32_t closeResult_ = 0;
    Error recordError_;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_WRITER_HPP
