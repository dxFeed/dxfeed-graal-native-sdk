// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "GoldenSpec.hpp"

#include <TapeBench/OptionsGenerator.hpp>
#include <decimal.hpp>
#include <dxfg_v4_qtp_writer.h>

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <memory>
#include <sstream>

#ifndef TAPE_GOLDEN_DIR
#    define TAPE_GOLDEN_DIR ""
#endif

namespace dxfg {
namespace test {

namespace {

using namespace dxfg::tape_bench;

std::vector<std::string> tokens(const std::string &line) {
    std::vector<std::string> result{};
    std::istringstream stream(line);
    std::string token;

    while (stream >> token) {
        if (result.empty() && token[0] == '#') {
            break;
        }

        result.push_back(token);
    }

    return result;
}

// The bytes of a token with %XX escapes.
std::string unescape(const std::string &token) {
    std::string bytes;

    for (size_t i = 0; i < token.size(); i++) {
        if (token[i] == '%' && i + 2 < token.size()) {
            bytes += static_cast<char>(std::stoi(token.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            bytes += token[i];
        }
    }

    return bytes;
}

// The bytes of hex digits, two a byte; false for an odd number or a character that is not a hex digit.
bool hexBytes(const std::string &hex, std::string &bytes) {
    if (hex.size() % 2 != 0 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
        return false;
    }

    bytes.clear();

    for (size_t i = 0; i < hex.size(); i += 2) {
        bytes += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    }

    return true;
}

// Long.decode of Java: an optional sign, then decimal or 0x hex; false when malformed.
bool decode(const std::string &text, int64_t &value) {
    size_t i = 0;
    bool negative = false;

    if (i < text.size() && (text[i] == '-' || text[i] == '+')) {
        negative = text[i] == '-';
        i++;
    }

    int base = 10;

    if (text.compare(i, 2, "0x") == 0 || text.compare(i, 2, "0X") == 0) {
        base = 16;
        i += 2;
    }

    if (i == text.size()) {
        return false;
    }

    uint64_t magnitude = 0;

    for (; i < text.size(); i++) {
        const char c = text[i];
        int digit = 0;

        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return false;
        }

        magnitude = magnitude * static_cast<uint64_t>(base) + static_cast<uint64_t>(digit);
    }

    value = static_cast<int64_t>(negative ? 0 - magnitude : magnitude);

    return true;
}

std::string utf8(uint32_t codePoint) {
    std::string s;

    if (codePoint < 0x80) {
        s += static_cast<char>(codePoint);
    } else if (codePoint < 0x800) {
        s += static_cast<char>(0xC0 | codePoint >> 6);
        s += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else if (codePoint < 0x10000) {
        s += static_cast<char>(0xE0 | codePoint >> 12);
        s += static_cast<char>(0x80 | (codePoint >> 6 & 0x3F));
        s += static_cast<char>(0x80 | (codePoint & 0x3F));
    } else {
        s += static_cast<char>(0xF0 | codePoint >> 18);
        s += static_cast<char>(0x80 | (codePoint >> 12 & 0x3F));
        s += static_cast<char>(0x80 | (codePoint >> 6 & 0x3F));
        s += static_cast<char>(0x80 | (codePoint & 0x3F));
    }

    return s;
}

// The edge values of the records line (the EdgeValues of the Java generator).
namespace edge {

const int32_t INTS[] = {0,         1,         -1,         63,         64,       -64,      -65,
                        8191,      8192,      -8192,      -8193,      1048575,  1048576,  -1048576,
                        134217727, 134217728, -134217728, 2147483647, INT32_MIN, BASE_SECONDS, 20400};
const int32_t UTF_CHARS[] = {0, 'A', 0x7F, 0x80, 0x7FF, 0x800, 0xE9, 0x20AC, 0xFFFD, 0x10000, 0x1F600, 0x10FFFF};
// UTF-8, and the codes of ShortString.encode of QD.
const char *const SHORT_STRINGS[] = {"", "A", "AB", "ABC", "ABCD", "\xC3\xA9", "Z\xC3\xBF"};
const int32_t SHORT_STRING_CODES[] = {0, 0x41, 0x4142, 0x414243, 0x41424344, 0xE9, 0x5AFF};
const int64_t LONGS[] = {0,
                         1,
                         -1,
                         63,
                         64,
                         8191,
                         -8193,
                         2147483647,
                         int64_t{1} << 31,
                         -(int64_t{1} << 31) - 1,
                         (int64_t{1} << 35) - 1,
                         int64_t{1} << 35,
                         BASE_MILLIS + 123,
                         INT64_MAX,
                         INT64_MIN,
                         0x123456789ABCDEF};
// The strings (UTF-8); the first is null.
const std::string STRINGS[] = {
    "", "", "a", "Text \xC3\xA9", "\xF0\x9F\x98\x80 emoji",
    "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789"
    "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789",
    std::string("nul \0 char", 10)};
const char *const SYMBOLS[] = {"IBM",         "AAPL",  "$SPX",          ".AAPL261218C150", "/ESZ26:XCME", "BRK.A",
                               "\xC3\xA9t\xC3\xA9", "",    "SPY",           "GOOGL",           "MSFT{=d}"};

template <typename T, size_t N> constexpr size_t size(const T (&)[N]) {
    return N;
}

// FNV-1a of "<record>.<field>" plus the variant, as an unsigned int below 2^30.
uint32_t pick(const std::string &record, const std::string &field, int32_t variant) {
    uint32_t hash = 0x811C9DC5u;

    for (const char c : record + "." + field) {
        hash ^= static_cast<uint8_t>(c);
        hash *= 0x01000193u;
    }

    return (hash + static_cast<uint32_t>(variant)) % (1u << 30);
}

} // namespace edge

// The deterministic Quote records (the QuoteGen of the Java generator).
class QuoteGen : public Random {
    int32_t perMs_;

  public:
    std::vector<std::string> symbols{};
    int32_t symbol = 0;
    int64_t timeMillis = 0;
    int32_t bidTime = 0;
    int32_t bidExchange = 0;
    int32_t askTime = 0;
    int32_t askExchange = 0;
    int64_t bidPrice = 0;
    int64_t bidSize = 0;
    int64_t askPrice = 0;
    int64_t askSize = 0;

    QuoteGen(uint64_t seed, int32_t symbolCount, int32_t perMs) : Random(seed), perMs_(perMs) {
        for (int32_t k = 0; k < symbolCount; k++) {
            symbols.push_back(k % 7 == 0 ? ".XSP" + std::to_string(261130 + k) + "C" + std::to_string(k % 50)
                                         : "S" + base26(k));
        }
    }

    void next(int32_t i) {
        const int32_t tick = i / perMs_;
        const int32_t seconds = BASE_SECONDS + tick / 1000;

        timeMillis = seconds * int64_t{1000} + tick % 1000;
        symbol = rnd(static_cast<int32_t>(symbols.size()));
        rnd(1000); // a draw kept for the sequence of the generator (no field of the Quote of the SDK takes it)
        bidTime = time(seconds);
        bidExchange = exchange();
        bidPrice = price();
        bidSize = wide(rnd(100000), 0);
        askTime = time(seconds);
        askExchange = exchange();
        askPrice = price();
        askSize = wide(rnd(100000), 0);
    }

    // A time of TIME_MILLIS (dxscheme.bat=millis): the seconds of the time with the milliseconds of the record, 0 for 0.
    static int64_t millis(int32_t seconds, int64_t timeMillis) {
        return seconds == 0 ? 0 : seconds * int64_t{1000} + timeMillis % 1000;
    }

  private:
    int32_t exchange() {
        const int32_t r = rnd(32);

        return r < 26 ? 'A' + r : r - 26;
    }

    int64_t price() {
        if (rnd(64) == 0) {
            return 0;
        }

        const int32_t significand = rnd(1000000);

        return wide(significand, rnd(4));
    }

    int32_t time(int32_t seconds) {
        if (rnd(100) == 0) {
            return 0;
        }

        return seconds - rnd(5);
    }
};

struct WriterDeleter {
    void operator()(dxfg_v4_qtp_writer_t *writer) const {
        dxfg_v4_qtp_writer_release(writer);
    }
};

// The seconds and the milliseconds of a time, as the writer splits it for EventTime and EventSequence.
int32_t secondsOf(int64_t millis) {
    const int64_t seconds = millis >= 0 ? millis / 1000 : -((-millis + 999) / 1000);

    return seconds > INT32_MAX ? INT32_MAX : seconds < INT32_MIN ? INT32_MIN : static_cast<int32_t>(seconds);
}

int32_t millisOf(int64_t millis) {
    const int64_t remainder = millis % 1000;

    return static_cast<int32_t>(remainder < 0 ? remainder + 1000 : remainder);
}

class SpecWriter {
    // A record of the batch being collected for dxfg_v4_qtp_writer_write_batch(): its values are at firstValue in
    // values_, its strings in strings_.
    struct Pending {
        int32_t record;
        const char *symbol;
        int32_t symbolLength;
        int32_t flags;
        int64_t timeMillis;
        size_t firstValue;
        size_t valueCount;
        // Whether EventTime and EventSequence of time=field were set.
        bool virtualSet[2];
    };

    dxfg_v4_qtp_writer_t *writer_;
    bool timeField_;
    WriteResult &result_;
    int64_t lineNumber_ = 0;
    bool batch_;
    std::vector<Pending> pending_{};
    std::vector<dxfg_v4_qtp_value_t> values_{};
    // A deque keeps the bytes of each string where they are while it grows.
    std::deque<std::string> strings_{};

  public:
    SpecWriter(dxfg_v4_qtp_writer_t *writer, bool timeField, WriteResult &result, bool batch)
        : writer_(writer), timeField_(timeField), result_(result), batch_(batch) {
    }

    bool fail(const std::string &what) {
        char message[512] = {};
        int32_t code = 0;

        dxfg_v4_qtp_writer_get_error(writer_, message, sizeof(message), &code);
        result_.error = "spec line " + std::to_string(lineNumber_) + ": " + what + " (" + std::to_string(code) +
                        ": " + message + ")";

        return false;
    }

    bool check(int32_t rc, const char *what) {
        return rc == 0 || fail(what);
    }

    bool endBatch() {
        if (batch_) {
            return writeBatch();
        }

        return check(dxfg_v4_qtp_writer_end_batch(writer_), "end batch");
    }

    bool line(const std::vector<std::string> &t, int64_t number) {
        lineNumber_ = number;

        if (t[0] == "R") {
            return record(t, number);
        }

        if (t[0] == "repeat") {
            const int count = std::stoi(t[1]);

            for (int k = 0; k < count; k++) {
                std::vector<std::string> line(t.begin() + 2, t.end());

                for (auto &token : line) {
                    for (size_t at = token.find("{i}"); at != std::string::npos; at = token.find("{i}")) {
                        token.replace(at, 3, std::to_string(k));
                    }
                }

                if (!record(line, number + k)) {
                    return false;
                }
            }

            return true;
        }

        if (t[0] == "B") {
            return endBatch();
        }

        int64_t flags = 0;

        if (t[0] == "records" && t.size() == 4 && decode(t[2], flags)) {
            return allRecords(std::stoi(t[1]), static_cast<int32_t>(flags), std::stoll(t[3]));
        }

        if (t[0] == "quotes" && t.size() == 6) {
            return quotes(std::stoi(t[1]), std::stoi(t[2]), std::stoull(t[3]), std::stoi(t[4]), std::stoi(t[5]));
        }

        if (t[0] == "options" && t.size() == 7) {
            return options(std::stoi(t[1]), std::stoi(t[2]), std::stoull(t[3]), std::stoi(t[4]), std::stoi(t[5]),
                        std::stoi(t[6]));
        }

        result_.error = "spec line " + std::to_string(number) + ": unknown line " + t[0];

        return false;
    }

  private:
    int32_t shift() const {
        return timeField_ ? 2 : 0;
    }

    bool begin(int32_t record, const std::string &symbol, int32_t flags, int64_t timeMillis, const char *name) {
        result_.counts[name]++;

        // The empty symbol both ways: NULL and an empty string.
        const char *bytes = symbol.empty() && result_.counts[name] % 2 == 0 ? nullptr : symbol.data();

        if (batch_) {
            // The fields of the record for the writer: EventTime and EventSequence of time=field too.
            int32_t fieldCount = 0;

            if (dxfg_v4_qtp_writer_get_field_count(writer_, record, &fieldCount) != 0) {
                return fail("no record " + std::string(name));
            }

            if (bytes != nullptr) {
                strings_.push_back(symbol);
                bytes = strings_.back().data();
            }

            const size_t valueCount = static_cast<size_t>(fieldCount);

            pending_.push_back({record, bytes, static_cast<int32_t>(symbol.size()), flags, timeMillis, values_.size(),
                                valueCount, {false, false}});
            values_.resize(values_.size() + valueCount, dxfg_v4_qtp_value_t{0, nullptr});

            return true;
        }

        return check(dxfg_v4_qtp_writer_begin_record(writer_, record, bytes, static_cast<int32_t>(symbol.size()),
                                                      flags, timeMillis),
                     "begin record");
    }

    // The slot of a field of the record being collected.
    dxfg_v4_qtp_value_t &slot(int32_t field) {
        Pending &pending = pending_.back();

        if (field < shift()) {
            pending.virtualSet[field] = true;
        }

        return values_[pending.firstValue + static_cast<size_t>(field)];
    }

    bool setString(int32_t field, const std::string &value) {
        if (batch_) {
            strings_.push_back(value);
            slot(field) = {static_cast<int64_t>(value.size()), strings_.back().data()};

            return true;
        }

        return check(dxfg_v4_qtp_writer_set_string(writer_, field, value.data(), static_cast<int32_t>(value.size())),
                     "set string");
    }

    bool setNull(int32_t field) {
        if (batch_) {
            slot(field) = {0, nullptr};

            return true;
        }

        return check(dxfg_v4_qtp_writer_set_string(writer_, field, nullptr, 0), "set null");
    }

    // A SERIAL_OBJECT field: the bytes of the object, or the null object for nullptr.
    bool setBytes(int32_t field, const std::string *bytes) {
        if (batch_) {
            if (bytes == nullptr) {
                slot(field) = {0, nullptr};
            } else {
                strings_.push_back(*bytes);
                slot(field) = {static_cast<int64_t>(bytes->size()), strings_.back().data()};
            }

            return true;
        }

        return check(dxfg_v4_qtp_writer_set_bytes(writer_, field, bytes == nullptr ? nullptr : bytes->data(),
                                                   bytes == nullptr ? 0 : static_cast<int32_t>(bytes->size())),
                     "set bytes");
    }

    bool setInt(int32_t field, int64_t value) {
        // (int) of Java: the low 32 bits.
        const auto number = static_cast<int32_t>(static_cast<uint32_t>(value));

        if (batch_) {
            slot(field) = {number, nullptr};

            return true;
        }

        return check(dxfg_v4_qtp_writer_set_int(writer_, field, number), "set int");
    }

    bool setLong(int32_t field, int64_t value, int32_t type, bool alternate) {
        if (batch_) {
            slot(field) = {value, nullptr};

            return true;
        }

        if (type == WIDE_DECIMAL && alternate) {
            return check(dxfg_v4_qtp_writer_set_wide_decimal(writer_, field, value), "set wide decimal");
        }

        return check(dxfg_v4_qtp_writer_set_long(writer_, field, value), "set long");
    }

    // A decimal field from a double: dxfg_v4_qtp_writer_set_double(), or in a batch (which takes no doubles) the raw
    // value of the conversion of the writer (decimal.cpp, compiled into the test).
    bool setDouble(int32_t field, double value, int32_t type) {
        if (batch_) {
            slot(field) = {type == WIDE_DECIMAL ? tape::decimal::composeWide(value)
                                                : tape::decimal::composeDecimal(value),
                           nullptr};

            return true;
        }

        return check(dxfg_v4_qtp_writer_set_double(writer_, field, value), "set double");
    }

    bool end() {
        if (batch_) {
            return endPending();
        }

        return check(dxfg_v4_qtp_writer_end_record(writer_), "end record");
    }

    bool endPending() {
        Pending &pending = pending_.back();
        dxfg_v4_qtp_value_t *values = values_.data() + pending.firstValue;

        // EventTime and EventSequence: a batch sets both or neither, so the one that is not set gets the time of the
        // record, as dxfg_v4_qtp_writer_begin_record() sets it.
        if (shift() != 0 && (pending.virtualSet[0] || pending.virtualSet[1])) {
            if (!pending.virtualSet[0]) {
                values[0] = {secondsOf(pending.timeMillis), nullptr};
            }

            if (!pending.virtualSet[1]) {
                values[1] = {static_cast<int32_t>(static_cast<uint32_t>(millisOf(pending.timeMillis)) << 22), nullptr};
            }

            if (values[0].value == 0 && values[1].value == 0) {
                result_.error = "spec line " + std::to_string(lineNumber_) +
                                ": EventTime and EventSequence set to 0 cannot be written in a batch";
                return false;
            }
        }

        // Every other record without its trailing values that are not set: the fields after value_count.
        if (pending_.size() % 2 == 0) {
            while (pending.valueCount > 0 && values[pending.valueCount - 1].value == 0 &&
                   values[pending.valueCount - 1].string == nullptr) {
                pending.valueCount--;
            }
        }

        return true;
    }

    bool writeBatch() {
        std::vector<dxfg_v4_qtp_record_t> records(pending_.size());

        for (size_t i = 0; i < pending_.size(); i++) {
            const Pending &pending = pending_[i];
            dxfg_v4_qtp_record_t &record = records[i];

            record.struct_size = sizeof(dxfg_v4_qtp_record_t);
            record.record = pending.record;
            record.symbol = pending.symbol;
            record.symbol_length = pending.symbolLength;
            record.event_flags = pending.flags;
            record.time_millis = pending.timeMillis;
            record.value_count = static_cast<int32_t>(pending.valueCount);
            record.values = pending.valueCount == 0 ? nullptr : values_.data() + pending.firstValue;
        }

        std::vector<int32_t> errors(records.size(), -1);
        int32_t failed = -1;
        const int32_t rc = dxfg_v4_qtp_writer_write_batch(writer_, records.empty() ? nullptr : records.data(),
                                                           static_cast<int32_t>(records.size()), errors.data(),
                                                           &failed);

        pending_.clear();
        values_.clear();
        strings_.clear();

        if (rc != 0) {
            return fail("write batch: " + std::to_string(failed) + " of " + std::to_string(records.size()) +
                        " records failed");
        }

        return true;
    }

    // R <record> <symbol> <flags> <timeMillis> <field>=<value>...
    bool record(const std::vector<std::string> &t, int64_t number) {
        int32_t record = -1;
        int64_t flags = 0;
        int64_t timeMillis = 0;

        if (t.size() < 5 || dxfg_v4_qtp_writer_find_record(writer_, t[1].c_str(), &record) != 0 ||
            !decode(t[3], flags) || !decode(t[4], timeMillis)) {
            result_.error = "spec line " + std::to_string(number) + ": malformed record line";
            return false;
        }

        if (!begin(record, t[2] == "-" ? std::string() : unescape(t[2]), static_cast<int32_t>(flags), timeMillis,
                   t[1].c_str())) {
            return false;
        }

        for (size_t i = 5; i < t.size(); i++) {
            const size_t eq = t[i].find('=');
            const std::string name = t[i].substr(0, eq);
            const std::string value = t[i].substr(eq + 1);
            int32_t field = -1;
            int32_t type = 0;

            if (dxfg_v4_qtp_writer_find_field(writer_, record, name.c_str(), &field) != 0) {
                return fail(t[1] + " has no field " + name);
            }

            // The type of the scheme of the writer (dxscheme.bat), with EventTime and EventSequence of time=field.
            dxfg_v4_qtp_writer_get_field_serial_type(writer_, record, field, &type);

            const bool alternate = (number + static_cast<int64_t>(i)) % 2 == 0;
            int64_t number64 = 0;

            if (value == "N") {
                if (!(type == UTF_CHAR_ARRAY  ? setNull(field)
                      : type == SERIAL_OBJECT ? setBytes(field, nullptr)
                      : isLong(type)          ? setLong(field, 0, type, alternate)
                                              : setInt(field, 0))) {
                    return false;
                }
            } else if (value[0] == 'X') {
                std::string bytes;

                if (type != SERIAL_OBJECT || !hexBytes(value.substr(1), bytes)) {
                    result_.error = "spec line " + std::to_string(number) + ": malformed bytes " + value;
                    return false;
                }

                if (!setBytes(field, &bytes)) {
                    return false;
                }
            } else if (value[0] == 'S') {
                if (!setString(field, unescape(value.substr(1)))) {
                    return false;
                }
            } else if (value[0] == 'D') {
                const char *start = value.c_str() + 1;
                char *end = nullptr;
                const double parsed = std::strtod(start, &end);

                if (end == start || *end != '\0' || (type != WIDE_DECIMAL && type != DECIMAL)) {
                    result_.error = "spec line " + std::to_string(number) + ": malformed double " + value;
                    return false;
                }

                if (!setDouble(field, parsed, type)) {
                    return false;
                }
            } else if (!decode(value, number64)) {
                result_.error = "spec line " + std::to_string(number) + ": malformed value " + value;
                return false;
            } else if (!(isLong(type) ? setLong(field, number64, type, alternate) : setInt(field, number64))) {
                return false;
            }
        }

        return end();
    }

    // Whether a record of the writer has a SERIAL_OBJECT field (Message, Configuration).
    bool hasObject(int32_t record) const {
        int32_t fieldCount = 0;

        dxfg_v4_qtp_writer_get_field_count(writer_, record, &fieldCount);

        for (int32_t f = 0; f < fieldCount; f++) {
            int32_t type = 0;

            if (dxfg_v4_qtp_writer_get_field_serial_type(writer_, record, f, &type) == 0 && type == SERIAL_OBJECT) {
                return true;
            }
        }

        return false;
    }

    // records <variant> <flags> <timeMillis>: every record of the writer without a SERIAL_OBJECT field (Message and
    // Configuration have their own lines in the spec), with the edge values, set by the different setters that take
    // them.
    bool allRecords(int32_t variant, int32_t flags, int64_t timeMillis) {
        int32_t count = 0;
        // The number of the record among those written, which picks its symbol (as the generator counts them).
        int32_t index = 0;

        dxfg_v4_qtp_writer_get_record_count(writer_, &count);

        for (int32_t record = 0; record < count; record++) {
            const char *recordName = nullptr;
            int32_t fieldCount = 0;

            if (hasObject(record)) {
                continue;
            }

            dxfg_v4_qtp_writer_get_record_name(writer_, record, &recordName);
            dxfg_v4_qtp_writer_get_field_count(writer_, record, &fieldCount);
            // The fields of the record itself, after EventTime and EventSequence of time=field.
            fieldCount -= shift();

            if (!begin(record, edge::SYMBOLS[static_cast<size_t>(index + variant) % edge::size(edge::SYMBOLS)],
                       flags, timeMillis, recordName)) {
                return false;
            }

            index++;

            for (int32_t f = 0; f < fieldCount; f++) {
                const char *fieldName = nullptr;
                int32_t type = 0;

                const int32_t field = f + shift();

                dxfg_v4_qtp_writer_get_field_name(writer_, record, field, &fieldName);

                dxfg_v4_qtp_writer_get_field_serial_type(writer_, record, field, &type);

                const uint32_t pick = edge::pick(recordName, fieldName, variant);
                // Which of the setters that take the value: picked by other bits of the same hash.
                const bool alternate = (pick / 7) % 2 == 1;
                bool ok = true;

                if (type == UTF_CHAR_ARRAY) {
                    const size_t index = pick % edge::size(edge::STRINGS);

                    if (index != 0) {
                        ok = setString(field, edge::STRINGS[index]);
                    } else if (alternate) {
                        ok = setNull(field);
                    }
                } else if (type == UTF_CHAR) {
                    const auto codePoint = static_cast<uint32_t>(edge::UTF_CHARS[pick % edge::size(edge::UTF_CHARS)]);

                    ok = alternate ? setString(field, codePoint == 0 ? std::string() : utf8(codePoint))
                                   : setInt(field, codePoint);
                } else if (type == SHORT_STRING) {
                    const size_t index = pick % edge::size(edge::SHORT_STRINGS);

                    ok = alternate ? setString(field, edge::SHORT_STRINGS[index])
                                   : setInt(field, edge::SHORT_STRING_CODES[index]);
                } else if (isLong(type)) {
                    const int64_t value = edge::LONGS[pick % edge::size(edge::LONGS)];

                    // A field that is not set is 0.
                    if (value != 0 || !alternate) {
                        ok = setLong(field, value, type, (pick / 11) % 2 == 1);
                    }
                } else {
                    const int32_t value = edge::INTS[pick % edge::size(edge::INTS)];

                    if (value != 0 || !alternate) {
                        ok = setInt(field, value);
                    }
                }

                if (!ok) {
                    return false;
                }
            }

            if (!end()) {
                return false;
            }
        }

        return true;
    }

    // quotes <records> <symbols> <seed> <batch> <recordsPerMs>
    bool quotes(int32_t count, int32_t symbolCount, uint64_t seed, int32_t batch, int32_t perMs) {
        int32_t quote = -1;

        dxfg_v4_qtp_writer_find_record(writer_, "Quote", &quote);

        const char *names[] = {"BidTime", "BidExchangeCode", "BidPrice", "BidSize",
                               "AskTime", "AskExchangeCode", "AskPrice", "AskSize"};
        int32_t fields[8] = {};

        for (int32_t k = 0; k < 8; k++) {
            if (dxfg_v4_qtp_writer_find_field(writer_, quote, names[k], &fields[k]) != 0) {
                return fail(std::string("Quote has no field ") + names[k]);
            }
        }

        // The times: TIME_SECONDS, or TIME_MILLIS with dxscheme.bat=millis.
        int32_t timeType = 0;

        dxfg_v4_qtp_writer_get_field_serial_type(writer_, quote, fields[0], &timeType);

        const auto setTime = [&](int32_t field, int32_t seconds, int64_t timeMillis) {
            return timeType == TIME_MILLIS ? setLong(field, QuoteGen::millis(seconds, timeMillis), timeType, false)
                                           : setInt(field, seconds);
        };

        QuoteGen gen(seed, symbolCount, perMs);

        for (int32_t i = 0; i < count; i++) {
            gen.next(i);

            const bool alternate = i % 2 == 0;

            if (!begin(quote, gen.symbols[static_cast<size_t>(gen.symbol)], 0, gen.timeMillis, "Quote") ||
                !setTime(fields[0], gen.bidTime, gen.timeMillis) || !setInt(fields[1], gen.bidExchange) ||
                !setLong(fields[2], gen.bidPrice, WIDE_DECIMAL, alternate) ||
                !setLong(fields[3], gen.bidSize, WIDE_DECIMAL, !alternate) ||
                !setTime(fields[4], gen.askTime, gen.timeMillis) ||
                !setInt(fields[5], gen.askExchange) || !setLong(fields[6], gen.askPrice, WIDE_DECIMAL, alternate) ||
                !setLong(fields[7], gen.askSize, WIDE_DECIMAL, !alternate) || !end()) {
                return false;
            }

            if ((i + 1) % batch == 0 && !endBatch()) {
                return false;
            }
        }

        return true;
    }

    // options <records> <symbols> <seed> <batch> <tickMillis> <recordsPerTick>
    bool options(int32_t count, int32_t symbolCount, uint64_t seed, int32_t batch, int32_t tickMillis,
              int32_t perTick) {
        auto gen = std::make_unique<OptionsGenerator>(seed, symbolCount, writer_, shift());

        if (!gen->error.empty()) {
            result_.error = gen->error;
            return false;
        }

        for (int32_t i = 0; i < count; i++) {
            gen->next(i, tickMillis, perTick);

            const auto &kind = gen->kinds[static_cast<size_t>(gen->kind)];

            if (!begin(kind.record, gen->symbols[static_cast<size_t>(gen->symbol)], gen->flags, gen->timeMillis,
                       kind.name.c_str())) {
                return false;
            }

            for (int32_t f = 0; f < kind.fieldCount; f++) {
                const int32_t type = kind.types[static_cast<size_t>(f)];
                const int64_t value = gen->values[static_cast<size_t>(f)];
                const int32_t field = f + shift();
                bool ok = true;

                if (type == UTF_CHAR_ARRAY) {
                    if (value >= 0) {
                        ok = setString(field, OptionsGenerator::string(value));
                    }
                } else if (isLong(type)) {
                    ok = setLong(field, value, type, (i + f) % 2 == 0);
                } else {
                    ok = setInt(field, value);
                }

                if (!ok) {
                    return false;
                }
            }

            if (!end()) {
                return false;
            }

            if ((i + 1) % batch == 0 && !endBatch()) {
                return false;
            }
        }

        return true;
    }
};

// The options of a tape split at the commas outside brackets (compression=zip[level=1]).
std::vector<std::string> splitOptions(const std::string &options) {
    std::vector<std::string> result{};
    std::string current;
    int depth = 0;

    for (const char c : options) {
        if (c == ',' && depth == 0) {
            result.push_back(current);
            current.clear();
            continue;
        }

        depth += c == '[' ? 1 : c == ']' ? -1 : 0;
        current += c;
    }

    if (!current.empty()) {
        result.push_back(current);
    }

    return result;
}

bool isSchemeOption(const std::string &option) {
    return option.rfind("dxscheme.", 0) == 0 || option.rfind("scheme=", 0) == 0;
}

struct SchemeDeleter {
    void operator()(dxfg_v4_qtp_scheme_t *scheme) const {
        dxfg_v4_qtp_scheme_release(scheme);
    }
};

// The scheme of a tape from the file that the generator writes for it (<name>.scheme.txt, its format is at its top);
// null with the error when it cannot be read or built.
std::unique_ptr<dxfg_v4_qtp_scheme_t, SchemeDeleter> readScheme(const std::string &path, std::string &error) {
    std::string text;

    if (!readFile(path, text)) {
        error = "cannot read " + path + ": run the Maven build first (it writes it with QD)";
        return nullptr;
    }

    dxfg_v4_qtp_scheme_t *raw = nullptr;

    if (dxfg_v4_qtp_scheme_new(&raw) != 0) {
        error = "cannot create a scheme";
        return nullptr;
    }

    std::unique_ptr<dxfg_v4_qtp_scheme_t, SchemeDeleter> scheme(raw);
    std::istringstream stream(text);
    std::string line;
    int32_t record = -1;
    int number = 0;
    char message[512] = {};

    while (std::getline(stream, line)) {
        number++;

        const auto t = tokens(line);

        if (t.empty() || t[0][0] == '#') {
            continue;
        }

        const std::string where = path + ":" + std::to_string(number) + ": ";
        int64_t id = 0;
        int64_t value = 0;

        if (t[0] == "R" && t.size() == 4 && decode(t[2], id) && decode(t[3], value)) {
            if (dxfg_v4_qtp_scheme_add_record(scheme.get(), t[1].c_str(), static_cast<int32_t>(id),
                                              static_cast<int32_t>(value), message, sizeof(message), &record) != 0) {
                error = where + message;
                return nullptr;
            }
        } else if (t[0] == "F" && t.size() == 3 && record >= 0 && decode(t[2], value)) {
            if (dxfg_v4_qtp_scheme_add_field(scheme.get(), record, t[1].c_str(), static_cast<int32_t>(value), message,
                                             sizeof(message)) != 0) {
                error = where + message;
                return nullptr;
            }
        } else {
            error = where + "malformed line";
            return nullptr;
        }
    }

    return scheme;
}

} // namespace

bool hasOwnScheme(const SpecTape &tape) {
    for (const auto &option : splitOptions(tape.options)) {
        if (isSchemeOption(option) && option.rfind("dxscheme.bat=", 0) != 0) {
            return true;
        }
    }

    return false;
}

bool readFile(const std::string &path, std::string &content) {
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        return false;
    }

    std::ostringstream stream;

    stream << file.rdbuf();
    content = stream.str();

    return true;
}

bool parseSpec(const std::string &text, Spec &spec, std::string &error) {
    std::istringstream stream(text);
    std::string line;

    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        spec.lines.push_back(line);
    }

    size_t blockStart = 0;
    std::vector<SpecTape> block{};

    const auto closeBlock = [&](size_t end) {
        for (auto &tape : block) {
            tape.to = end;
            spec.tapes.push_back(tape);
        }

        block.clear();
    };

    for (size_t i = 0; i < spec.lines.size(); i++) {
        const auto t = tokens(spec.lines[i]);

        if (t.empty()) {
            continue;
        }

        if (t[0] != "tape") {
            if (block.empty() && blockStart == 0) {
                error = "line " + std::to_string(i + 1) + ": a tape line must come first";
                return false;
            }

            continue;
        }

        closeBlock(i);
        blockStart = i + 1;

        for (size_t k = 1; k < t.size(); k++) {
            if (t[k].rfind("file=", 0) == 0) {
                const std::string file = t[k].substr(5);

                if (block.empty() || file.empty() || file.find_first_of("/\\:") != std::string::npos) {
                    error = "line " + std::to_string(i + 1) + ": not a file name after a tape: " + t[k];
                    return false;
                }

                block.back().file = file;
                continue;
            }

            const size_t colon = t[k].find(':');

            if (colon == 0 || colon == std::string::npos) {
                error = "line " + std::to_string(i + 1) + ": not <name>:<options>: " + t[k];
                return false;
            }

            const std::string name = t[k].substr(0, colon);

            block.push_back({name, t[k].substr(colon + 1), name + ".qds", i + 1, 0});
        }
    }

    closeBlock(spec.lines.size());

    return true;
}

WriteResult writeSpecTape(const Spec &spec, const SpecTape &tape, const std::string &file, bool batch) {
    WriteResult result{};
    std::string options = tape.options;
    std::unique_ptr<dxfg_v4_qtp_scheme_t, SchemeDeleter> scheme{};

    // A scheme of its own: its options are not options of the writer, which takes the scheme that the generator
    // wrote with QD from them.
    if (hasOwnScheme(tape)) {
        options.clear();

        for (const auto &option : splitOptions(tape.options)) {
            if (!isSchemeOption(option)) {
                options += (options.empty() ? "" : ",") + option;
            }
        }

        scheme = readScheme(std::string(TAPE_GOLDEN_DIR) + "/" + tape.name + ".scheme.txt", result.error);

        if (scheme == nullptr) {
            return result;
        }
    }

    const std::string address = "tape:" + file + (options.empty() ? "" : "[" + options + "]");
    dxfg_v4_qtp_writer_t *raw = nullptr;
    char error[512] = {};

    std::remove(file.c_str());

    const int32_t opened =
        scheme == nullptr
            ? dxfg_v4_qtp_writer_open(address.c_str(), error, sizeof(error), &raw)
            : dxfg_v4_qtp_writer_open_with_scheme(address.c_str(), scheme.get(), error, sizeof(error), &raw);

    // The writer has a copy of the scheme.
    scheme.reset();

    if (opened != 0) {
        result.error = "open " + address + ": " + error;
        return result;
    }

    std::unique_ptr<dxfg_v4_qtp_writer_t, WriterDeleter> writer(raw);
    // The virtual time fields: time=field, the default of the text and csv formats too.
    const bool text =
        tape.options.find("format=text") != std::string::npos || tape.options.find("format=csv") != std::string::npos;
    const bool timeFields = tape.options.find("time=field") != std::string::npos ||
                            (text && tape.options.find("time=") == std::string::npos);
    SpecWriter specWriter(raw, timeFields, result, batch);

    for (size_t i = tape.from; i < tape.to; i++) {
        const auto t = tokens(spec.lines[i]);

        if (!t.empty() && !specWriter.line(t, static_cast<int64_t>(i + 1))) {
            return result;
        }
    }

    // The end of the block, as the generator ends it, then the close.
    if (!specWriter.endBatch() || !specWriter.check(dxfg_v4_qtp_writer_close(raw), "close")) {
        return result;
    }

    result.ok = true;

    return result;
}

} // namespace test
} // namespace dxfg
