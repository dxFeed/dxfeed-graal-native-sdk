// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The internals of the tape writer, compiled into the test: the byte forms of QD, the binary encoder byte for byte,
// the text forms and text tapes, the file thread with its two buffers and its errors, and the states and errors of a
// writer.
//
// The expected bytes come from a small reference written here from the code of QD (BufferedOutput, PentaCodec,
// BinaryQTPComposer, FileWriterImpl), apart from encoding.hpp; the literal tables anchor that reference. The expected
// text comes from the code of QD (TextCoding, Decimal, WideDecimal, TimeFormat, TextQTPComposer) as literals.

#include <doctest.h>

#include "binary_encoder.hpp"
#include "dxfg_v4_tape.h"
#include "encoding.hpp"
#include "file_sink.hpp"
#include "qd_constants.hpp"
#include "platform.hpp"
#include "scheme.hpp"
#include "stop_signals.hpp"
#include "text_format.hpp"
#include "writer.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace dxfg::tape::test {

namespace {

using Bytes = std::vector<unsigned char>;

// ---------------------------------------------------------------------------------------------------------------------
// The reference: the byte forms of QD.

void putByte(Bytes &out, std::uint32_t value) {
    out.push_back(static_cast<unsigned char>(value & 0xFF));
}

void putShort(Bytes &out, std::uint32_t value) {
    putByte(out, value >> 8);
    putByte(out, value);
}

void putInt(Bytes &out, std::uint32_t value) {
    putShort(out, value >> 16);
    putShort(out, value);
}

// BufferedOutput.writeCompactInt.
void putCompactInt(Bytes &out, std::int32_t v) {
    const auto u = static_cast<std::uint32_t>(v);

    if (v >= 0) {
        if (v < 0x40) {
            putByte(out, u);
        } else if (v < 0x2000) {
            putShort(out, 0x8000 | u);
        } else if (v < 0x100000) {
            putByte(out, 0xC0 | u >> 16);
            putShort(out, u);
        } else if (v < 0x08000000) {
            putInt(out, 0xE0000000 | u);
        } else {
            putByte(out, 0xF0);
            putInt(out, u);
        }
    } else {
        if (v >= -0x40) {
            putByte(out, 0x7F & u);
        } else if (v >= -0x2000) {
            putShort(out, 0xBFFF & u);
        } else if (v >= -0x100000) {
            putByte(out, 0xDF & u >> 16);
            putShort(out, u);
        } else if (v >= -0x08000000) {
            putInt(out, 0xEFFFFFFF & u);
        } else {
            putByte(out, 0xF7);
            putInt(out, u);
        }
    }
}

// BufferedOutput.writeCompactLong.
void putCompactLong(Bytes &out, std::int64_t v) {
    if (v == static_cast<std::int32_t>(v)) {
        putCompactInt(out, static_cast<std::int32_t>(v));
        return;
    }

    const auto hi = static_cast<std::int32_t>(static_cast<std::uint64_t>(v) >> 32);
    const auto h = static_cast<std::uint32_t>(hi);

    if (hi >= 0) {
        if (hi < 0x04) {
            putByte(out, 0xF0 | h);
        } else if (hi < 0x0200) {
            putShort(out, 0xF800 | h);
        } else if (hi < 0x010000) {
            putByte(out, 0xFC);
            putShort(out, h);
        } else if (hi < 0x800000) {
            putInt(out, 0xFE000000 | h);
        } else {
            putByte(out, 0xFF);
            putInt(out, h);
        }
    } else {
        if (hi >= -0x04) {
            putByte(out, 0xF7 & h);
        } else if (hi >= -0x0200) {
            putShort(out, 0xFBFF & h);
        } else if (hi >= -0x010000) {
            putByte(out, 0xFD);
            putShort(out, h);
        } else if (hi >= -0x800000) {
            putInt(out, 0xFEFFFFFF & h);
        } else {
            putByte(out, 0xFF);
            putInt(out, h);
        }
    }

    putInt(out, static_cast<std::uint32_t>(v));
}

Bytes operator+(Bytes left, const Bytes &right) {
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

Bytes text(const std::string &value) {
    return {value.begin(), value.end()};
}

Bytes compactLong(std::int64_t value) {
    Bytes out;
    putCompactLong(out, value);
    return out;
}

Bytes repeat(const Bytes &bytes, int count) {
    Bytes out;

    for (int i = 0; i < count; i++) {
        out = out + bytes;
    }

    return out;
}

// BufferedOutput.writeUTFString of ASCII.
Bytes utf(const std::string &value) {
    Bytes out;
    putCompactInt(out, static_cast<std::int32_t>(value.size()));
    return out + text(value);
}

// A message: its length, its type and its payload (AbstractQTPComposer).
Bytes frame(int type, const Bytes &payload) {
    Bytes out;
    putCompactLong(out, static_cast<std::int64_t>(payload.size()) + 1);
    putByte(out, static_cast<std::uint32_t>(type));
    return out + payload;
}

constexpr int HEARTBEAT = 0;
constexpr int DESCRIBE_PROTOCOL = 1;
constexpr int DESCRIBE_RECORDS = 2;
constexpr int RAW_DATA = 5;

// FileWriterImpl.writeHeader: time is nullptr for time=none.
Bytes header(const char *time, const char *opt = "hs") {
    Bytes payload = text("DXP3");
    putCompactInt(payload, time == nullptr ? 3 : 4);
    payload = payload + utf("type") + utf("tape") + utf("version") + utf(scheme::QD_VERSION) + utf("opt") + utf(opt);

    if (time != nullptr) {
        payload = payload + utf("time") + utf(time);
    }

    payload = payload + Bytes{0x01, 0x05} + utf("RAW_DATA") + Bytes{0x00, 0x00};
    return frame(DESCRIBE_PROTOCOL, payload);
}

// Whether a record has a SERIAL_OBJECT field (Message and Configuration).
bool hasObject(const scheme::Record &desc) {
    for (int32_t i = 0; i < desc.fieldCount; i++) {
        if (desc.fields[i].serialType == qd::SERIAL_OBJECT) {
            return true;
        }
    }

    return false;
}

int32_t recordIndex(const char *name) {
    for (int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, name) == 0) {
            return i;
        }
    }

    FAIL("no record " << name);
    return -1;
}

// BinaryQTPComposer.describeRecord.
Bytes describe(int32_t record, bool timeFields = false) {
    const scheme::Record &r = scheme::RECORDS[record];
    Bytes payload;
    putCompactInt(payload, r.qdId);
    payload = payload + utf(r.name);
    putCompactInt(payload, r.fieldCount + (timeFields ? 2 : 0));

    if (timeFields) {
        payload = payload + utf("EventTime") + Bytes{0x38} + utf("EventSequence") + Bytes{0x80, 0x48};
    }

    for (int32_t i = 0; i < r.fieldCount; i++) {
        payload = payload + utf(r.fields[i].name);
        putCompactInt(payload, r.fields[i].serialType);
    }

    return frame(DESCRIBE_RECORDS, payload);
}

Bytes heartbeat(std::int64_t millis) {
    return frame(HEARTBEAT, Bytes{0x01} + compactLong(millis));
}

const Bytes FOOTER = {0x00};

// TimeSequenceUtil.getTimeSequenceFromTimeMillis.
std::int64_t timeSequenceOf(std::int64_t millis) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(millis / 1000) << 32 |
                                     static_cast<std::uint64_t>(millis % 1000) << 22);
}

// The symbol forms used below, from PentaCodec (A..Z are 1..26, '/' 28, '$' 29, '1' 0x3CD).
const Bytes IBM = {0x24, 0x4D};
const Bytes AAPL = {0xE0, 0x86, 0x0C};
const Bytes SAME = {0xFF};

// The body of a Quote record whose fields are all 0: the symbol, the record and eight zeros.
Bytes zeroQuote(const Bytes &symbol, const Bytes &flags = {}) {
    return flags + symbol + Bytes{0x00} + Bytes(8, 0x00);
}

// ---------------------------------------------------------------------------------------------------------------------
// The encoder with its output in memory and a clock of the test.

std::atomic<std::int64_t> clockMillis{0};

std::int64_t testClock() {
    return clockMillis.load();
}

void captureWrite(void *context, const unsigned char *data, std::size_t size) {
    auto *bytes = static_cast<Bytes *>(context);
    bytes->insert(bytes->end(), data, data + size);
}

// The value of a field for Encoder::add(): an int field keeps its value (an int of QD sign-extended, or a long); a
// string field (UTF_CHAR_ARRAY) keeps valid UTF-8 at text and its measures, or no text (null) when isNull.
struct FieldValue {
    std::int64_t value = 0;
    const char *text = nullptr;
    std::size_t size = 0;
    std::size_t units = 0;
    std::size_t bytes = 0;
    bool isNull = true;
};

// The encoder gets its records encoded already (EncodedRecord), as the writer encodes them; add() encodes the symbol
// and the fields here with the byte forms of encoding.hpp, so that these cases test what the encoder adds: the
// headers, the descriptions, the flags, the repeats, the messages and the times. The fields that the writer encodes
// are tested through the writer below and by the golden tapes.
struct Encoder {
    Bytes bytes;
    BinaryEncoder encoder;

    explicit Encoder(TapeTime time, const char *opt = "hs") {
        BinaryEncoder::Config config;
        config.time = time;
        config.opt = opt;
        config.output.context = &bytes;
        config.output.write = &captureWrite;
        config.clock = &testClock;
        Error error;
        REQUIRE(encoder.init(config, error));
    }

    void add(int32_t record, const std::string &symbol, int32_t eventFlags = 0, std::int64_t eventTimeSequence = 0,
             std::vector<FieldValue> values = {}) {
        const scheme::Record &desc = scheme::RECORDS[record];
        values.resize(static_cast<std::size_t>(desc.fieldCount));
        encoding::Utf16Measure measure;
        REQUIRE(encoding::measureUtf8(symbol.data(), symbol.size(), measure));
        const std::int32_t cipher = encoding::pentaCipher(symbol.data(), symbol.size());
        // BinaryRecordDesc.writeFields: REMOVE_EVENT keeps only the leading "Event..." fields and adds the time of
        // the record.
        const bool removeEvent = (encoder.recordFlags(eventFlags) & qd::REMOVE_EVENT) != 0;
        const std::int32_t count = removeEvent ? desc.eventFieldCount : desc.fieldCount;
        std::size_t bound = 1 + encoding::MAX_COMPACT_INT + measure.bytes + encoding::MAX_COMPACT_LONG;

        for (const FieldValue &value : values) {
            bound += encoding::MAX_COMPACT_LONG + (value.isNull ? 0 : value.bytes);
        }

        Bytes encoded(bound);
        unsigned char *p = encoded.data();

        // PentaCodec.WriterImpl.writeSymbol of a symbol without a cipher: FD, the length and the chars.
        if (cipher == 0) {
            *p++ = 0xFD;
            p = encoding::putCompactInt(p, static_cast<std::int32_t>(measure.units));
            p = encoding::putCesu8(p, symbol.data(), symbol.size());
        }

        const auto symbolSize = static_cast<std::size_t>(p - encoded.data());

        for (std::int32_t i = 0; i < count; i++) {
            const std::int32_t serialType = desc.fields[i].serialType;
            const FieldValue &value = values[static_cast<std::size_t>(i)];

            if (serialType == qd::UTF_CHAR) {
                p = encoding::putUtfChar(p, static_cast<std::uint32_t>(value.value));
            } else if (serialType == qd::UTF_CHAR_ARRAY) {
                // IOUtil.writeCharArray: -1 for null, else the length in UTF-16 units and each unit as a UTF char.
                if (value.isNull) {
                    p = encoding::putCompactInt(p, -1);
                } else {
                    p = encoding::putCompactInt(p, static_cast<std::int32_t>(value.units));
                    p = encoding::putCesu8(p, value.text, value.size);
                }
            } else {
                p = encoding::putCompactLong(p, value.value);
            }
        }

        if (removeEvent) {
            p = encoding::putCompactLong(
                p, recordTime(desc, [&values](std::int32_t i) { return values[static_cast<std::size_t>(i)].value; }));
        }

        EncodedRecord input;
        input.record = record;
        input.eventFlags = eventFlags;
        input.eventTimeSequence = eventTimeSequence;
        input.cipher = cipher;
        input.symbol = encoded.data();
        input.symbolSize = symbolSize;
        input.fields = encoded.data() + symbolSize;
        input.fieldsSize = static_cast<std::size_t>(p - input.fields);
        REQUIRE(encoder.writeRecord(input));
    }
};

FieldValue intValue(std::int64_t value) {
    FieldValue result;
    result.value = value;
    return result;
}

FieldValue stringValue(const char *value) {
    FieldValue result;
    result.text = value;
    result.size = std::strlen(value);
    encoding::Utf16Measure measure;
    REQUIRE(encoding::measureUtf8(value, result.size, measure));
    result.units = measure.units;
    result.bytes = measure.bytes;
    result.isNull = false;
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// Writers on files.

struct TempDirectory {
    std::filesystem::path path;

    explicit TempDirectory(const char *name) {
        path = std::filesystem::temp_directory_path() /
               (std::string("dxfg-tape-unit-") + name + "-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    ~TempDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        return (path / name).string();
    }
};

Bytes readFile(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A writer released at the end of the scope.
struct OpenWriter {
    Writer *writer = nullptr;

    explicit OpenWriter(const std::string &address, const WriterConfig *config = nullptr) {
        Error error;
        writer = Writer::open(address.c_str(), error, config);
        REQUIRE_MESSAGE(writer != nullptr, error.message);
    }

    OpenWriter(const OpenWriter &) = delete;
    OpenWriter &operator=(const OpenWriter &) = delete;

    ~OpenWriter() {
        Writer::release(writer);
    }

    Writer *operator->() const {
        return writer;
    }

    int32_t code() const {
        return writer->error().code;
    }

    std::string message() const {
        return writer->error().message;
    }
};

int32_t fieldOf(OpenWriter &writer, int32_t record, const char *name) {
    int32_t field = -1;
    REQUIRE(writer->findField(record, name, &field) == DXFG_EXECUTE_SUCCESSFULLY);
    return field;
}

int32_t openError(const std::string &address, std::string &message) {
    Error error;
    Writer *writer = Writer::open(address.c_str(), error);
    CHECK(writer == nullptr);
    Writer::release(writer);
    message = error.message;
    return error.code;
}

bool contains(const std::string &text, const char *part) {
    return text.find(part) != std::string::npos;
}

} // namespace

// =====================================================================================================================
// The byte forms.

TEST_CASE("Compact ints and longs have the byte forms of QD") {
    struct Case {
        std::int64_t value;
        Bytes bytes;
    };

    const Case cases[] = {
        {0, {0x00}},
        {63, {0x3F}},
        {64, {0x80, 0x40}},
        {-1, {0x7F}},
        {-64, {0x40}},
        {-65, {0xBF, 0xBF}},
        {0x1FFF, {0x9F, 0xFF}},
        {0x2000, {0xC0, 0x20, 0x00}},
        {-0x2000, {0xA0, 0x00}},
        {-0x2001, {0xDF, 0xDF, 0xFF}},
        {0xFFFFF, {0xCF, 0xFF, 0xFF}},
        {0x100000, {0xE0, 0x10, 0x00, 0x00}},
        {-0x100000, {0xD0, 0x00, 0x00}},
        {-0x100001, {0xEF, 0xEF, 0xFF, 0xFF}},
        {0x7FFFFFF, {0xE7, 0xFF, 0xFF, 0xFF}},
        {0x8000000, {0xF0, 0x08, 0x00, 0x00, 0x00}},
        {INT32_MAX, {0xF0, 0x7F, 0xFF, 0xFF, 0xFF}},
        {-0x8000000, {0xE8, 0x00, 0x00, 0x00}},
        {-0x8000001, {0xF7, 0xF7, 0xFF, 0xFF, 0xFF}},
        {INT32_MIN, {0xF7, 0x80, 0x00, 0x00, 0x00}},
        // The longs beyond an int: the high int picks the form, the low int follows.
        {0x80000000LL, {0xF0, 0x80, 0x00, 0x00, 0x00}},
        {0x3FFFFFFFFLL, {0xF3, 0xFF, 0xFF, 0xFF, 0xFF}},
        {0x400000000LL, {0xF8, 0x04, 0x00, 0x00, 0x00, 0x00}},
        {0x1FFFFFFFFFFLL, {0xF9, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {0x20000000000LL, {0xFC, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {0xFFFF00000001LL, {0xFC, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x01}},
        {0x1000000000000LL, {0xFE, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {0x7FFFFF00000000LL, {0xFE, 0x7F, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00}},
        {0x80000000000000LL, {0xFF, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {INT64_MAX, {0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {-0x80000001LL, {0xF7, 0x7F, 0xFF, 0xFF, 0xFF}},
        {-0x400000000LL, {0xF4, 0x00, 0x00, 0x00, 0x00}},
        {-0x400000001LL, {0xFB, 0xFB, 0xFF, 0xFF, 0xFF, 0xFF}},
        {-0x20000000000LL, {0xFA, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {-0x20000000001LL, {0xFD, 0xFD, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {-0x1000000000000LL, {0xFD, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {-0x1000000000001LL, {0xFE, 0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {-0x80000000000000LL, {0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
        {-0x80000000000001LL, {0xFF, 0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
        {INT64_MIN, {0xFF, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    };

    for (const Case &c : cases) {
        CAPTURE(c.value);
        unsigned char buffer[encoding::MAX_COMPACT_LONG + 1] = {};
        const auto size = static_cast<std::size_t>(encoding::putCompactLong(buffer, c.value) - buffer);

        CHECK(Bytes(buffer, buffer + size) == c.bytes);
        CHECK(encoding::compactLength(c.value) == c.bytes.size());
        CHECK(compactLong(c.value) == c.bytes);

        if (c.value == static_cast<std::int32_t>(c.value)) {
            const auto intSize = static_cast<std::size_t>(
                encoding::putCompactInt(buffer, static_cast<std::int32_t>(c.value)) - buffer);

            CHECK(Bytes(buffer, buffer + intSize) == c.bytes);
        }
    }
}

TEST_CASE("The compact numbers without branches are those of putCompactLong") {
    // Every length and both signs: the values next to each power of two, then pseudo-random values of every size.
    std::vector<std::int64_t> values{INT64_MIN, INT64_MAX};

    for (int shift = 0; shift < 64; shift++) {
        const std::uint64_t power = std::uint64_t{1} << shift;

        for (std::int64_t delta = -2; delta <= 2; delta++) {
            const auto offset = static_cast<std::uint64_t>(delta);
            values.push_back(static_cast<std::int64_t>(power + offset));
            values.push_back(static_cast<std::int64_t>(0 - power + offset));
        }
    }

    std::uint64_t random = 0x9E3779B97F4A7C15u;

    for (int i = 0; i < 100000; i++) {
        random ^= random << 13;
        random ^= random >> 7;
        random ^= random << 17;
        values.push_back(static_cast<std::int64_t>(random) >> (random & 63));
    }

    for (const std::int64_t value : values) {
        unsigned char expected[encoding::MAX_COMPACT_LONG] = {};
        unsigned char actual[encoding::MAX_COMPACT_LONG] = {};
        const auto size = encoding::putCompactLong(expected, value) - expected;

        REQUIRE(encoding::putCompactWide(actual, value) - actual == size);
        REQUIRE(std::memcmp(actual, expected, static_cast<std::size_t>(size)) == 0);

        if (value == static_cast<std::int32_t>(value)) {
            unsigned char actualInt[8] = {};

            REQUIRE(encoding::putCompactWide(actualInt, static_cast<std::int32_t>(value)) - actualInt == size);
            REQUIRE(std::memcmp(actualInt, expected, static_cast<std::size_t>(size)) == 0);
        }
    }
}

TEST_CASE("The short copies copy, compare and check ASCII as memcpy and memcmp") {
    for (std::size_t size = 0; size <= 80; size++) {
        CAPTURE(size);
        unsigned char source[96];
        unsigned char copy[96];
        unsigned char expected[96];

        for (std::size_t i = 0; i < sizeof(source); i++) {
            source[i] = static_cast<unsigned char>('A' + i % 26);
            copy[i] = expected[i] = static_cast<unsigned char>(i);
        }

        encoding::copyShort(copy + 1, source + 2, size);
        std::memcpy(expected + 1, source + 2, size);
        CHECK(std::memcmp(copy, expected, sizeof(copy)) == 0);
        CHECK(encoding::equalShort(copy + 1, source + 2, size));

        if (size > 0) {
            copy[1 + size - 1] ^= 1;
            CHECK_FALSE(encoding::equalShort(copy + 1, source + 2, size));
        }

        CHECK(encoding::copyAscii(copy + 3, source + 2, size));
        CHECK(std::memcmp(copy + 3, source + 2, size) == 0);

        if (size > 0) {
            source[2 + size / 2] = 0xC3;
            CHECK_FALSE(encoding::copyAscii(copy + 3, source + 2, size));
        }
    }
}

TEST_CASE("UTF chars, CESU-8 strings and the check of UTF-8") {
    const std::pair<std::uint32_t, Bytes> chars[] = {
        {0x00, {0x00}},
        {0x41, {0x41}},
        {0x7F, {0x7F}},
        {0x80, {0xC2, 0x80}},
        {0x7FF, {0xDF, 0xBF}},
        {0x800, {0xE0, 0xA0, 0x80}},
        {0xFFFF, {0xEF, 0xBF, 0xBF}},
        {0x10000, {0xF0, 0x90, 0x80, 0x80}},
        {0x10FFFF, {0xF4, 0x8F, 0xBF, 0xBF}},
    };

    for (const auto &[codePoint, bytes] : chars) {
        CAPTURE(codePoint);
        unsigned char buffer[8] = {};
        const auto size = static_cast<std::size_t>(encoding::putUtfChar(buffer, codePoint) - buffer);

        CHECK(Bytes(buffer, buffer + size) == bytes);
    }

    // IOUtil.writeCharArray writes each UTF-16 unit as a UTF char: a pair of surrogates for U+1F600, 00 for U+0000.
    const std::string sample = "a\xC3\xA9\xF0\x9F\x98\x80" + std::string(1, '\0') + "z";
    encoding::Utf16Measure measure;

    REQUIRE(encoding::measureUtf8(sample.data(), sample.size(), measure));
    CHECK(measure.units == 6);
    CHECK(measure.bytes == 11);

    unsigned char buffer[32] = {};
    const auto size = static_cast<std::size_t>(encoding::putCesu8(buffer, sample.data(), sample.size()) - buffer);

    CHECK(Bytes(buffer, buffer + size) ==
          Bytes{0x61, 0xC3, 0xA9, 0xED, 0xA0, 0xBD, 0xED, 0xB8, 0x80, 0x00, 0x7A});

    for (const char *invalid : {"\xC3", "\xC0\x80", "\xE0\x80\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\x80",
                                "\xFF", "a\xF0\x9F\x98"}) {
        CAPTURE(invalid);
        CHECK_FALSE(encoding::measureUtf8(invalid, std::strlen(invalid), measure));
    }
}

// =====================================================================================================================
// The encoder.

TEST_CASE("An empty tape and an empty batch write nothing") {
    Encoder tape(TapeTime::MESSAGE);
    tape.encoder.endBatch();
    tape.encoder.finish();

    CHECK(tape.bytes.empty());
}

TEST_CASE("The header of each time mode and opt") {
    const int32_t quote = recordIndex("Quote");

    // The literal header of time=none: anchors the reference.
    Encoder none(TapeTime::NONE);
    none.add(quote, "IBM");
    none.encoder.finish();

    const Bytes literal = Bytes{0x01, 'D', 'X', 'P', '3', 0x03, 0x04, 't', 'y', 'p', 'e', 0x04, 't', 'a', 'p', 'e',
                                0x07, 'v', 'e', 'r', 's', 'i', 'o', 'n'} +
                          utf(scheme::QD_VERSION) +
                          Bytes{0x03, 'o', 'p', 't', 0x02, 'h', 's', 0x01, 0x05, 0x08, 'R', 'A', 'W', '_', 'D', 'A',
                                'T', 'A', 0x00, 0x00};

    REQUIRE(none.bytes.size() > literal.size() + 1);
    CHECK(none.bytes[0] == literal.size());
    CHECK(Bytes(none.bytes.begin() + 1, none.bytes.begin() + 1 + static_cast<std::ptrdiff_t>(literal.size())) ==
          literal);
    CHECK(none.bytes == header(nullptr) + describe(quote) + frame(RAW_DATA, zeroQuote(IBM)) + FOOTER);

    clockMillis = 1700000000000;
    Encoder message(TapeTime::MESSAGE, "");
    message.add(quote, "IBM");
    message.encoder.finish();

    CHECK(message.bytes == header("message", "") + heartbeat(1700000000000) + describe(quote) +
                               frame(RAW_DATA, zeroQuote(IBM)) + FOOTER);
}

TEST_CASE("The symbols: the penta forms, the strings and the repeats") {
    const int32_t quote = recordIndex("Quote");
    const std::pair<std::string, Bytes> symbols[] = {
        {"", {0xFE}},                                          // 0-bit penta
        {"", SAME},                                            //
        {"A", {0x00, 0x01}},                                   // 15-bit
        {"AAPL", AAPL},                                        // 20-bit
        {"AAPL", SAME},                                        //
        {"IBM", IBM},                                          //
        {"/ES", {0x70, 0xB3}},                                 //
        {"A1", {0x07, 0xCD}},                                  // a 10-bit char
        {"ABCDEF", {0x82, 0x21, 0x90, 0xA6}},                  // 30-bit
        {"/ABCDEF", {0xF7, 0x02, 0x21, 0x90, 0xA6}},           // 35-bit with '/'
        {"$ABCDEF", {0xF7, 0x42, 0x21, 0x90, 0xA6}},           // 35-bit with '$'
        {"ABCDEFG", Bytes{0xFD, 0x07} + text("ABCDEFG")},      // 35 bits without '/' or '$': a string
        {"AAPL1234", Bytes{0xFD, 0x08} + text("AAPL1234")},    // 8 chars
        {"AAPL1234", SAME},                                    // the same string
        {"AAPL123", Bytes{0xFD, 0x07} + text("AAPL123")},      // more than 35 bits
        {"A'", Bytes{0xFD, 0x02, 'A', '\''}},                  // a char without a penta
        {"\xC3\xA9", {0xFD, 0x01, 0xC3, 0xA9}},                // non-ASCII
        {"\xF0\x9F\x98\x80", {0xFD, 0x02, 0xED, 0xA0, 0xBD, 0xED, 0xB8, 0x80}}, // non-BMP
        {"IBM", IBM},                                          // a cipher after a string
    };

    Encoder tape(TapeTime::NONE);
    Bytes payload;

    for (const auto &[symbol, bytes] : symbols) {
        tape.add(quote, symbol);
        payload = payload + zeroQuote(bytes);
    }

    tape.encoder.finish();

    CHECK(tape.bytes == header(nullptr) + describe(quote) + frame(RAW_DATA, payload) + FOOTER);
}

TEST_CASE("The event flags: masked by opt, the most recent ones repeat in a message") {
    const int32_t quote = recordIndex("Quote");
    Encoder tape(TapeTime::NONE);

    for (const int32_t flags : {0, 0x01, 0x04, 0x04, 0x80, 0x84, 0x01, 0x40, 0x20}) {
        tape.add(quote, "IBM", flags);
    }

    tape.encoder.endBatch();
    tape.add(quote, "IBM", 0x04); // a new message starts with the most recent flags of 1
    tape.add(quote, "IBM", 0x01);
    tape.encoder.finish();

    const Bytes first = zeroQuote(IBM) + zeroQuote(SAME, {0xF8}) + zeroQuote(SAME, {0xF9, 0x04}) +
                        zeroQuote(SAME, {0xF8}) + zeroQuote(SAME) + zeroQuote(SAME, {0xF8}) +
                        zeroQuote(SAME, {0xF9, 0x01}) + zeroQuote(SAME, {0xF9, 0x80, 0x40}) + zeroQuote(SAME);
    const Bytes second = zeroQuote(IBM, {0xF9, 0x04}) + zeroQuote(SAME, {0xF9, 0x01});

    CHECK(tape.bytes ==
          header(nullptr) + describe(quote) + frame(RAW_DATA, first) + frame(RAW_DATA, second) + FOOTER);

    // Without "hs" the tape carries no flags.
    Encoder plain(TapeTime::NONE, "");
    plain.add(quote, "IBM", 0x05);
    plain.add(quote, "IBM", 0x02);
    plain.encoder.finish();

    CHECK(plain.bytes ==
          header(nullptr, "") + describe(quote) + frame(RAW_DATA, zeroQuote(IBM) + zeroQuote(SAME)) + FOOTER);
}

TEST_CASE("The fields: compact longs, UTF chars and strings, null and empty") {
    const int32_t quote = recordIndex("Quote");
    const int32_t textMessage = recordIndex("TextMessage");
    const int32_t candle = recordIndex("Candle");
    Encoder tape(TapeTime::NONE);

    // Quote: BidTime, BidExchangeCode, BidPrice, BidSize, AskTime, AskExchangeCode, AskPrice, AskSize.
    tape.add(quote, "IBM", 0, 0,
             {intValue(1796040000), intValue(0x1F600), intValue(0x123456789ALL), intValue(-1), intValue(INT32_MIN),
              intValue(0xE9), intValue(INT64_MIN), intValue('Q')});
    // TextMessage: Time, Sequence, Text.
    tape.add(textMessage, "IBM", 0, 0, {intValue(1), intValue(2), FieldValue{}});
    tape.add(textMessage, "IBM", 0, 0, {intValue(1), intValue(2), stringValue("")});
    tape.add(textMessage, "IBM", 0, 0, {intValue(1), intValue(2), stringValue("a\xC3\xA9\xF0\x9F\x98\x80")});
    std::vector<FieldValue> candleValues;

    for (int32_t i = 0; i < scheme::RECORDS[candle].fieldCount; i++) {
        candleValues.push_back(intValue((std::int64_t{i} << 40) - i));
    }

    tape.add(candle, "IBM", 0, 0, candleValues);
    tape.encoder.finish();

    const Bytes quoteBody = IBM + Bytes{0x00} + Bytes{0xF0, 0x6B, 0x0D, 0x65, 0x40} + Bytes{0xF0, 0x9F, 0x98, 0x80} +
                            compactLong(0x123456789ALL) + Bytes{0x7F} + Bytes{0xF7, 0x80, 0x00, 0x00, 0x00} +
                            Bytes{0xC3, 0xA9} + compactLong(INT64_MIN) + Bytes{0x80, 0x51};
    Bytes textQd;
    putCompactInt(textQd, scheme::RECORDS[textMessage].qdId);
    const Bytes textHead = textQd + Bytes{0x01, 0x02};
    Bytes candleBody = IBM;
    putCompactInt(candleBody, scheme::RECORDS[candle].qdId);

    for (const FieldValue &value : candleValues) {
        candleBody = candleBody + compactLong(value.value);
    }

    // Each new record is described in a message of its own, which also starts a new data message.
    CHECK(tape.bytes == header(nullptr) + describe(quote) + frame(RAW_DATA, quoteBody) + describe(textMessage) +
                            frame(RAW_DATA, IBM + textHead + Bytes{0x7F} + SAME + textHead + Bytes{0x00} + SAME +
                                                textHead +
                                                Bytes{0x04, 0x61, 0xC3, 0xA9, 0xED, 0xA0, 0xBD, 0xED, 0xB8, 0x80}) +
                            describe(candle) + frame(RAW_DATA, candleBody) + FOOTER);
}

TEST_CASE("REMOVE_EVENT keeps the time of the record only") {
    const int32_t quote = recordIndex("Quote");
    const int32_t candle = recordIndex("Candle");
    const int32_t order = recordIndex("Order");
    Encoder tape(TapeTime::NONE);

    tape.add(quote, "IBM", 0x02, 0, {intValue(1), intValue(2), intValue(3)});
    // Candle: Time (int 0 of QD) and Sequence (int 1) make the time.
    tape.add(candle, "IBM", 0x02, 0, {intValue(1796040000), intValue(5), intValue(7)});
    // Order: the int 0 of QD is VOID and Index is the int 1.
    tape.add(order, "IBM", 0x03, 0, {intValue(-5), intValue(1796040000), intValue(9)});
    tape.encoder.finish();

    Bytes candleQd;
    putCompactInt(candleQd, scheme::RECORDS[candle].qdId);
    Bytes orderQd;
    putCompactInt(orderQd, scheme::RECORDS[order].qdId);

    CHECK(tape.bytes ==
          header(nullptr) + describe(quote) + frame(RAW_DATA, Bytes{0xF9, 0x02} + IBM + Bytes{0x00, 0x00}) +
              describe(candle) +
              frame(RAW_DATA, Bytes{0xF9, 0x02} + IBM + candleQd +
                                  Bytes{0xFF, 0x6B, 0x0D, 0x65, 0x40, 0x00, 0x00, 0x00, 0x05}) +
              describe(order) + frame(RAW_DATA, Bytes{0xF9, 0x03} + IBM + orderQd + compactLong(0xFFFFFFFBLL)) +
              FOOTER);
}

TEST_CASE("A message ends before a record once it has 8000 bytes") {
    const int32_t quote = recordIndex("Quote");
    Encoder tape(TapeTime::NONE);

    for (int i = 0; i < 1000; i++) {
        tape.add(quote, "");
    }

    tape.encoder.finish();

    // 800 records of 10 bytes are exactly 8000 bytes: the 801st record starts a new message.
    const Bytes exact = zeroQuote({0xFE}) + repeat(zeroQuote(SAME), 799);
    const Bytes rest = zeroQuote({0xFE}) + repeat(zeroQuote(SAME), 199);

    CHECK(exact.size() == 8000);
    CHECK(tape.bytes == header(nullptr) + describe(quote) + frame(RAW_DATA, exact) + frame(RAW_DATA, rest) + FOOTER);

    // 11 + 799 * 10 = 8001 bytes.
    const Bytes first = zeroQuote(IBM) + repeat(zeroQuote(SAME), 799);
    const Bytes second = zeroQuote(IBM) + repeat(zeroQuote(SAME), 199);

    // With time=message the new message is a new batch of QD: the first data opened the file, so the heartbeat repeats.
    clockMillis = 1700000000000;
    Encoder message(TapeTime::MESSAGE);

    for (int i = 0; i < 1000; i++) {
        message.add(quote, "IBM");
    }

    message.encoder.finish();

    CHECK(message.bytes == header("message") + heartbeat(1700000000000) + describe(quote) + frame(RAW_DATA, first) +
                               heartbeat(1700000000000) + frame(RAW_DATA, second) + FOOTER);
}

TEST_CASE("time=message: the wall clock until a record has a time, the first heartbeat twice") {
    const int32_t quote = recordIndex("Quote");
    clockMillis = 1700000000000;
    Encoder tape(TapeTime::MESSAGE);

    tape.add(quote, "IBM");
    tape.encoder.endBatch();
    tape.add(quote, "IBM");
    tape.encoder.endBatch();
    clockMillis = 1700000000005;
    tape.add(quote, "IBM");
    tape.encoder.endBatch();
    tape.add(quote, "IBM"); // the same clock: no heartbeat
    tape.encoder.finish();

    CHECK(tape.bytes == header("message") + heartbeat(1700000000000) + describe(quote) +
                            frame(RAW_DATA, zeroQuote(IBM)) + heartbeat(1700000000000) +
                            frame(RAW_DATA, zeroQuote(IBM)) + heartbeat(1700000000005) +
                            frame(RAW_DATA, zeroQuote(IBM)) + frame(RAW_DATA, zeroQuote(IBM)) + FOOTER);
}

TEST_CASE("time=message: a new time of the records ends the message and writes a heartbeat") {
    const int32_t quote = recordIndex("Quote");
    const std::int64_t t = 1796040000123;
    clockMillis = 1;
    Encoder tape(TapeTime::MESSAGE);

    tape.add(quote, "IBM", 0, timeSequenceOf(t));
    tape.add(quote, "IBM", 0, timeSequenceOf(t) + 1); // the same millisecond, another sequence
    tape.add(quote, "IBM", 0, timeSequenceOf(t + 1000));
    tape.encoder.endBatch();
    tape.add(quote, "IBM", 0, timeSequenceOf(t + 1000));
    tape.add(quote, "IBM", 0, timeSequenceOf(t + 1001));
    tape.add(quote, "IBM"); // no time: the time of the records goes on
    tape.encoder.finish();

    CHECK(tape.bytes == header("message") + heartbeat(t) + describe(quote) +
                            frame(RAW_DATA, zeroQuote(IBM) + zeroQuote(SAME)) + heartbeat(t + 1000) +
                            frame(RAW_DATA, zeroQuote(IBM)) + frame(RAW_DATA, zeroQuote(IBM)) +
                            heartbeat(t + 1001) + frame(RAW_DATA, zeroQuote(IBM) + zeroQuote(SAME)) + FOOTER);
}

TEST_CASE("time=none: no heartbeats and no time fields") {
    const int32_t quote = recordIndex("Quote");
    Encoder tape(TapeTime::NONE);

    tape.add(quote, "IBM", 0, timeSequenceOf(1796040000123));
    tape.add(quote, "IBM", 0, timeSequenceOf(1796040001123));
    tape.encoder.finish();

    CHECK(tape.bytes ==
          header(nullptr) + describe(quote) + frame(RAW_DATA, zeroQuote(IBM) + zeroQuote(SAME)) + FOOTER);
}

TEST_CASE("time=field: EventTime and EventSequence, from the record or by the rule of QD") {
    const int32_t quote = recordIndex("Quote");
    const std::int64_t clock = 1700000000777; // 777 << 22 is a negative int
    const std::int64_t t = 1796040000123;
    clockMillis = clock;
    Encoder tape(TapeTime::FIELD);

    tape.add(quote, "IBM");                        // the wall clock
    tape.add(quote, "IBM", 0, timeSequenceOf(t)); // its own time
    tape.add(quote, "IBM");                        // the time of the last heartbeat of QD: still the clock
    tape.encoder.endBatch();
    tape.add(quote, "IBM"); // a new batch takes the time of the records
    tape.encoder.finish();

    const auto timeFields = [](std::int64_t millis) {
        return compactLong(millis / 1000) + compactLong(static_cast<std::int32_t>(static_cast<std::uint32_t>(
                                                (millis % 1000) << 22)));
    };
    const auto body = [&](const Bytes &symbol, std::int64_t millis) {
        return symbol + Bytes{0x00} + timeFields(millis) + Bytes(8, 0x00);
    };

    CHECK(timeFields(clock) == compactLong(1700000000) + Bytes{0xF7, 0xC2, 0x40, 0x00, 0x00});
    CHECK(tape.bytes == header("field") + describe(quote, true) +
                            frame(RAW_DATA, body(IBM, clock) + body(SAME, t) + body(SAME, clock)) +
                            frame(RAW_DATA, body(IBM, t)) + FOOTER);
}

// =====================================================================================================================
// The writer and its file.

TEST_CASE("A writer writes the records into its file") {
    TempDirectory directory("records");
    const std::string file = directory.file("records.qtp");
    const int32_t quote = recordIndex("Quote");
    const int32_t order = recordIndex("Order");
    const int32_t textMessage = recordIndex("TextMessage");

    {
        OpenWriter writer("tape:" + file + "[time=none]");
        const int32_t bidExchange = fieldOf(writer, quote, "BidExchangeCode");
        const int32_t bidPrice = fieldOf(writer, quote, "BidPrice");
        const int32_t askSize = fieldOf(writer, quote, "AskSize");
        const int32_t marketMaker = fieldOf(writer, order, "MarketMaker");
        const int32_t index = fieldOf(writer, order, "Index");
        const int32_t text = fieldOf(writer, textMessage, "Text");

        CHECK(writer->beginRecord(quote, "AAPL", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(bidExchange, "Q", 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setWideDecimal(bidPrice, 0x123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setLong(askSize, -2) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(order, "AAPL", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(index, 7) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(marketMaker, "A\0BC", 4) == DXFG_EXECUTE_SUCCESSFULLY); // U+0000 skipped
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(textMessage, nullptr, 0, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY); // the string not set is null
        CHECK(writer->beginRecord(textMessage, "", 0, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(text, "x", 0) == DXFG_EXECUTE_SUCCESSFULLY); // the empty string
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(textMessage, "", 0, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(text, "x", 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(text, nullptr, 0) == DXFG_EXECUTE_SUCCESSFULLY); // back to null
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    Bytes orderBody = AAPL;
    putCompactInt(orderBody, scheme::RECORDS[order].qdId);
    // Index, five zeros, Flags and MarketMaker "ABC" (ShortString.encode).
    orderBody = orderBody + Bytes{0x07} + Bytes(6, 0x00) + Bytes{0xE0, 0x41, 0x42, 0x43};
    Bytes textQd;
    putCompactInt(textQd, scheme::RECORDS[textMessage].qdId);

    CHECK(readFile(file) ==
          header(nullptr) + describe(quote) +
              frame(RAW_DATA, AAPL + Bytes{0x00, 0x00, 'Q', 0x81, 0x23, 0x00, 0x00, 0x00, 0x00, 0x7E}) +
              describe(order) + frame(RAW_DATA, orderBody) + describe(textMessage) +
              frame(RAW_DATA, Bytes{0xFE} + textQd + Bytes{0x00, 0x00, 0x7F} + SAME + textQd +
                                  Bytes{0x00, 0x00, 0x00} + SAME + textQd + Bytes{0x00, 0x00, 0x7F}) +
              FOOTER);
}

TEST_CASE("A writer with time=message takes the clock of its config and the times of the records") {
    TempDirectory directory("message");
    const std::string file = directory.file("message.qtp");
    const int32_t quote = recordIndex("Quote");
    const std::int64_t t = 1796040000123;
    clockMillis = 1700000000000;
    WriterConfig config;
    config.clock = &testClock;

    {
        OpenWriter writer(file, &config); // binary and time=message by default

        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, t) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(file) == header("message") + heartbeat(1700000000000) + describe(quote) +
                                frame(RAW_DATA, zeroQuote(IBM)) + heartbeat(t) + frame(RAW_DATA, zeroQuote(IBM)) +
                                FOOTER);
}

TEST_CASE("A writer with time=field: the virtual fields come first and take the time of the record") {
    TempDirectory directory("field");
    const std::string file = directory.file("field.qtp");
    const int32_t quote = recordIndex("Quote");
    const std::int64_t t = 1796040000123;

    {
        OpenWriter writer(file + "[time=field]");
        int32_t field = -1;

        CHECK(writer->findField(quote, "EventTime", &field) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(field == 0);
        CHECK(writer->findField(quote, "EventSequence", &field) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(field == 1);
        CHECK(writer->findField(quote, "BidTime", &field) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(field == 2);

        CHECK(writer->beginRecord(quote, "IBM", 3, 0, t) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, t) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(0, 5) == DXFG_EXECUTE_SUCCESSFULLY); // EventTime
        CHECK(writer->setInt(1, -6) == DXFG_EXECUTE_SUCCESSFULLY); // EventSequence
        CHECK(writer->setInt(2, 9) == DXFG_EXECUTE_SUCCESSFULLY); // BidTime
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(file) ==
          header("field") + describe(quote, true) +
              frame(RAW_DATA, IBM + Bytes{0x00} + compactLong(1796040000) + compactLong(123 << 22) + Bytes(8, 0x00) +
                                  SAME + Bytes{0x00, 0x05, 0x7A, 0x09} + Bytes(7, 0x00)) +
              FOOTER);
}

TEST_CASE("Opening a writer: the errors and an existing file") {
    TempDirectory directory("open");
    std::string message;

    CHECK(openError(directory.file("missing/tape.qtp"), message) == DXFG_V4_TAPE_ERROR_IO);
    CHECK(contains(message, "Cannot create the file"));
    CHECK(openError(directory.file("tape.qtp[foo=1]"), message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "foo"));
    CHECK(openError(directory.file("tape.qtp[opt=h1]"), message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "opt=h1"));
    CHECK(openError(directory.file("tape.qtp[time=heartbeat]"), message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(openError(directory.file("tape.qtp[compression=lzma]"), message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "compression=lzma"));
    CHECK(openError(directory.file("tape.qtp[compression=gzip[level=10]]"), message) ==
          DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(openError(directory.file("tape.qtp[compression=none,compression=zip]"), message) ==
          DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "twice"));
    CHECK(openError(directory.file("tape~.qtp"), message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "\"split\" option must be used"));
    CHECK_FALSE(std::filesystem::exists(directory.path / "tape.qtp"));

    // An existing file is truncated; a tape without records is empty.
    const std::string file = directory.file("existing.qtp");
    {
        std::ofstream out(file, std::ios::binary);
        out << "old contents";
    }
    {
        OpenWriter writer(file + "[opt=]");

        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(file).empty());
}

TEST_CASE("The calls in the wrong order fail, the record fails at its end and the writer goes on") {
    TempDirectory directory("order");
    const std::string file = directory.file("order.qtp");
    const int32_t quote = recordIndex("Quote");
    const int32_t trade = recordIndex("Trade");

    {
        OpenWriter writer(file + "[time=none]");
        const int32_t bidTime = fieldOf(writer, quote, "BidTime");
        const int32_t bidExchange = fieldOf(writer, quote, "BidExchangeCode");
        const int32_t bidPrice = fieldOf(writer, quote, "BidPrice");
        const int32_t tradeId = fieldOf(writer, trade, "TradeId");
        int32_t field = -1;

        // No record open.
        CHECK(writer->setInt(bidTime, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(contains(writer.message(), "no record is open"));
        CHECK(writer->setInt(-1, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setLong(-1, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);

        // The arguments of begin and find.
        CHECK(writer->beginRecord(-1, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(writer->beginRecord(scheme::RECORD_COUNT, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer->beginRecord(quote, "IBM", -1, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer->beginRecord(quote, nullptr, 1, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer->beginRecord(quote, "\xC3", 1, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(contains(writer.message(), "UTF-8"));
        CHECK(writer->findField(quote, "EventTime", &field) == DXFG_EXECUTE_FAIL); // not with time=none
        CHECK(writer->findField(quote, "NoSuchField", &field) == DXFG_EXECUTE_FAIL);
        CHECK(writer->findField(quote, nullptr, &field) == DXFG_EXECUTE_FAIL);
        CHECK(writer->findField(quote, "BidTime", nullptr) == DXFG_EXECUTE_FAIL);
        CHECK(writer->findField(-1, "BidTime", &field) == DXFG_EXECUTE_FAIL);
        CHECK(field == -1);

        // A wrong setter: the first error is the one of the record.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setLong(bidTime, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(contains(writer.message(), "Quote.BidTime"));
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(contains(writer.message(), "Quote.BidTime"));

        // The writer goes on.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(bidTime, 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);

        // end batch inside a record fails the record.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);

        // The setters: the serial types they take and the values.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(99, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setInt(-1, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setLong(-1, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setWideDecimal(-1, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setInt(bidPrice, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setString(bidPrice, "1", 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setInt(bidExchange, 0x110000) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setInt(bidExchange, -1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setString(bidExchange, "ab", 2) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setString(bidExchange, nullptr, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setString(bidExchange, "a", -1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setString(bidExchange, "\xFF", 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setInt(bidExchange, 0x10FFFF) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(bidExchange, "\xF0\x9F\x98\x80", 4) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(bidExchange, nullptr, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setLong(bidPrice, 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setWideDecimal(bidPrice, 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL); // the first error: field 99
        CHECK(contains(writer.message(), "no field 99"));

        CHECK(writer->beginRecord(trade, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setWideDecimal(tradeId, 1) == DXFG_EXECUTE_FAIL); // LONG, not WIDE_DECIMAL
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);

        CHECK(writer->beginRecord(recordIndex("Order"), "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        const int32_t marketMaker = fieldOf(writer, recordIndex("Order"), "MarketMaker");
        CHECK(writer->setString(marketMaker, "ABCDE", 5) == DXFG_EXECUTE_FAIL);
        CHECK(writer->setString(marketMaker, "\xE2\x82\xAC", 3) == DXFG_EXECUTE_FAIL);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);

        // Closed.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(contains(writer.message(), "closed"));
        CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
        CHECK(writer->setInt(bidTime, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    // Only the good record is in the tape.
    CHECK(readFile(file) == header(nullptr) + describe(quote) +
                                frame(RAW_DATA, IBM + Bytes{0x00, 0x01} + Bytes(7, 0x00)) + FOOTER);
}

TEST_CASE("Close with a record open discards the record") {
    TempDirectory directory("discard");
    const std::string file = directory.file("discard.qtp");
    const int32_t quote = recordIndex("Quote");

    {
        OpenWriter writer(file + "[time=none]");

        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "AAPL", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_V4_TAPE_RECORD_DISCARDED);
        CHECK(writer->close() == DXFG_V4_TAPE_RECORD_DISCARDED);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
    }

    CHECK(readFile(file) == header(nullptr) + describe(quote) + frame(RAW_DATA, zeroQuote(IBM)) + FOOTER);
}

// =====================================================================================================================
// The text format: the text forms of QD (TextCoding, the toString of the fields, TimeFormat) and the text tapes.

namespace {

namespace textFormat = ::dxfg::tape::text;

#ifdef _WIN32
const std::string EOL = "\r\n";
#else
const std::string EOL = "\n";
#endif

template <typename Put>
std::string textOf(Put put) {
    char buffer[512];
    char *end = put(buffer);
    REQUIRE(static_cast<std::size_t>(end - buffer) <= sizeof(buffer));
    return {buffer, end};
}

std::string token(const std::string &value) {
    return textOf([&value](char *p) { return textFormat::putToken(p, value.data(), value.size()); });
}

std::string decimal(std::int32_t value) {
    return textOf([value](char *p) { return textFormat::putDecimal(p, value); });
}

// Decimal: the mantissa shifted by 4 and the power (the precision + 9).
std::int32_t standardDecimal(std::int32_t mantissa, std::int32_t precision) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(mantissa) << 4) | (precision + 9);
}

std::string wide(std::int64_t significand, int rank) {
    const auto value = static_cast<std::int64_t>(static_cast<std::uint64_t>(significand) << 8) | rank;
    return textOf([value](char *p) { return textFormat::putWideDecimal(p, value); });
}

std::int32_t minus0330(std::int64_t) {
    return -(3 * 3600 + 30 * 60);
}

std::int32_t plus0545(std::int64_t) {
    return 5 * 3600 + 45 * 60;
}

std::int32_t utcZone(std::int64_t) {
    return 0;
}

// 2026-11-30 12:00:00 UTC, 08:30 in GMT-03:30.
constexpr std::int64_t NOON_MILLIS = 1796040000000;

// Sets the variable TZ of the C runtime for a scope (the text encoder reads it when it is made).
struct ScopedTimeZone {
    std::string previous;
    bool hadPrevious = false;

    explicit ScopedTimeZone(const char *zone) {
#ifdef _WIN32
        char *value = nullptr;
        std::size_t size = 0;

        if (_dupenv_s(&value, &size, "TZ") == 0 && value != nullptr) {
            previous = value;
            hadPrevious = true;
        }

        std::free(value);
#else
        if (const char *value = std::getenv("TZ"); value != nullptr) {
            previous = value;
            hadPrevious = true;
        }
#endif

        set(zone);
    }

    ScopedTimeZone(const ScopedTimeZone &) = delete;
    ScopedTimeZone &operator=(const ScopedTimeZone &) = delete;

    ~ScopedTimeZone() {
        set(hadPrevious ? previous.c_str() : nullptr);
    }

    static void set(const char *zone) {
#ifdef _WIN32
        _putenv_s("TZ", zone != nullptr ? zone : "");
#else
        if (zone != nullptr) {
            setenv("TZ", zone, 1);
        } else {
            unsetenv("TZ");
        }
#endif
        loadTimeZone();
    }
};

std::string readText(const std::string &path) {
    const Bytes bytes = readFile(path);
    return {bytes.begin(), bytes.end()};
}

std::string textHeader(const char *time, const char *opt = "hs") {
    std::string line = std::string("==DXP3\ttype=tape\tversion=") + scheme::QD_VERSION + "\topt=" + opt;

    if (time != nullptr) {
        line += std::string("\ttime=") + time;
    }

    return line + "\t+RAW_DATA" + EOL;
}

const std::string QUOTE_FIELDS = "BidTime\tBidExchangeCode\tBidPrice\tBidSize\tAskTime\tAskExchangeCode\tAskPrice\tAskSize";
const std::string ZERO_QUOTE = "0\t\\0\tNaN\tNaN\t0\t\\0\tNaN\tNaN";

} // namespace

TEST_CASE("Text tokens are TextCoding.encode, quoted with a space or when empty") {
    CHECK(token("IBM") == "IBM");
    CHECK(token("") == "\"\"");
    CHECK(token(" ") == "\" \"");
    CHECK(token("two  spaces") == "\"two  spaces\"");
    CHECK(token("a\tb") == "a\\tb");
    CHECK(token(std::string("\0", 1)) == "\\0");
    CHECK(token("\r\n\f") == "\\r\\n\\f");
    CHECK(token("\"q\"") == "\\\"q\\\"");
    CHECK(token("back\\slash") == "back\\\\slash");
    CHECK(token("\x01\x1F\x7F") == "\\u0001\\u001F\\u007F");
    CHECK(token("~!") == "~!");
    CHECK(token("S\xC3\xA9") == "S\\u00E9");
    CHECK(token("\xEF\xBF\xBF") == "\\uFFFF");
    CHECK(token("\xF0\x9F\x98\x80 X") == "\"\\uD83D\\uDE00 X\"");
    CHECK(textOf([](char *p) { return textFormat::putNullToken(p); }) == "\\NULL");
    CHECK(textOf([](char *p) { return textFormat::putToken(p, "=", "Quote&Q", 7); }) == "=Quote&Q");
    CHECK(textOf([](char *p) { return textFormat::putToken(p, "opt=", "", 0); }) == "opt=");
}

TEST_CASE("Text tokens of 1 to 17 chars with a char to escape at each place") {
    const std::pair<std::string, std::string> escapes[] = {
        {"\\", "\\\\"}, {"\"", "\\\""}, {"\t", "\\t"}, {std::string("\0", 1), "\\0"},
        {"\x01", "\\u0001"}, {"\x7F", "\\u007F"}, {"\xC3\xA9", "\\u00E9"}, {" ", " "},
    };
    const std::string letters = "ABCDEFGHIJKLMNOPQ";

    for (std::size_t size = 1; size <= letters.size(); size++) {
        const std::string plain = letters.substr(0, size);
        CHECK(token(plain) == plain);

        for (std::size_t i = 0; i < plain.size(); i++) {
            for (const auto &[raw, encoded] : escapes) {
                const std::string text = plain.substr(0, i) + encoded + plain.substr(i + 1);
                const std::string expected = raw == " " ? "\"" + text + "\"" : text;

                CHECK(token(plain.substr(0, i) + raw + plain.substr(i + 1)) == expected);
            }
        }
    }
}

TEST_CASE("Text of UTF_CHAR and SHORT_STRING fields") {
    const auto utfChar = [](std::int32_t value) {
        return textOf([value](char *p) { return textFormat::putUtfChar(p, value); });
    };

    CHECK(utfChar('A') == "A");
    CHECK(utfChar(0) == "\\0");
    CHECK(utfChar(' ') == "\" \"");
    CHECK(utfChar('\\') == "\\\\");
    CHECK(utfChar(0xE9) == "\\u00E9");
    CHECK(utfChar(0xD800) == "\\uD800");
    CHECK(utfChar(0x1F600) == "\\uF600"); // (char) of the code point

    const auto shortString = [](std::int32_t value) {
        return textOf([value](char *p) { return textFormat::putShortString(p, value); });
    };

    CHECK(shortString(0) == "\\NULL");
    CHECK(shortString(0x41) == "A");
    CHECK(shortString(0x41004200) == "AB");
    CHECK(shortString(0x09225C20) == "\"\\t\\\"\\\\ \"");
    CHECK(shortString(0x53207FFF) == "\"S \\u007F\\u00FF\"");
    // A negative int widened to a long: four bytes 0xFF in front.
    CHECK(shortString(-1) == "\\u00FF\\u00FF\\u00FF\\u00FF\\u00FF\\u00FF\\u00FF\\u00FF");
    CHECK(shortString(static_cast<std::int32_t>(0x80000000)) == "\\u00FF\\u00FF\\u00FF\\u00FF\\u0080");
    CHECK(shortString(0x4142) == "AB");
    CHECK(shortString(0x414243) == "ABC");
    CHECK(shortString(0x41424344) == "ABCD");
    CHECK(shortString(0x7E212324) == "~!#$");

    // The usual chars word by word, as each char at a time: 1 to 4 chars with a byte of each kind at each place.
    const auto other = [](std::int32_t value) {
        return textOf([value](char *p) { return textFormat::detail::putShortStringOther(p, value); });
    };
    const std::uint32_t bytes[] = {0x00, 0x01, 0x09, 0x1F, 0x20, 0x21, 0x22, 0x41, 0x5C, 0x7E, 0x7F, 0x80, 0xC3, 0xFF};

    for (std::uint32_t chars = 0x41; chars <= 0x41424344; chars = chars << 8 | (0x41 + (chars & 0xFF) - 0x40)) {
        for (int place = 0; place < 4 && (chars >> 8 * place) != 0; place++) {
            for (const std::uint32_t byte : bytes) {
                const auto value =
                    static_cast<std::int32_t>((chars & ~(std::uint32_t{0xFF} << 8 * place)) | byte << 8 * place);
                CHECK(shortString(value) == other(value));
            }
        }
    }
}

TEST_CASE("Text of DECIMAL fields is Decimal.toString") {
    CHECK(decimal(0) == "NaN");
    CHECK(decimal(0x10) == "Infinity");
    CHECK(decimal(static_cast<std::int32_t>(0xFFFFFFF0)) == "-Infinity");
    CHECK(decimal(0x01) == "0");
    CHECK(decimal(standardDecimal(15, 1)) == "1.5");
    CHECK(decimal(standardDecimal(150, 2)) == "1.5");
    CHECK(decimal(standardDecimal(1500, 2)) == "15");
    CHECK(decimal(standardDecimal(15, -2)) == "1500");
    CHECK(decimal(standardDecimal(-5, 3)) == "-0.005");
    CHECK(decimal(standardDecimal(123, 3)) == "0.123");
    CHECK(decimal(standardDecimal(-1234, 2)) == "-12.34");
    CHECK(decimal(0x7FFFFFF1) == "13421772700000000");               // Decimal.MAX_VALUE
    CHECK(decimal(static_cast<std::int32_t>(0x80000011)) == "-13421772700000000"); // Decimal.MIN_VALUE
    // The extra precisions: 10^7, 10^8 and the 128ths.
    CHECK(decimal(123 << 7 | 0x20) == "0.0000123");
    CHECK(decimal(5 << 7 | 0x30) == "0.00000005");
    CHECK(decimal(1 << 7 | 0x60) == "0.0078125");
    CHECK(decimal(static_cast<std::int32_t>(static_cast<std::uint32_t>(-128) << 7) | 0x60) == "-1");
}

TEST_CASE("Text of WIDE_DECIMAL fields is WideDecimal.toString") {
    CHECK(wide(0, 0) == "NaN");
    CHECK(wide(1, 0) == "Infinity");
    CHECK(wide(-1, 0) == "-Infinity");
    CHECK(wide(0, 128) == "0");
    CHECK(wide(0, 200) == "0");
    CHECK(wide(12345, 128) == "12345");
    CHECK(wide(-12345, 128) == "-12345");
    // Integers (a scale of 0): the digits alone up to 6 zeros at their end.
    CHECK(wide(1, 128) == "1");
    CHECK(wide(-1, 128) == "-1");
    CHECK(wide(10, 128) == "10");
    CHECK(wide(1000000, 128) == "1000000");
    CHECK(wide(-1000000, 128) == "-1000000");
    CHECK(wide(-10000000, 128) == "-1E7");
    CHECK(wide(9999999, 128) == "9999999");
    CHECK(wide(1000000000000000, 128) == "1E15");
    CHECK(wide(1000000000000001, 128) == "1000000000000001");
    CHECK(wide(15, 129) == "1.5");
    CHECK(wide(150, 130) == "1.5");
    CHECK(wide(1500, 130) == "15");
    CHECK(wide(-123, 130) == "-1.23");
    CHECK(wide(-5, 131) == "-0.005");
    CHECK(wide(5, 135) == "0.0000005");
    CHECK(wide(5, 136) == "5E-8");
    CHECK(wide(-125, 138) == "-1.25E-8");
    CHECK(wide(1, 122) == "1000000");
    CHECK(wide(15, 123) == "1500000");
    CHECK(wide(1, 121) == "1E7");
    CHECK(wide(10000000, 128) == "1E7");
    CHECK(wide(123, 120) == "1.23E10");
    CHECK(wide(-123, 120) == "-1.23E10");
    CHECK(wide(120000000, 129) == "12000000");
    CHECK(wide(100000000, 129) == "1E7");
    // The short way: one word up to 8 digits below a scale of 8, two words up to 16 digits or with a scale of 8.
    CHECK(wide(99999999, 128) == "99999999");
    CHECK(wide(-99999999, 128) == "-99999999");
    CHECK(wide(12345678, 128) == "12345678");
    CHECK(wide(20000000, 128) == "2E7");
    CHECK(wide(100000000, 128) == "1E8");
    CHECK(wide(12345678, 135) == "1.2345678");
    CHECK(wide(1, 135) == "0.0000001");
    CHECK(wide(1, 136) == "1E-8");
    CHECK(wide(12, 136) == "0.00000012");
    CHECK(wide(99999999, 136) == "0.99999999");
    CHECK(wide(120, 128) == "120");
    CHECK(wide(12000000, 128) == "12000000");
    CHECK(wide(120000000, 128) == "1.2E8");
    CHECK(wide(100000001, 128) == "100000001");
    CHECK(wide(123456789, 129) == "12345678.9");
    CHECK(wide(100000000, 136) == "1");
    CHECK(wide(1000000000000001, 136) == "10000000.00000001");
    CHECK(wide(1234567890123456, 128) == "1234567890123456");
    CHECK(wide(1234567890123456, 132) == "123456789012.3456");
    CHECK(wide(9999999999999999, 136) == "99999999.99999999");
    CHECK(wide(-9999999999999999, 128) == "-9999999999999999");
    CHECK(wide(10000000000000000, 128) == "1E16");
    // The largest significand and the largest rank.
    CHECK(wide(36028797018963967, 128) == "36028797018963967");
    CHECK(wide(-36028797018963968, 128) == "-36028797018963968");
    CHECK(wide(1, 255) == "1E-127");
    CHECK(wide(1, 1) == "1E127");
}

TEST_CASE("Text of SEQUENCE and DATE fields") {
    const auto sequence = [](std::int32_t value) {
        return textOf([value](char *p) { return textFormat::putSequence(p, value); });
    };

    CHECK(sequence(0) == "0");
    CHECK(sequence(5) == "5");
    CHECK(sequence(123 << 22 | 45) == "123:45");
    CHECK(sequence(-1) == "1023:4194303");

    const auto date = [](std::int32_t value) {
        return textOf([value](char *p) { return textFormat::putDate(p, value); });
    };

    CHECK(date(0) == "0");
    CHECK(date(1) == "19700102");
    CHECK(date(-1) == "19691231");
    CHECK(date(10957) == "20000101");
    CHECK(date(20787) == "20261130");
    CHECK(date(-719162) == "10101");
    CHECK(date(-719163) == "1231"); // the year 0
    CHECK(date(2932896) == "99991231");
    CHECK(textFormat::yearMonthDay(-719528) == 101);    // the year 0
    CHECK(textFormat::yearMonthDay(-719529) == -11231); // the year -1
}

TEST_CASE("Text of times is TimeFormat with the time zone") {
    textFormat::TimeFormat format(&minus0330);
    // Each time twice: the second one finds its second in the cache (valid or not).
    const auto time = [&format](std::int64_t millis, bool withMillis) {
        const std::string first = textOf([&](char *p) { return format.format(p, millis, withMillis); });
        const std::string second = textOf([&](char *p) { return format.format(p, millis, withMillis); });
        CHECK(second == first);
        return first;
    };

    CHECK(time(0, true) == "0");
    CHECK(time(0, false) == "0");
    CHECK(time(NOON_MILLIS, true) == "20261130-083000.000-0330");
    CHECK(time(NOON_MILLIS + 123, true) == "20261130-083000.123-0330");
    CHECK(time(NOON_MILLIS + 123, false) == "20261130-083000-0330");
    CHECK(time(NOON_MILLIS + 8000 + 7, true) == "20261130-083008.007-0330"); // the same slot of the cache
    CHECK(time(NOON_MILLIS + 123, true) == "20261130-083000.123-0330");
    CHECK(time(1, true) == "19691231-203000.001-0330");
    CHECK(time(-1, true) == "19691231-202959.999-0330");

    // The range of TimeFormat and of its dates: Long.toString out of them.
    constexpr std::int64_t DAY = 86400000;
    constexpr std::int64_t HOUR = 3600000;
    CHECK(time(-719162 * DAY + 4 * HOUR, true) == "00010101-003000.000-0330");
    CHECK(time(-719162 * DAY, true) == "-62135596800000"); // 0000-12-31 here
    CHECK(time(-719163 * DAY - 1, true) == "-62135683200001");
    CHECK(time(2932897 * DAY, true) == "99991231-203000.000-0330");
    CHECK(time(2932898 * DAY, true) == "253402387200000"); // 10000-01-01 here
    CHECK(time(2932898 * DAY + 1, true) == "253402387200001");
    CHECK(time(INT64_MIN, true) == "-9223372036854775808");
}

TEST_CASE("Text of times in other zones") {
    textFormat::TimeFormat east(&plus0545);
    textFormat::TimeFormat utc(&utcZone);

    CHECK(textOf([&](char *p) { return east.format(p, NOON_MILLIS, false); }) == "20261130-174500+0545");
    CHECK(textOf([&](char *p) { return utc.format(p, NOON_MILLIS + 999, true); }) == "20261130-120000.999+0000");
}

// A zone with two changes of its offset at seconds off the spans of the cached offset, and the number of its calls.
constexpr std::int64_t FIRST_CHANGE = NOON_MILLIS / 1000 + 1237;
constexpr std::int64_t SECOND_CHANGE = FIRST_CHANGE + 3 * textFormat::TimeFormat::ZONE_SPAN + 451;
long changingZoneCalls = 0;

std::int32_t changingZone(std::int64_t second) {
    changingZoneCalls++;
    return second < FIRST_CHANGE ? 3600 : second < SECOND_CHANGE ? 7200 : 5400;
}

// The offset of fixedZone, for the formats that check the cached offset.
std::int32_t fixedZoneOffset = 0;

std::int32_t fixedZone(std::int64_t) {
    return fixedZoneOffset;
}

// The text of a second formatted with zone, against the format with a fixed offset of zone at that second.
void checkZoneAt(textFormat::TimeFormat &format, textFormat::ZoneOffset zone, std::int64_t second) {
    fixedZoneOffset = zone(second);
    textFormat::TimeFormat fixed(&fixedZone);
    const std::int64_t millis = second * 1000 + 7;
    const std::string expected = textOf([&](char *p) { return fixed.format(p, millis, true); });
    const std::string actual = textOf([&](char *p) { return format.format(p, millis, true); });

    if (actual != expected) {
        CAPTURE(second);
        CHECK(actual == expected);
    }
}

// Every second of the range [from, to), forwards, backwards and out of order.
void checkZoneRange(textFormat::ZoneOffset zone, std::int64_t from, std::int64_t to) {
    const std::int64_t count = to - from;
    textFormat::TimeFormat forwards(zone);
    textFormat::TimeFormat backwards(zone);
    textFormat::TimeFormat shuffled(zone);

    for (std::int64_t i = 0; i < count; i++) {
        checkZoneAt(forwards, zone, from + i);
        checkZoneAt(backwards, zone, to - 1 - i);
        checkZoneAt(shuffled, zone, from + i * 7919 % count); // count is no multiple of the prime 7919
    }
}

TEST_CASE("The cached offset of the zone changes at the second of a change") {
    checkZoneRange(&changingZone, FIRST_CHANGE - 2000, SECOND_CHANGE + 2001);

    // A steady span takes the offset twice, at its ends.
    textFormat::TimeFormat format(&changingZone);
    const std::int64_t steady = SECOND_CHANGE + 10 * textFormat::TimeFormat::ZONE_SPAN;
    char buffer[64];
    changingZoneCalls = 0;

    for (std::int64_t second = steady; second < steady + 3600; second++) {
        format.format(buffer, second * 1000, true);
    }

    CHECK(changingZoneCalls <= 2 * (3600 / textFormat::TimeFormat::ZONE_SPAN + 1));
}

TEST_CASE("The cached offset of the local zone at the changes of daylight saving time") {
    ScopedTimeZone zone("EST5EDT");
    // 2026-03-08 07:00 UTC (02:00 EST) and 2026-11-01 06:00 UTC (02:00 EDT): at the ends of spans of the cached
    // offset, which changingZone checks inside a span.
    constexpr std::int64_t SPRING = 1772953200;
    constexpr std::int64_t AUTUMN = 1793512800;

    REQUIRE(textFormat::localZoneOffset(SPRING - 1) == -5 * 3600);
    REQUIRE(textFormat::localZoneOffset(SPRING) == -4 * 3600);
    REQUIRE(textFormat::localZoneOffset(AUTUMN - 1) == -4 * 3600);
    REQUIRE(textFormat::localZoneOffset(AUTUMN) == -5 * 3600);

    checkZoneRange(&textFormat::localZoneOffset, SPRING - 1801, SPRING + 1800);
    checkZoneRange(&textFormat::localZoneOffset, AUTUMN - 1801, AUTUMN + 1800);
}

// After the case above: the text encoder of the writer loads the time zone of the C runtime, and on Windows a load
// without TZ before that case changes how the C runtime later converts the times of EST5EDT at the change to DST.
TEST_CASE("A text tape that cannot be created: the writer is released without finishing its sink") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("open-text");
    std::string message;

    CHECK(openError(directory.file("missing/tape.txt[format=text]"), message) == DXFG_V4_TAPE_ERROR_IO);
    CHECK(contains(message, "Cannot create the file"));
}

TEST_CASE("The local time zone of the C runtime, also out of the times it converts") {
    ScopedTimeZone zone("XXX3:30");

    CHECK(textFormat::localZoneOffset(NOON_MILLIS / 1000) == -12600);
    CHECK(textFormat::localZoneOffset(0) == -12600);
    CHECK(textFormat::localZoneOffset(-62135596800) == -12600);
    CHECK(textFormat::localZoneOffset(40000000000) == -12600);
}

TEST_CASE("The option format: csv and blob, their errors as QD's FileFormat gives them") {
    // A csv tape loads the local zone, as the text tapes of the other tests do in a zone of their own (the C runtime of
    // Windows keeps a state of the zone of the system that the test of the daylight saving time does not expect).
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("format");
    const std::string file = directory.file("tape.qtp");
    std::string message;

    CHECK(openError(file + "[format=json]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "Unsupported format=json"));
    CHECK(openError(file + "[format=text:x]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "Cannot have additional options"));
    CHECK(openError(file + "[format=csv:x]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "Cannot have additional options"));

    // blob takes exactly a record and a symbol; the trailing empty parts are dropped, as by String.split.
    for (const char *wrong : {"blob", "blob:Quote", "blob:Quote:", "blob:Quote::", "blob:Quote:IBM:X"}) {
        CAPTURE(wrong);
        CHECK(openError(file + "[format=" + wrong + "]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(contains(message, "Must be \"blob:<record>:<symbol>\""));
    }

    CHECK(openError(file + "[format=blob::IBM]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "no record \"\""));
    CHECK(openError(file + "[format=blob:Nothing:IBM]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "no record \"Nothing\""));
    CHECK(openError(file + "[format=blob:quote:IBM]", message) == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "no record \"quote\""));
    CHECK(openError(file + "[format=blob:Quote:IBM,saveAs=ticker_data]", message) ==
          DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "RAW_DATA or HISTORY_DATA"));
    CHECK(openError(directory.file("tape-~.qtp") + "[format=blob:Quote:IBM,split=1h]", message) ==
          DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(contains(message, "cannot be split"));
    CHECK(openError(file + "[format=blob:Quote:IBM,saveAs=stream_data]", message) ==
          DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK_FALSE(std::filesystem::exists(directory.path / "tape.qtp"));

    // The type in any case, as QD upper-cases it.
    {
        OpenWriter writer(directory.file("upper.csv") + "[format=CSV]");
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }
    {
        OpenWriter writer(directory.file("upper.blob") + "[format=Blob:Quote:IBM,saveAs=history_data]");
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    // Neither format has a header or a footer: a tape without records is empty.
    CHECK(readFile(directory.file("upper.csv")).empty());
    CHECK(readFile(directory.file("upper.blob")).empty());
}

TEST_CASE("A blob tape skips the records of other records and symbols, where QD fails the batch") {
    TempDirectory directory("blob-skip");
    const int32_t quote = recordIndex("Quote");
    const int32_t trade = recordIndex("Trade");
    // A symbol that the cipher of PentaCodec encodes and a longer one that it does not, each among the symbols that it
    // is a prefix of and that are a prefix of it.
    const char *const symbols[] = {"IBM", "IB", "IBMX", "MSFT", "ABCDEFGHIJKL", "ABCDEFGHIJK", "ABCDEFGHIJKLM"};

    // Three batches, each with a Quote of the symbol of the tape (the last one removed), after the Quotes of the other
    // symbols and a Trade of that symbol when `others`; then a batch of a Trade only, which writes nothing.
    const auto write = [&](const char *own, const std::string &address, bool others) {
        OpenWriter writer(address);
        const int32_t bidPrice = fieldOf(writer, quote, "BidPrice");
        const auto put = [&](int32_t record, const char *symbol, int32_t eventFlags, int32_t price) {
            CHECK(writer->beginRecord(record, symbol, static_cast<int32_t>(std::strlen(symbol)), eventFlags, 0) ==
                  DXFG_EXECUTE_SUCCESSFULLY);

            if (record == quote) {
                CHECK(writer->setWideDecimal(bidPrice, price << 8 | 129) == DXFG_EXECUTE_SUCCESSFULLY);
            }

            CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        };

        for (int32_t i = 0; i < 3; i++) {
            if (others) {
                for (const char *symbol : symbols) {
                    if (std::strcmp(symbol, own) != 0) {
                        put(quote, symbol, 0, 7);
                    }
                }

                put(trade, own, 0, 0);
            }

            put(quote, own, i == 2 ? qd::REMOVE_EVENT : 0, i + 1);
            CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        if (others) {
            put(trade, own, 0, 0);
            CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    };

    // The same batches by writeBatch() (dxfg_v4_qtp_writer_write_batch()).
    const auto writeBatches = [&](const char *own, const std::string &address, bool others) {
        OpenWriter writer(address);
        const auto prices = static_cast<std::size_t>(fieldOf(writer, quote, "BidPrice")) + 1;
        std::vector<std::vector<dxfg_v4_qtp_value_t>> values;
        std::vector<dxfg_v4_qtp_record_t> batch;
        const auto add = [&](int32_t record, const char *symbol, int32_t eventFlags, int64_t price) {
            dxfg_v4_qtp_record_t &added = batch.emplace_back();
            added.struct_size = sizeof(added);
            added.record = record;
            added.symbol = symbol;
            added.symbol_length = static_cast<int32_t>(std::strlen(symbol));
            added.event_flags = eventFlags;

            if (record == quote) {
                values.emplace_back(prices).back().value = price;
                added.value_count = static_cast<int32_t>(prices);
                added.values = values.back().data();
            }
        };
        const auto flush = [&] {
            int32_t failedCount = -1;
            CHECK(writer->writeBatch(batch.data(), static_cast<int32_t>(batch.size()), nullptr, &failedCount) ==
                  DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(failedCount == 0);
            batch.clear();
        };

        for (int32_t i = 0; i < 3; i++) {
            if (others) {
                for (const char *symbol : symbols) {
                    if (std::strcmp(symbol, own) != 0) {
                        add(quote, symbol, 0, 7);
                    }
                }

                add(trade, own, 0, 0);
            }

            add(quote, own, i == 2 ? qd::REMOVE_EVENT : 0, i + 1);
            flush();
        }

        if (others) {
            add(trade, own, 0, 0);
            flush();
        }

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    };

    for (const char *own : {"IBM", "ABCDEFGHIJKL"}) {
        CAPTURE(own);
        const std::string format = std::string("[format=blob:Quote:") + own + "]";
        const auto file = [&](const char *name) {
            return directory.file((std::string(own) + "-" + name + ".qds").c_str());
        };

        write(own, file("mixed") + format, true);
        write(own, file("only") + format, false);
        writeBatches(own, file("batch-mixed") + format, true);
        writeBatches(own, file("batch-only") + format, false);

        // The fields of the three quotes of the symbol and nothing else, by calls and by batches.
        const Bytes only = readFile(file("only"));
        CHECK_FALSE(only.empty());
        CHECK(readFile(file("mixed")) == only);
        const Bytes batchOnly = readFile(file("batch-only"));
        CHECK_FALSE(batchOnly.empty());
        CHECK(readFile(file("batch-mixed")) == batchOnly);
    }
}

TEST_CASE("A text tape with time=none: the description, the fields, the flags and the batches") {
    TempDirectory directory("text-none");
    const std::string file = directory.file("text.txt");
    const int32_t quote = recordIndex("Quote");

    {
        OpenWriter writer(file + "[format=text,time=none]");
        const int32_t bidExchange = fieldOf(writer, quote, "BidExchangeCode");
        const int32_t bidPrice = fieldOf(writer, quote, "BidPrice");
        const int32_t askSize = fieldOf(writer, quote, "AskSize");

        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(bidExchange, 'Q') == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setWideDecimal(bidPrice, 15 << 8 | 129) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        // Out of order, with the flags of a snapshot (all of them are written, whatever opt is).
        CHECK(writer->beginRecord(quote, "A B", 3, 0x01 | 0x04 | 0x20, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(askSize + 0, nullptr, 0) == DXFG_EXECUTE_FAIL); // a WIDE_DECIMAL takes no string
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
        CHECK(writer->beginRecord(quote, "A B", 3, 0x01 | 0x04 | 0x20, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setWideDecimal(askSize, 1 << 8 | 121) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setString(bidExchange, "\xC3\xA9", 2) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        // A new batch goes on without a new "==RAW_DATA".
        CHECK(writer->beginRecord(quote, "", 0, qd::REMOVE_EVENT, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readText(file) == textHeader(nullptr) + "==RAW_DATA" + EOL + "=Quote\tEventSymbol\t" + QUOTE_FIELDS + EOL +
                                "Quote\tIBM\t0\tQ\t1.5\tNaN\t0\t\\0\tNaN\tNaN" + EOL +
                                "Quote\t\"A B\"\t0\t\\u00E9\tNaN\tNaN\t0\t\\0\tNaN\t1E7\tEventFlags=TX_PENDING,"
                                "SNAPSHOT_BEGIN" +
                                EOL + "Quote\t\"\"\t" + ZERO_QUOTE + "\tEventFlags=REMOVE_EVENT" + EOL + "==" + EOL);
}

TEST_CASE("A text tape with time=field (the default of text) and opt empty") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-field");
    const std::string file = directory.file("text.txt");
    const int32_t quote = recordIndex("Quote");

    {
        OpenWriter writer(file + "[format=text,opt=]");

        CHECK(writer->beginRecord(quote, "IBM", 3, qd::REMOVE_EVENT, NOON_MILLIS + 123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        // The virtual fields set: EventTime in seconds and EventSequence with the milliseconds.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(0, static_cast<int32_t>(NOON_MILLIS / 1000 + 1)) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->setInt(1, 7 << 22) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readText(file) == textHeader("field", "") + "==RAW_DATA" + EOL + "=Quote\tEventSymbol\tEventTime\t" +
                                QUOTE_FIELDS + EOL + "Quote\tIBM\t20261130-083000.123-0330\t" + ZERO_QUOTE +
                                "\tEventFlags=REMOVE_EVENT" + EOL + "Quote\tIBM\t20261130-083001.007-0330\t" +
                                ZERO_QUOTE + EOL + "==" + EOL);
}

TEST_CASE("A text tape: each field of each record has the text of its serial type") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-types");
    const std::string file = directory.file("text.txt");
    textFormat::TimeFormat format(&minus0330);
    std::vector<std::string> lines(scheme::RECORD_COUNT);

    {
        OpenWriter writer(file + "[format=text,time=none]");

        for (int32_t record = 0; record < scheme::RECORD_COUNT; record++) {
            const scheme::Record &desc = scheme::RECORDS[record];
            std::string &line = lines[record];

            // Message and Configuration: the text format takes no serialized object, and the record is not begun.
            if (hasObject(desc)) {
                CHECK(writer->beginRecord(record, "S", 1, 0, 0) == DXFG_EXECUTE_FAIL);
                continue;
            }

            line = std::string(desc.name) + "\tS";
            REQUIRE(writer->beginRecord(record, "S", 1, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);

            // A value of each field that no other serial type formats the same, different in each field.
            for (int32_t i = 0; i < desc.fieldCount; i++) {
                const int32_t field = fieldOf(writer, record, desc.fields[i].name);
                std::string text;

                switch (desc.fields[i].serialType) {
                case qd::UTF_CHAR: {
                    const std::int32_t value = 0xE9 + i;
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putUtfChar(p, value); });
                    break;
                }
                case qd::UTF_CHAR_ARRAY: {
                    const std::string value = (i % 2 == 0 ? "s" : "s ") + std::to_string(i);
                    CHECK(writer->setString(field, value.data(), static_cast<int32_t>(value.size())) ==
                          DXFG_EXECUTE_SUCCESSFULLY);
                    text = token(value);
                    break;
                }
                case qd::SHORT_STRING: {
                    const std::int32_t value = 'M' << 16 | 'X' << 8 | ('0' + i % 10);
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putShortString(p, value); });
                    break;
                }
                case qd::DECIMAL: {
                    const std::int32_t value = standardDecimal(12345 + i, 2);
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = decimal(value);
                    break;
                }
                case qd::TIME_SECONDS: {
                    const auto value = static_cast<std::int32_t>(NOON_MILLIS / 1000 + i);
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return format.format(p, std::int64_t{value} * 1000, false); });
                    break;
                }
                case qd::SEQUENCE: {
                    const std::int32_t value = i << 22 | 77;
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putSequence(p, value); });
                    break;
                }
                case qd::DATE: {
                    const std::int32_t value = 20787 + i;
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putDate(p, value); });
                    break;
                }
                case qd::LONG: {
                    const std::int64_t value = 0x123456789ALL + i; // above 2^31
                    CHECK(writer->setLong(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putLong(p, value); });
                    break;
                }
                case qd::WIDE_DECIMAL: {
                    const std::int64_t value = std::int64_t{1234567 + i} << 8 | 130;
                    CHECK(writer->setWideDecimal(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putWideDecimal(p, value); });
                    break;
                }
                case qd::TIME_MILLIS: {
                    const std::int64_t value = NOON_MILLIS + 123 + i;
                    CHECK(writer->setLong(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return format.format(p, value, true); });
                    break;
                }
                default: {
                    const std::int32_t value = -1000000 - i;
                    CHECK(writer->setInt(field, value) == DXFG_EXECUTE_SUCCESSFULLY);
                    text = textOf([&](char *p) { return textFormat::putLong(p, value); });
                    break;
                }
                }

                line += "\t" + text;
            }

            CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    const std::string text = readText(file);

    for (int32_t record = 0; record < scheme::RECORD_COUNT; record++) {
        CAPTURE(scheme::RECORDS[record].name);

        if (lines[record].empty()) {
            CHECK(!contains(text, (EOL + scheme::RECORDS[record].name + "\t").c_str()));
        } else {
            CHECK(contains(text, (EOL + lines[record] + EOL).c_str()));
        }
    }
}

TEST_CASE("A text tape with time=message: heartbeat lines outside of the messages") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-message");
    const std::string file = directory.file("text.txt");
    const int32_t quote = recordIndex("Quote");
    clockMillis = NOON_MILLIS - 5000;
    WriterConfig config;
    config.clock = &testClock;

    {
        OpenWriter writer(file + "[format=text,time=message]", &config);

        // A record without a time: the wall clock; then the times of the records.
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, NOON_MILLIS + 123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "AAPL", 4, 0, NOON_MILLIS + 123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, NOON_MILLIS + 1123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    const std::string zero = "\t" + ZERO_QUOTE + EOL;
    CHECK(readText(file) == textHeader("message") + "==\ttime=20261130-082955.000-0330" + EOL + "==RAW_DATA" + EOL +
                                "=Quote\tEventSymbol\t" + QUOTE_FIELDS + EOL + "Quote\tIBM" + zero +
                                "==\ttime=20261130-083000.123-0330" + EOL + "Quote\tIBM" + zero + "Quote\tAAPL" + zero +
                                "==\ttime=20261130-083001.123-0330" + EOL + "Quote\tIBM" + zero + "==" + EOL);
}

TEST_CASE("A text tape without records is empty") {
    TempDirectory directory("text-empty");
    const std::string file = directory.file("text.txt");

    {
        OpenWriter writer(file + "[format=text]");

        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(recordIndex("Quote"), "\xFF", 1, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(file).empty());
}

namespace {

// An allocation function that fails once allocationsLeft reaches 0 (-1: no limit).
std::atomic<int> allocationsLeft{-1};

void *limitedReallocate(void *memory, std::size_t size) {
    int left = allocationsLeft.load();

    while (left > 0 && !allocationsLeft.compare_exchange_weak(left, left - 1)) {
    }

    return left == 0 ? nullptr : std::realloc(memory, size);
}

// A text encoder with its output in memory and the limited allocation function.
struct TextOutput {
    Bytes bytes;
    TextEncoder encoder;

    bool init() {
        TextEncoder::Config config;
        config.time = TapeTime::NONE;
        config.output.context = &bytes;
        config.output.write = &captureWrite;
        config.reallocate = &limitedReallocate;
        Error error;
        const bool initialized = encoder.init(config, error);
        CHECK((initialized || error.code == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY));
        return initialized;
    }

    bool add(const std::string &symbol) {
        const std::vector<std::int64_t> values(static_cast<std::size_t>(scheme::RECORDS[recordIndex("Quote")].fieldCount));
        TextRecord record;
        record.record = recordIndex("Quote");
        record.symbol = symbol.data();
        record.symbolSize = symbol.size();
        record.slots = reinterpret_cast<const unsigned char *>(values.data());
        return encoder.writeRecord(record);
    }
};

} // namespace

TEST_CASE("The text encoder out of memory: the init fails, a record fails and changes nothing") {
    const std::string longSymbol(100000, 'S');
    TextOutput expected;
    allocationsLeft = -1;
    REQUIRE(expected.init());
    REQUIRE(expected.add("IBM"));
    REQUIRE(expected.add(longSymbol));
    expected.encoder.finish();

    // The flags, the texts and names of the records, the plans of the fields and the message.
    constexpr int INIT_ALLOCATIONS = 5;

    for (int allocations = 0; allocations < INIT_ALLOCATIONS; allocations++) {
        TextOutput failed;
        allocationsLeft = allocations;
        CHECK_FALSE(failed.init());
    }

    {
        TextOutput enough;
        allocationsLeft = INIT_ALLOCATIONS;
        CHECK(enough.init());
    }

    TextOutput output;
    allocationsLeft = -1;
    REQUIRE(output.init());
    REQUIRE(output.add("IBM"));
    allocationsLeft = 0;
    CHECK_FALSE(output.add(longSymbol)); // more than the initial buffer
    allocationsLeft = -1;
    REQUIRE(output.add(longSymbol));
    output.encoder.finish();
    CHECK(output.bytes == expected.bytes);
}

// =====================================================================================================================
// The file thread.

namespace {

// A disk that stalls: the first write waits until the test releases it.
struct StallingDisk {
    std::mutex mutex;
    std::condition_variable condition;
    bool released = false;
    std::atomic<std::size_t> bytes{0};

    static bool beforeWrite(void *context, const void *, std::size_t size, Error &) {
        auto *self = static_cast<StallingDisk *>(context);
        std::unique_lock<std::mutex> lock(self->mutex);
        self->condition.wait(lock, [self] { return self->released; });
        self->bytes += size;
        return true;
    }

    void release() {
        {
            const std::lock_guard<std::mutex> lock(mutex);
            released = true;
        }

        condition.notify_all();
    }
};

// A disk that fills up: the writes from the given one fail.
struct FullDisk {
    std::atomic<int> writes{0};
    int failFrom = 1;

    static bool beforeWrite(void *context, const void *, std::size_t, Error &error) {
        auto *self = static_cast<FullDisk *>(context);

        if (++self->writes >= self->failFrom) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "No space left on the device (test)");
            return false;
        }

        return true;
    }
};

} // namespace

TEST_CASE("A stalled disk: the caller waits once both buffers are full, and nothing is lost") {
    TempDirectory directory("stall");
    const std::string file = directory.file("stall.qtp");
    const int32_t quote = recordIndex("Quote");
    constexpr int BATCHES = 1000;
    constexpr std::size_t BUFFER_SIZE = 256;
    StallingDisk disk;
    WriterConfig config;
    config.bufferSize = BUFFER_SIZE;
    config.hook.context = &disk;
    config.hook.beforeWrite = &StallingDisk::beforeWrite;
    std::atomic<int> batches{0};
    int batchesWhenReleased = -1;
    const auto start = std::chrono::steady_clock::now();
    std::thread releaser([&] {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        batchesWhenReleased = batches.load();
        disk.release();
    });
    // Joined also when an assertion leaves the test early.
    struct Join {
        std::thread &thread;

        ~Join() {
            if (thread.joinable()) {
                thread.join();
            }
        }
    } join{releaser};

    {
        OpenWriter writer(file + "[time=none]", &config);

        for (int i = 0; i < BATCHES; i++) {
            REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            batches++;
        }

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    releaser.join();
    const Bytes batch = frame(RAW_DATA, zeroQuote(IBM));
    const Bytes expected = header(nullptr) + describe(quote) + repeat(batch, BATCHES) + FOOTER;

    // Each batch is 13 bytes: the caller stopped once it had filled both buffers.
    CHECK(batch.size() == 13);
    CHECK(batchesWhenReleased >= 1);
    CHECK(static_cast<std::size_t>(batchesWhenReleased) * batch.size() <= 2 * BUFFER_SIZE + batch.size());
    CHECK(std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(1900));
    CHECK(disk.bytes.load() == expected.size());
    CHECK(readFile(file) == expected);
}

TEST_CASE("A full disk: the next call and the close return the error of the file") {
    TempDirectory directory("full");
    const int32_t quote = recordIndex("Quote");

    SUBCASE("while writing") {
        FullDisk disk;
        disk.failFrom = 2;
        WriterConfig config;
        config.bufferSize = 64;
        config.hook.context = &disk;
        config.hook.beforeWrite = &FullDisk::beforeWrite;
        OpenWriter writer(directory.file("full.qtp") + "[time=none]", &config);
        int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

        // The error comes from the file thread: a later call sees it.
        while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
            result = writer->beginRecord(quote, "IBM", 3, 0, 0);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                result = writer->endRecord();
            }

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                result = writer->endBatch();
            }
        }

        REQUIRE(result == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
        CHECK(contains(writer.message(), "No space left on the device (test)"));

        // The error stays, also for a call in the wrong order.
        CHECK(writer->setInt(0, 1) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
        CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL);
        CHECK(writer->close() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
        CHECK(contains(writer.message(), "No space left on the device (test)"));
        CHECK(writer->close() == DXFG_EXECUTE_FAIL);
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
    }

    SUBCASE("at the close") {
        FullDisk disk;
        WriterConfig config;
        config.hook.context = &disk;
        config.hook.beforeWrite = &FullDisk::beforeWrite;
        OpenWriter writer(directory.file("close.qtp") + "[time=none]", &config);

        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
        CHECK(contains(writer.message(), "No space left on the device (test)"));
        CHECK(writer->close() == DXFG_EXECUTE_FAIL);
    }

    SUBCASE("released without a close") {
        FullDisk disk;
        WriterConfig config;
        config.bufferSize = 64;
        config.hook.context = &disk;
        config.hook.beforeWrite = &FullDisk::beforeWrite;
        OpenWriter writer(directory.file("release.qtp") + "[time=none]", &config);

        for (int i = 0; i < 100; i++) {
            writer->beginRecord(quote, "IBM", 3, 0, 0);
            writer->endRecord();
            writer->endBatch();
        }
    }
}

TEST_CASE("The file thread hands a part of a buffer over at the end of a batch after some time") {
    TempDirectory directory("flush");
    const std::string file = directory.file("flush.qtp");
    const int32_t quote = recordIndex("Quote");
    OpenWriter writer(file + "[time=none]");

    CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);

    const Bytes expected = header(nullptr) + describe(quote) + frame(RAW_DATA, zeroQuote(IBM));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (readFile(file).size() < expected.size() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    CHECK(readFile(file) == expected);
    CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(readFile(file) == expected + FOOTER);
}

// =====================================================================================================================
// The file thread with text tapes: the file thread formats the text.

namespace {

std::atomic<int> clockCalls{0};

std::int64_t countingClock() {
    clockCalls++;
    return clockMillis.load();
}

const std::string ZERO_QUOTE_LINE = "Quote\tIBM\t" + ZERO_QUOTE + EOL;

std::string quoteText(const std::string &lines) {
    return textHeader(nullptr) + "==RAW_DATA" + EOL + "=Quote\tEventSymbol\t" + QUOTE_FIELDS + EOL + lines;
}

// The times of the heartbeat lines of a text tape, in their order.
std::vector<std::string> heartbeatsOf(const std::string &text) {
    std::vector<std::string> times;
    const std::string prefix = "==\ttime=";

    for (std::size_t at = text.find(prefix); at != std::string::npos; at = text.find(prefix, at + 1)) {
        if (at == 0 || text[at - 1] == '\n') {
            const std::size_t start = at + prefix.size();
            times.push_back(text.substr(start, text.find_first_of("\r\n", start) - start));
        }
    }

    return times;
}

// A text tape of records that cross and exceed small buffers: a symbol of 10 000 bytes, a string of 100 000 bytes.
std::string writeLongTextTape(const std::string &file, std::size_t bufferSize) {
    const int32_t quote = recordIndex("Quote");
    const int32_t textMessage = recordIndex("TextMessage");
    const std::string longSymbol(10000, 'S');
    std::string longString(100000, 'x');
    longString[50000] = '\t';
    clockMillis = NOON_MILLIS;
    WriterConfig config;
    config.bufferSize = bufferSize;
    config.clock = &testClock;

    {
        OpenWriter writer(file + "[format=text]", &config);
        const int32_t bidPrice = fieldOf(writer, quote, "BidPrice");
        const int32_t text = fieldOf(writer, textMessage, "Text");

        for (int i = 0; i < 40; i++) {
            REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, NOON_MILLIS + i) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setWideDecimal(bidPrice, i << 8 | 129) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->beginRecord(quote, longSymbol.data(), static_cast<int32_t>(longSymbol.size()), 0, 0) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);

            if (i % 10 == 3) {
                REQUIRE(writer->beginRecord(textMessage, "A B", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
                REQUIRE(writer->setString(text, longString.data(), static_cast<int32_t>(longString.size())) ==
                        DXFG_EXECUTE_SUCCESSFULLY);
                REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            }

            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    return readText(file);
}

} // namespace

TEST_CASE("A text tape is the same with buffers smaller than its records") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-buffers");

    const std::string tape = writeLongTextTape(directory.file("default.txt"), 0);

    CHECK(tape.size() > 4 * 100000 + 40 * 10000);
    CHECK(tape.rfind(EOL + "==" + EOL) == tape.size() - 2 - 2 * EOL.size());
    CHECK(contains(tape, "\tA B\t") == false);
    CHECK(contains(tape, "\t\"A B\"\t"));
    CHECK(contains(tape, std::string(10000, 'S').c_str()));
    CHECK(writeLongTextTape(directory.file("64.txt"), 64) == tape);
    CHECK(writeLongTextTape(directory.file("256.txt"), 256) == tape);
}

namespace {

// A short text tape with time=message: clock frames, records with and without strings, the ends of batches.
std::string writeShortTextTape(const std::string &file, std::size_t bufferSize) {
    const int32_t quote = recordIndex("Quote");
    const int32_t textMessage = recordIndex("TextMessage");
    clockMillis = NOON_MILLIS;
    WriterConfig config;
    config.bufferSize = bufferSize;
    config.clock = &testClock;

    {
        OpenWriter writer(file + "[format=text,time=message]", &config);
        const int32_t bidPrice = fieldOf(writer, quote, "BidPrice");
        const int32_t text = fieldOf(writer, textMessage, "Text");

        for (int i = 0; i < 3; i++) {
            REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setWideDecimal(bidPrice, i << 8 | 129) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->beginRecord(textMessage, "A B", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setString(text, "x\ty", 3) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            clockMillis += 1000;
        }

        REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, NOON_MILLIS + 123) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    return readText(file);
}

} // namespace

TEST_CASE("A text tape is the same with buffers of 1 to 48 bytes: every frame split at each of its bytes") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-tiny-buffers");

    const std::string tape = writeShortTextTape(directory.file("default.txt"), 0);
    REQUIRE(heartbeatsOf(tape).size() == 4);
    CHECK(contains(tape, "\t\"A B\"\t"));

    for (std::size_t size = 1; size <= 48; size++) {
        CAPTURE(size);
        CHECK(writeShortTextTape(directory.file((std::to_string(size) + ".txt").c_str()), size) == tape);
    }
}

TEST_CASE("A text tape: the strings of a record in the order of their fields, null ones among them") {
    TempDirectory directory("text-strings");
    const int32_t profile = recordIndex("Profile");
    const int32_t quote = recordIndex("Quote");
    const std::string profileZeros = "NaN\tNaN\tNaN\tNaN\t0\tNaN\tNaN\tNaN\tNaN\tNaN\tNaN\t0\t0\t0";
    std::string expected;

    for (std::size_t bufferSize : {std::size_t{0}, std::size_t{7}, std::size_t{40}}) {
        CAPTURE(bufferSize);
        const std::string file = directory.file(("strings" + std::to_string(bufferSize) + ".txt").c_str());
        WriterConfig config;
        config.bufferSize = bufferSize;

        {
            OpenWriter writer(file + "[format=text,time=none]", &config);
            const int32_t description = fieldOf(writer, profile, "Description");
            const int32_t statusReason = fieldOf(writer, profile, "StatusReason");

            // The first string null, the second one set; both set (in the other order); the first one empty.
            REQUIRE(writer->beginRecord(profile, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setString(statusReason, "s t", 3) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->beginRecord(profile, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setString(statusReason, "r", 1) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setString(description, "d\xC3\xA9", 3) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->beginRecord(profile, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setString(description, "", 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setString(statusReason, "x", 1) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            // A record without strings after them.
            REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        const std::string tape = readText(file);
        CHECK(contains(tape, (EOL + "Profile\tIBM\t" + profileZeros + "\t\\NULL\t\"s t\"" + EOL).c_str()));
        CHECK(contains(tape, (EOL + "Profile\tIBM\t" + profileZeros + "\td\\u00E9\tr" + EOL).c_str()));
        CHECK(contains(tape, (EOL + "Profile\tIBM\t" + profileZeros + "\t\"\"\tx" + EOL).c_str()));
        CHECK(contains(tape, (EOL + "Quote\tIBM\t" + ZERO_QUOTE + EOL).c_str()));

        if (expected.empty()) {
            expected = tape;
        } else {
            CHECK(tape == expected);
        }
    }
}

TEST_CASE("A text tape reads no clock with time=none or without records in a batch") {
    TempDirectory directory("text-clock-none");
    const int32_t quote = recordIndex("Quote");
    WriterConfig config;
    config.clock = &countingClock;
    clockCalls = 0;

    {
        OpenWriter writer(directory.file("none.txt") + "[format=text,time=none]", &config);

        for (int i = 0; i < 3; i++) {
            CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(clockCalls.load() == 0);

    {
        OpenWriter writer(directory.file("empty.txt") + "[format=text,time=message]", &config);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(clockCalls.load() == 0);
    CHECK(readFile(directory.file("empty.txt")).empty());
}

TEST_CASE("A stalled disk with a text tape: the caller waits once both buffers are full, and nothing is lost") {
    TempDirectory directory("text-stall");
    const std::string file = directory.file("stall.txt");
    const int32_t quote = recordIndex("Quote");
    constexpr int BATCHES = 1000;
    constexpr std::size_t BUFFER_SIZE = 256;
    StallingDisk disk;
    WriterConfig config;
    config.bufferSize = BUFFER_SIZE;
    config.hook.context = &disk;
    config.hook.beforeWrite = &StallingDisk::beforeWrite;
    std::atomic<int> batches{0};
    int batchesWhenReleased = -1;
    std::thread releaser([&] {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        batchesWhenReleased = batches.load();
        disk.release();
    });
    struct Join {
        std::thread &thread;

        ~Join() {
            if (thread.joinable()) {
                thread.join();
            }
        }
    } join{releaser};

    {
        OpenWriter writer(file + "[format=text,time=none]", &config);

        for (int i = 0; i < BATCHES; i++) {
            REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            batches++;
        }

        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    releaser.join();
    std::string lines;

    for (int i = 0; i < BATCHES; i++) {
        lines += ZERO_QUOTE_LINE;
    }

    const std::string expected = quoteText(lines) + "==" + EOL;

    // Each batch takes at least the bytes of its text line in a buffer: the caller stopped after two buffers.
    CHECK(batchesWhenReleased >= 1);
    CHECK(static_cast<std::size_t>(batchesWhenReleased) * ZERO_QUOTE_LINE.size() <=
          2 * BUFFER_SIZE + ZERO_QUOTE_LINE.size());
    CHECK(disk.bytes.load() == expected.size());
    CHECK(readText(file) == expected);
}

TEST_CASE("A full disk with a text tape: the next call and the close return the error of the file") {
    TempDirectory directory("text-full");
    const int32_t quote = recordIndex("Quote");
    FullDisk disk;
    disk.failFrom = 2;
    WriterConfig config;
    config.bufferSize = 64;
    config.hook.context = &disk;
    config.hook.beforeWrite = &FullDisk::beforeWrite;
    OpenWriter writer(directory.file("full.txt") + "[format=text,time=none]", &config);
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
        result = writer->beginRecord(quote, "IBM", 3, 0, 0);

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endRecord();
        }

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endBatch();
        }
    }

    REQUIRE(result == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(writer->setInt(0, 1) == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(writer->close() == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(contains(writer.message(), "No space left on the device (test)"));
}

TEST_CASE("The file thread writes the text of a batch at its end after some time") {
    TempDirectory directory("text-flush");
    const std::string file = directory.file("flush.txt");
    const int32_t quote = recordIndex("Quote");
    OpenWriter writer(file + "[format=text,time=none]");

    CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);

    const std::string expected = quoteText(ZERO_QUOTE_LINE);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (readText(file).size() < expected.size() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    CHECK(readText(file) == expected);
    CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(readText(file) == expected + "==" + EOL);
}

TEST_CASE("Close with a record open discards the record of a text tape") {
    TempDirectory directory("text-discard");
    const std::string file = directory.file("discard.txt");
    const int32_t quote = recordIndex("Quote");

    {
        OpenWriter writer(file + "[format=text,time=none]");

        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->beginRecord(quote, "AAPL", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_V4_TAPE_RECORD_DISCARDED);
        CHECK(writer->close() == DXFG_V4_TAPE_RECORD_DISCARDED);
    }

    CHECK(readText(file) == quoteText(ZERO_QUOTE_LINE) + "==" + EOL);
}

TEST_CASE("A text tape with time=message: the wall clock of each batch until a record has a time") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-clock-message");
    const std::string file = directory.file("text.txt");
    const int32_t quote = recordIndex("Quote");
    WriterConfig config;
    config.clock = &countingClock;
    clockCalls = 0;

    {
        OpenWriter writer(file + "[format=text,time=message]", &config);

        clockMillis = NOON_MILLIS - 5000;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        clockMillis = NOON_MILLIS - 4000;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(clockCalls.load() == 2);
        // A record with a time: its time from here on, the clock is not read anymore.
        clockMillis = NOON_MILLIS - 3000;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, NOON_MILLIS + 123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        clockMillis = NOON_MILLIS;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(clockCalls.load() == 2);
    CHECK(readText(file) == textHeader("message") + "==\ttime=20261130-082955.000-0330" + EOL + "==RAW_DATA" + EOL +
                                "=Quote\tEventSymbol\t" + QUOTE_FIELDS + EOL + ZERO_QUOTE_LINE +
                                "==\ttime=20261130-082956.000-0330" + EOL + ZERO_QUOTE_LINE +
                                "==\ttime=20261130-083000.123-0330" + EOL + ZERO_QUOTE_LINE + ZERO_QUOTE_LINE + "==" +
                                EOL);
}

TEST_CASE("A text tape with time=field: the wall clock of each batch is the time of the records without one") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-clock-field");
    const std::string file = directory.file("text.txt");
    const int32_t quote = recordIndex("Quote");
    WriterConfig config;
    config.clock = &testClock;

    {
        OpenWriter writer(file + "[format=text]", &config);

        clockMillis = NOON_MILLIS - 5000;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        clockMillis = NOON_MILLIS - 4000;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readText(file) == textHeader("field") + "==RAW_DATA" + EOL + "=Quote\tEventSymbol\tEventTime\t" +
                                QUOTE_FIELDS + EOL + "Quote\tIBM\t20261130-082955.000-0330\t" + ZERO_QUOTE + EOL +
                                "Quote\tIBM\t20261130-082956.000-0330\t" + ZERO_QUOTE + EOL + "==" + EOL);
}

TEST_CASE("A text tape with time=message: a message of a long batch takes the clock of that batch") {
    ScopedTimeZone zone("XXX3:30");
    TempDirectory directory("text-clock-split");
    const std::string file = directory.file("text.txt");
    const int32_t quote = recordIndex("Quote");
    WriterConfig config;
    config.clock = &countingClock;
    clockCalls = 0;

    {
        OpenWriter writer(file + "[format=text,time=message]", &config);

        clockMillis = NOON_MILLIS - 5000;
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        clockMillis = NOON_MILLIS - 4000;

        // One batch of several messages of 8000 bytes, with the clock changed after its first records.
        for (int i = 0; i < 1000; i++) {
            if (i == 10) {
                clockMillis = NOON_MILLIS - 3000;
            }

            REQUIRE(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    // A sample for each batch and one for each 8000 bytes of frames, not one for each record.
    CHECK(clockCalls.load() > 2);
    CHECK(clockCalls.load() < 50);
    const std::vector<std::string> times = heartbeatsOf(readText(file));
    REQUIRE(times.size() >= 3);
    CHECK(times[0] == "20261130-082955.000-0330");
    CHECK(times[1] == "20261130-082956.000-0330");
    CHECK(times.back() == "20261130-082957.000-0330");

    for (std::size_t i = 2; i < times.size(); i++) {
        CHECK(times[i] != times[0]);
    }
}

namespace {

// Lifts the limit of limitedReallocate at the end of a test, also when an assertion leaves it early.
struct UnlimitedAtExit {
    ~UnlimitedAtExit() {
        allocationsLeft = -1;
    }
};

// Writes records of a batch each until a call fails (the file thread has run out of memory), at most for 10 s.
int32_t writeUntilFailure(OpenWriter &writer) {
    const int32_t quote = recordIndex("Quote");
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
        result = writer->beginRecord(quote, "IBM", 3, 0, 0);

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endRecord();
        }

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endBatch();
        }
    }

    return result;
}

// Checks that the error of the file thread comes from every later call and stays after other errors.
void checkStickyOutOfMemory(OpenWriter &writer, const char *message) {
    const int32_t quote = recordIndex("Quote");
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK_MESSAGE(contains(writer.message(), message), writer.message());
    CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK(writer->setInt(0, 1) == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    int32_t field = 0;
    CHECK(writer->findField(-1, "BidPrice", &field) == DXFG_EXECUTE_FAIL); // an error of the argument
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK_MESSAGE(contains(writer.message(), message), writer.message());
    CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);

    dxfg_v4_qtp_record_t records[2] = {};
    int32_t errors[2] = {};
    int32_t failedCount = 0;

    for (dxfg_v4_qtp_record_t &record : records) {
        record.struct_size = sizeof(record);
        record.record = quote;
        record.symbol = "IBM";
        record.symbol_length = 3;
    }

    CHECK(writer->writeBatch(records, 2, errors, &failedCount) == DXFG_EXECUTE_FAIL);
    CHECK(failedCount == 2);
    CHECK(errors[0] == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK(errors[1] == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK(writer->close() == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK_MESSAGE(contains(writer.message(), message), writer.message());
    CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL); // closed
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
}

} // namespace

TEST_CASE("No memory to format a text tape: every later call returns the error of the file thread") {
    TempDirectory directory("text-oom");
    const UnlimitedAtExit unlimited;
    WriterConfig config;
    config.reallocate = &limitedReallocate;
    allocationsLeft = -1;
    OpenWriter writer(directory.file("oom.txt") + "[format=text,time=none]", &config);
    const int32_t textMessage = recordIndex("TextMessage");
    const int32_t text = fieldOf(writer, textMessage, "Text");
    const std::string longString(100000, 'x');

    // A record longer than the first buffer of the encoder, in one buffer of the sink: the file thread grows the
    // buffer of the encoder, and that fails (the stage has grown already, on the calling thread).
    REQUIRE(writer->beginRecord(textMessage, "A", 1, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->setString(text, longString.data(), static_cast<int32_t>(longString.size())) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    allocationsLeft = 0;
    REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20)); // the batch goes after 100 ms
        result = writer->endBatch();
    }

    REQUIRE(result == DXFG_EXECUTE_FAIL);
    checkStickyOutOfMemory(writer, "No memory to format a record of TextMessage");
}

TEST_CASE("No memory on the file thread for a frame that crosses its buffers: the same sticky error") {
    TempDirectory directory("text-carry-oom");
    const UnlimitedAtExit unlimited;
    WriterConfig config;
    config.bufferSize = 64; // a frame of a Quote is longer
    config.reallocate = &limitedReallocate;
    allocationsLeft = -1;
    OpenWriter writer(directory.file("oom.txt") + "[format=text,time=none]", &config);

    allocationsLeft = 0;
    REQUIRE(writeUntilFailure(writer) == DXFG_EXECUTE_FAIL);
    checkStickyOutOfMemory(writer, "on the file thread");
}

TEST_CASE("No memory on the file thread during write_batch: the call returns that error") {
    TempDirectory directory("text-batch-oom");
    const UnlimitedAtExit unlimited;
    const int32_t quote = recordIndex("Quote");
    WriterConfig config;
    config.bufferSize = 64;
    config.reallocate = &limitedReallocate;
    allocationsLeft = -1;
    OpenWriter writer(directory.file("oom.txt") + "[format=text,time=none]", &config);
    std::vector<dxfg_v4_qtp_record_t> records(100);
    std::vector<int32_t> errors(records.size());
    int32_t failedCount = 0;

    for (dxfg_v4_qtp_record_t &record : records) {
        record.struct_size = sizeof(record);
        record.record = quote;
        record.symbol = "IBM";
        record.symbol_length = 3;
    }

    allocationsLeft = 0;
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
        result = writer->writeBatch(records.data(), static_cast<int32_t>(records.size()), errors.data(), &failedCount);
    }

    REQUIRE(result == DXFG_EXECUTE_FAIL);
    CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    CHECK(failedCount >= 1);
    CHECK(errors.back() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
    checkStickyOutOfMemory(writer, "on the file thread");
}

TEST_CASE("No memory to stage a long string of a text tape: the record fails, and the writer goes on") {
    TempDirectory directory("text-stage-oom");
    const std::string file = directory.file("stage.txt");
    const UnlimitedAtExit unlimited;
    const int32_t quote = recordIndex("Quote");
    const int32_t textMessage = recordIndex("TextMessage");
    const std::string longString(100000, 'x');
    WriterConfig config;
    config.reallocate = &limitedReallocate;
    allocationsLeft = -1;

    {
        OpenWriter writer(file + "[format=text,time=none]", &config);
        const int32_t text = fieldOf(writer, textMessage, "Text");

        // Nothing has gone to the file thread yet: the limit holds for the stage only.
        REQUIRE(writer->beginRecord(textMessage, "A", 1, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        allocationsLeft = 0;
        CHECK(writer->setString(text, longString.data(), static_cast<int32_t>(longString.size())) ==
              DXFG_EXECUTE_FAIL);
        allocationsLeft = -1;
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_FAIL);
        CHECK(writer.code() == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
        CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readText(file) == quoteText(ZERO_QUOTE_LINE) + "==" + EOL);
}

namespace {

volatile std::sig_atomic_t applicationSignals = 0;

extern "C" void applicationHandler(int signalNumber) {
    applicationSignals = applicationSignals + 1;
    // The C runtime of Windows restores the default action before it calls a handler.
    std::signal(signalNumber, applicationHandler);
}

} // namespace

TEST_CASE("Stop signals: the first one is stored and the process goes on; the install forgets it") {
    REQUIRE(qds_record_stop_signals_install() == 0);
    CHECK(qds_record_stop_signals_received() == 0);
    CHECK(std::raise(SIGINT) == 0);
    CHECK(qds_record_stop_signals_received() == SIGINT);
    qds_record_stop_signals_uninstall();
    CHECK(qds_record_stop_signals_received() == SIGINT);

    REQUIRE(qds_record_stop_signals_install() == 0);
    CHECK(qds_record_stop_signals_received() == 0);
    CHECK(std::raise(SIGTERM) == 0);
    CHECK(qds_record_stop_signals_received() == SIGTERM);
    qds_record_stop_signals_uninstall();
}

TEST_CASE("Stop signals: the uninstall restores the handlers of the application") {
    const auto previousInt = std::signal(SIGINT, applicationHandler);
    const auto previousTerm = std::signal(SIGTERM, applicationHandler);
    REQUIRE(previousInt != SIG_ERR);
    REQUIRE(previousTerm != SIG_ERR);
    applicationSignals = 0;

    REQUIRE(qds_record_stop_signals_install() == 0);
    CHECK(std::raise(SIGINT) == 0);
    CHECK(applicationSignals == 0);
    qds_record_stop_signals_uninstall();

    // The handler of the application is back: it gets the signal, and the stop handler stores nothing more.
    CHECK(std::raise(SIGINT) == 0);
    CHECK(applicationSignals == 1);
    CHECK(std::signal(SIGTERM, previousTerm) == applicationHandler);
    CHECK(std::signal(SIGINT, previousInt) == applicationHandler);
}
} // namespace dxfg::tape::test
