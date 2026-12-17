// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// A writer of several parts (an address "(a)(b)"): each record is encoded once and goes to every part. The tapes are
// compared byte for byte with the tapes of a writer of one part that took the same calls; the network parts are read by
// the fake peer of net_peer.hpp. The C functions are tested on the library by TapeWriterTest.

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "net_peer.hpp"
#include "writer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace dxfg::tape::test {

namespace {

using Bytes = std::vector<unsigned char>;

struct WriterDirectory {
    std::filesystem::path path;

    explicit WriterDirectory(const char *name) {
        path = std::filesystem::temp_directory_path() /
               (std::string("dxfg-qtp-writer-") + name + "-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    ~WriterDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        return (path / name).string();
    }
};

Bytes fileBytes(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The wall clock of the writers of the tests: time=message and the dates of the compressed tapes do not differ between
// two writers.
std::int64_t fixedClock() {
    return 1796040000000LL;
}

// A writer released at the end of the scope, on the fixed clock; the times of its network parts are those of the tests.
struct Opened {
    NetPartTiming timing = peer::fastTiming();
    WriterConfig config;
    Writer *writer = nullptr;

    explicit Opened(const std::string &address, const NetPartTiming *netTiming = nullptr) {
        if (netTiming != nullptr) {
            timing = *netTiming;
        }

        config.netTiming = &timing;
        config.clock = &fixedClock;
        Error error;
        writer = Writer::open(address.c_str(), error, &config);
        REQUIRE_MESSAGE(writer != nullptr, error.message);
    }

    Opened(const Opened &) = delete;
    Opened &operator=(const Opened &) = delete;

    ~Opened() {
        Writer::release(writer);
    }

    Writer *operator->() const {
        return writer;
    }

    dxfg_v4_qtp_part_status_t status(int32_t part) const {
        dxfg_v4_qtp_part_status_t status{};
        REQUIRE(writer->partStatus(part, status));
        return status;
    }
};

// The open of the address fails: its message.
std::string openFailure(const std::string &address) {
    Error error;
    Writer *writer = Writer::open(address.c_str(), error);
    CHECK(writer == nullptr);
    Writer::release(writer);
    CHECK(error.code == DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);
    return error.message;
}

bool has(const std::string &text, const char *part) {
    return text.find(part) != std::string::npos;
}

// The calls of a test, so that a writer of one part can take them again: Quotes whose last field holds the sequence
// (the fake peer reads it back), with their event flags, records of another kind with no field set, and the ends of the
// batches.
struct Script {
    struct Step {
        std::string symbol;
        int sequence = 0;
        std::int32_t eventFlags = 0;
        bool endBatch = false;
        // The record of a step that is not a Quote, else -1.
        std::int32_t record = -1;
    };

    std::vector<Step> steps;

    static void put(Writer *writer, const Step &step) {
        if (step.endBatch) {
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            return;
        }

        if (step.record >= 0) {
            REQUIRE(writer->beginRecord(step.record, step.symbol.data(), static_cast<int32_t>(step.symbol.size()),
                                        step.eventFlags, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            return;
        }

        const std::int32_t quote = peer::quoteIndex();
        const scheme::Record &record = scheme::RECORDS[quote];
        const scheme::Field &last = record.fields[record.fieldCount - 1];
        int32_t field = -1;
        REQUIRE(writer->findField(quote, last.name, &field) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->beginRecord(quote, step.symbol.data(), static_cast<int32_t>(step.symbol.size()),
                                    step.eventFlags, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        const bool isLong =
            last.serialType == qd::WIDE_DECIMAL || last.serialType == qd::LONG || last.serialType == qd::TIME_MILLIS;
        REQUIRE((isLong ? writer->setLong(field, step.sequence) : writer->setInt(field, step.sequence)) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    void quote(Writer *writer, const std::string &symbol, int sequence, std::int32_t eventFlags = 0) {
        steps.push_back(Step{symbol, sequence & 0x3F, eventFlags, false, -1});
        put(writer, steps.back());
    }

    void endBatch(Writer *writer) {
        steps.push_back(Step{std::string(), 0, 0, true, -1});
        put(writer, steps.back());
    }

    void other(Writer *writer, std::int32_t record, const std::string &symbol) {
        steps.push_back(Step{symbol, 0, 0, false, record});
        put(writer, steps.back());
    }

    // The records written, the ends of the batches aside.
    std::uint64_t records() const {
        std::uint64_t count = 0;

        for (const Step &step : steps) {
            count += step.endBatch ? 0 : 1;
        }

        return count;
    }

    // The bytes of a tape of one part that takes the same calls.
    Bytes replay(const std::string &address) const {
        {
            Opened writer(address);

            for (const Step &step : steps) {
                put(writer.writer, step);
            }

            REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        const std::size_t options = address.find('[');
        std::string path = address.substr(0, options);

        if (path.rfind("tape:", 0) == 0) {
            path.erase(0, 5);
        }

        return fileBytes(path);
    }
};

// Some batches of Quotes, REMOVE_EVENT among them.
void writeSample(Script &script, Writer *writer) {
    script.quote(writer, "AAPL", 1);
    script.quote(writer, "IBM", 2, 0x04);
    script.quote(writer, "AAPL", 3, qd::REMOVE_EVENT);
    script.endBatch(writer);
    script.quote(writer, "IBM", 4, qd::REMOVE_EVENT | 0x04);
    script.quote(writer, "IBM", 5);
    script.endBatch(writer);
}

// A fake peer of a part: it greets the part and subscribes to the symbols.
struct Consumer {
    peer::Wire wire;

    void greet(const char *opt = "hs") {
        wire.send(peer::distributor(opt));
        wire.send(peer::describeRecords());
    }
};

// Waits until each part of the writer from `first` streams.
void waitStreaming(const Opened &writer, int32_t first, int32_t count) {
    REQUIRE(peer::waitUntil([&] {
        for (int32_t i = first; i < first + count; i++) {
            if (writer.status(i).state != DXFG_V4_QTP_PART_STATE_STREAMING) {
                return false;
            }
        }

        return true;
    }));
}

// Each consumer subscribes to AAPL and IBM, and the writer writes AAPL until each has one: from then on every record
// reaches each of them. A marker behind those records clears them.
void subscribeAll(Script &script, Writer *writer, std::vector<std::unique_ptr<Consumer>> &consumers) {
    for (auto &consumer : consumers) {
        consumer->wire.send(peer::tickerSubscription({"AAPL", "IBM"}));
    }

    const auto allHave = [&](const std::function<bool(const peer::Wire &)> &condition) {
        const std::int64_t deadline = peer::nowMillis() + peer::WAIT_MILLIS;

        while (peer::nowMillis() < deadline) {
            bool all = true;

            for (auto &consumer : consumers) {
                consumer->wire.pump(2);
                all = all && condition(consumer->wire);
            }

            if (all) {
                return true;
            }
        }

        return false;
    };

    const std::int64_t deadline = peer::nowMillis() + peer::WAIT_MILLIS;
    bool reached = false;

    // A record written before a subscription arrives is filtered out: write again until each consumer has one.
    while (!reached && peer::nowMillis() < deadline) {
        script.quote(writer, "AAPL", 0);
        script.endBatch(writer);
        reached = true;

        for (auto &consumer : consumers) {
            consumer->wire.pump(20);
            reached = reached && !consumer->wire.received.empty();
        }
    }

    REQUIRE(reached);
    script.quote(writer, "AAPL", 63);
    script.endBatch(writer);
    REQUIRE(allHave([](const peer::Wire &wire) {
        return !wire.received.empty() && wire.received.back().sequence == 63;
    }));

    for (auto &consumer : consumers) {
        consumer->wire.received.clear();
    }
}

// The sequences that a consumer received, and whether each came in the form of REMOVE_EVENT.
std::vector<std::pair<int, bool>> receivedOf(const peer::Wire &wire) {
    std::vector<std::pair<int, bool>> received;

    for (const peer::Received &item : wire.received) {
        received.emplace_back(item.sequence, item.removed);
    }

    return received;
}

// The strings of the fields of writeEveryField(): ASCII, empty, null, UTF-8 of 2 to 4 bytes (a pair of surrogates in
// CESU-8), and a long one.
const char *const STRINGS[] = {"plain", "", nullptr, "\xc3\x9c" "n\xc3\xaf" "c\xc3\xb6" "de \xf0\x9f\x98\x80", "with space",
                               "a string of some length that takes more than one line of a narrow buffer, "
                               "longer than sixty four bytes"};
// The symbols: a penta cipher, a string of UTF-8 (two bytes per char), a long ASCII one, the empty one.
const char *const SYMBOLS[] = {"AAPL", "\xd0\xa4\xd0\xac\xd0\xae", "./ABZ25-ABH26:XYZ", ""};

bool hasBytesField(const scheme::Record &record) {
    for (int32_t i = 0; i < record.fieldCount; i++) {
        if (record.fields[i].serialType == qd::SERIAL_OBJECT) {
            return true;
        }
    }

    return false;
}

// Each record that a text tape takes (no SERIAL_OBJECT field) with each field set by the calls of its serial type: in
// the order of the fields (pass 0), in the reverse order (pass 1, the stored form), or as a batch (pass 2). Some have
// REMOVE_EVENT or other flags, some a time.
void writeEveryField(Writer *writer, int pass) {
    std::vector<dxfg_v4_qtp_record_t> batch;
    std::vector<std::vector<dxfg_v4_qtp_value_t>> values;
    values.reserve(scheme::RECORD_COUNT);

    for (int32_t r = 0; r < scheme::RECORD_COUNT; r++) {
        const scheme::Record &record = scheme::RECORDS[r];

        if (hasBytesField(record)) {
            continue;
        }

        INFO(record.name);
        const char *symbol = SYMBOLS[(r + pass) % 4];
        const auto symbolLength = static_cast<int32_t>(std::strlen(symbol));
        const int32_t eventFlags = r % 5 == 0 ? qd::REMOVE_EVENT : r % 3 == 0 ? 0x04 : 0;
        // The first record has no time: the text tapes that write times take a sample of the clock.
        const std::int64_t timeMillis = r % 2 == 1 ? 1796040000123LL + r : 0;
        std::vector<int32_t> fields(static_cast<std::size_t>(record.fieldCount));

        for (int32_t f = 0; f < record.fieldCount; f++) {
            REQUIRE(writer->findField(r, record.fields[f].name, &fields[f]) == DXFG_EXECUTE_SUCCESSFULLY);
        }

        if (pass == 2) {
            values.emplace_back(static_cast<std::size_t>(fields.empty() ? 0 : fields.back() + 1),
                                dxfg_v4_qtp_value_t{0, nullptr});
            std::vector<dxfg_v4_qtp_value_t> &row = values.back();

            for (int32_t f = 0; f < record.fieldCount; f++) {
                dxfg_v4_qtp_value_t &value = row[static_cast<std::size_t>(fields[f])];

                switch (record.fields[f].serialType) {
                case qd::UTF_CHAR_ARRAY:
                    value.string = STRINGS[(r + f) % 6];
                    value.value = value.string != nullptr ? static_cast<int64_t>(std::strlen(value.string)) : 0;
                    break;
                case qd::UTF_CHAR:
                    value.value = 0xDC + f;
                    break;
                case qd::LONG:
                case qd::TIME_MILLIS:
                    value.value = 1796040000000LL + r * 1000 + f;
                    break;
                default:
                    value.value = r * 7 + f;
                    break;
                }
            }

            dxfg_v4_qtp_record_t item{};
            item.struct_size = sizeof(dxfg_v4_qtp_record_t);
            item.record = r;
            item.symbol = symbol;
            item.symbol_length = symbolLength;
            item.event_flags = eventFlags;
            item.time_millis = timeMillis;
            item.value_count = static_cast<int32_t>(row.size());
            item.values = row.data();
            batch.push_back(item);
            continue;
        }

        REQUIRE(writer->beginRecord(r, symbol, symbolLength, eventFlags, timeMillis) == DXFG_EXECUTE_SUCCESSFULLY);

        for (int32_t k = 0; k < record.fieldCount; k++) {
            const int32_t f = pass == 0 ? k : record.fieldCount - 1 - k;
            const int32_t field = fields[f];
            int32_t result = DXFG_EXECUTE_FAIL;

            switch (record.fields[f].serialType) {
            case qd::UTF_CHAR_ARRAY: {
                const char *string = STRINGS[(r + f + pass) % 6];
                result = writer->setString(field, string,
                                           string != nullptr ? static_cast<int32_t>(std::strlen(string)) : 0);
                break;
            }
            case qd::UTF_CHAR:
                result = f % 2 == 0 ? writer->setString(field, "\xc3\x9c", 2) : writer->setInt(field, 'Z');
                break;
            case qd::SHORT_STRING:
                result = writer->setString(field, "AB", 2);
                break;
            case qd::WIDE_DECIMAL:
                result = writer->setDouble(field, r + 0.25);
                break;
            case qd::DECIMAL:
                result = writer->setDouble(field, 1.5);
                break;
            case qd::LONG:
            case qd::TIME_MILLIS:
                result = writer->setLong(field, 1796040000000LL + r * 1000 + f);
                break;
            default:
                result = writer->setInt(field, r * 7 + f);
                break;
            }

            REQUIRE(result == DXFG_EXECUTE_SUCCESSFULLY);
        }

        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);

        if (r % 4 == 3) {
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        }
    }

    if (pass == 2) {
        int32_t failed = -1;
        REQUIRE(writer->writeBatch(batch.data(), static_cast<int32_t>(batch.size()), nullptr, &failed) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(failed == 0);
    }

    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
}

// The path of the file of a tape address: without "tape:" and the options.
std::string pathOf(const std::string &address) {
    std::string path = address.substr(0, address.find('['));
    return path.rfind("tape:", 0) == 0 ? path.substr(5) : path;
}

// Opens the address with the buffer size, writes every field in each pass and closes.
void writeEveryFieldTo(const std::string &address, std::size_t bufferSize) {
    NetPartTiming timing = peer::fastTiming();
    WriterConfig config;
    config.netTiming = &timing;
    config.clock = &fixedClock;
    config.bufferSize = bufferSize;
    // No timed flush of a compressed tape: where one falls depends on how fast the test runs, and it changes the bytes.
    config.syncFlushMillis = std::int64_t{24} * 3600 * 1000;
    Error error;
    Writer *writer = Writer::open(address.c_str(), error, &config);
    REQUIRE_MESSAGE(writer != nullptr, error.message);
    const std::unique_ptr<Writer, void (*)(Writer *)> releaser(writer, &Writer::release);

    for (int pass = 0; pass < 3; pass++) {
        INFO("pass " << pass);
        writeEveryField(writer, pass);
    }

    REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
}

} // namespace

TEST_CASE("qtp writer: one part in parentheses writes the bytes of the address without them") {
    WriterDirectory directory("one");
    const std::string address = "tape:" + directory.file("one.qds") + "[time=none]";
    Script script;

    {
        Opened writer("(" + address + ")");
        CHECK(writer->partCount() == 1);
        const dxfg_v4_qtp_part_status_t status = writer.status(0);
        CHECK(status.kind == DXFG_V4_QTP_PART_TAPE);
        CHECK(status.state == DXFG_V4_QTP_PART_STATE_OPEN);
        CHECK(status.sent == 0);
        writeSample(script, writer.writer);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    const Bytes bytes = fileBytes(directory.file("one.qds"));
    CHECK(script.replay("tape:" + directory.file("plain.qds") + "[time=none]") == bytes);
}

TEST_CASE("qtp writer: each tape of an address gets the bytes that a writer of that tape alone writes") {
    // The opt of each tape decides whether a record of REMOVE_EVENT keeps the flag (the writer encodes both forms);
    // time=field adds the time fields, time=message the heartbeats.
    for (const char *options : {"time=none", "time=field", "time=message"}) {
        INFO(options);
        WriterDirectory directory("tapes");
        const std::string first = "tape:" + directory.file("first.qds") + "[" + options + ",opt=hs]";
        const std::string second = "tape:" + directory.file("second.qds.gz") + "[" + options + ",opt=]";
        const std::string third = directory.file("third.qds") + "[" + options + "]";
        Script script;

        {
            Opened writer("(" + first + ")(" + second + ")(" + third + ")");
            CHECK(writer->partCount() == 3);

            for (int32_t i = 0; i < 3; i++) {
                CHECK(writer.status(i).kind == DXFG_V4_QTP_PART_TAPE);
                CHECK(writer.status(i).state == DXFG_V4_QTP_PART_STATE_OPEN);
            }

            writeSample(script, writer.writer);
            CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(script.replay("tape:" + directory.file("first-alone.qds") + "[" + options + ",opt=hs]") ==
              fileBytes(directory.file("first.qds")));
        CHECK(script.replay("tape:" + directory.file("second-alone.qds.gz") + "[" + options + ",opt=]") ==
              fileBytes(directory.file("second.qds.gz")));
        CHECK(script.replay(directory.file("third-alone.qds") + "[" + options + "]") ==
              fileBytes(directory.file("third.qds")));
    }
}

TEST_CASE("qtp writer: csv and blob tapes next to binary and text ones: each tape gets the bytes that a writer of that "
          "tape alone writes") {
    // With a binary tape (the writer's own tape is the text one) and without (the own tape is the csv one, the blob
    // tapes are the only binary form).
    for (const char *options : {"time=none", "time=field"}) {
        for (const bool withBinary : {true, false}) {
            INFO(options);
            INFO(withBinary);
            WriterDirectory directory("csv-blob");
            const auto tape = [&directory, options](const char *name, const char *format) {
                return "tape:" + directory.file(name) + "[" + format + options + "]";
            };
            const char *const parts[][3] = {{"binary.qds", "binary-alone.qds", ""},
                                            {"text.txt", "text-alone.txt", "format=text,"},
                                            {"csv.csv", "csv-alone.csv", "format=csv,"},
                                            {"ibm.qds", "ibm-alone.qds", "format=blob:Quote:IBM,"},
                                            {"aapl.qds.gz", "aapl-alone.qds.gz", "format=blob:Quote:AAPL,"}};
            // Without the binary tape, the text one goes too, so that the csv tape is the writer's own.
            const auto included = [withBinary](const char *format) {
                return withBinary || (format[0] != '\0' && std::strcmp(format, "format=text,") != 0);
            };
            std::string all;

            for (const auto &part : parts) {
                if (included(part[2])) {
                    all += "(" + tape(part[0], part[2]) + ")";
                }
            }

            Script script;

            {
                Opened writer(all);
                writeSample(script, writer.writer);
                CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
            }

            for (const auto &part : parts) {
                if (included(part[2])) {
                    INFO(part[0]);
                    CHECK(script.replay(tape(part[1], part[2])) == fileBytes(directory.file(part[0])));
                }
            }
        }
    }
}

TEST_CASE("qtp writer: the errors of an address of several parts, and no file is made before they are found") {
    WriterDirectory directory("errors");
    const std::string tape = "tape:" + directory.file("a.qds");

    CHECK(has(openFailure("(" + tape + ")(tape:" + directory.file("b.txt") + "[format=text,time=field])"),
              "time=field must be given to all the tapes"));
    CHECK(has(openFailure("(" + tape + "[time=field])(tape:" + directory.file("b.qds") + ")"),
              "time=field must be given to all the tapes"));
    CHECK(has(openFailure("(" + tape + "[dxscheme.bat=seconds])(:0[dxscheme.bat=millis])"), "different dxscheme.bat"));
    // Profile.Shares: as it is in a blob tape, divided by 1000 in a binary tape and a network part.
    const std::string profileBlob = "(tape:" + directory.file("profile.qds") + "[format=blob:Profile:IBM])";
    CHECK(has(openFailure(profileBlob + "(" + tape + ")"), "A blob tape of Profile"));
    CHECK(has(openFailure("(" + tape + ")" + profileBlob), "A blob tape of Profile"));
    CHECK(has(openFailure(profileBlob + "(:0)"), "A blob tape of Profile"));
    CHECK(has(openFailure("(tape:" + directory.file("blob.qds") + "[format=blob:Quote:IBM:X])"),
              "Must be \"blob:<record>:<symbol>\""));
    CHECK(has(openFailure("(" + tape + ")(:0[time=none])"), "is an option of a tape, not of a network part"));
    CHECK(has(openFailure("(:0[compression=gzip])"), "is an option of a tape, not of a network part"));
    CHECK(has(openFailure("(:0[color=red])"), "Unsupported option \"color\" of a network part"));
    CHECK(has(openFailure("(:0[bufferSize=64k])"), "Unsupported bufferSize=64k"));
    CHECK(has(openFailure("(:0[bufferSize=2Gi])"), "Unsupported bufferSize=2Gi"));
    CHECK(!openFailure("(" + tape + ")(").empty());
    CHECK(!openFailure("(" + tape + ")()").empty());
    CHECK_FALSE(std::filesystem::exists(directory.file("a.qds")));

    // The limits of bufferSize are taken, and dxscheme.bat given once is the scheme of all the parts.
    Opened smallest("(:0[bufferSize=64Ki])(:0[bufferSize=4Mi])(" + tape + "[dxscheme.bat=millis])");
    CHECK(smallest->partCount() == 3);
    CHECK(smallest->close() == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("qtp writer: a part that fails to open after a tape") {
    WriterDirectory directory("open-fails");
    const std::string first = directory.file("a.qds");
    const std::string kept = "a tape of an earlier run";

    {
        std::ofstream out(first, std::ios::binary);
        out << kept;
    }

    const auto firstText = [&first] {
        const Bytes bytes = fileBytes(first);
        return std::string(bytes.begin(), bytes.end());
    };

    SUBCASE("a busy port: the network parts open first, so the tape is not touched") {
        Opened busy("(:0)");
        const std::string port = std::to_string(busy.status(0).port);
        Error error;
        Writer *writer = Writer::open(("(tape:" + first + ")(:" + port + ")").c_str(), error);
        CHECK(writer == nullptr);
        Writer::release(writer);
        CHECK(error.message[0] != '\0');
        CHECK(firstText() == kept);
    }

    SUBCASE("a tape that cannot be created: the tapes before it stay empty, with no end") {
        Error error;
        Writer *writer =
            Writer::open(("(tape:" + first + ")(tape:" + directory.file("missing/b.qds") + ")").c_str(), error);
        CHECK(writer == nullptr);
        Writer::release(writer);
        CHECK(error.message[0] != '\0');
        CHECK(firstText().empty());
        CHECK_FALSE(std::filesystem::exists(directory.file("missing")));
    }

    SUBCASE("a compressed tape before a tape that cannot be created gets no end of its stream") {
        const std::string compressed = directory.file("c.qds.gz");
        Error error;
        Writer *writer =
            Writer::open(("(tape:" + compressed + ")(tape:" + directory.file("missing/b.qds") + ")").c_str(), error);
        CHECK(writer == nullptr);
        Writer::release(writer);
        CHECK(error.message[0] != '\0');
        CHECK(fileBytes(compressed).empty());
    }
}

namespace {

// A full disk under the compressed tapes only: the file hook fails each write that starts a gzip stream, which is the
// first write of a compressed file. The other tapes write as usual.
struct FullGzipDisk {
    static bool beforeWrite(void *, const void *data, std::size_t size, Error &error) {
        const auto *bytes = static_cast<const unsigned char *>(data);

        if (size >= 2 && bytes[0] == 0x1f && bytes[1] == 0x8b) {
            error.set(DXFG_V4_QTP_ERROR_IO, "No space left on the device (test)");
            return false;
        }

        return true;
    }
};

// The writer of the tapes firstName and failingName (compressed, on the full disk), with a listening part between them
// or not.
void checkFailingTape(const char *firstName, const char *failingName, bool listening = true) {
    INFO(firstName << " and " << failingName << (listening ? " with a listening part" : ""));
    WriterDirectory directory("tape-fails");
    NetPartTiming timing = peer::fastTiming();
    WriterConfig config;
    config.netTiming = &timing;
    config.clock = &fixedClock;
    config.bufferSize = 64;
    config.syncFlushMillis = 10;
    config.fileHook.beforeWrite = &FullGzipDisk::beforeWrite;
    const std::string first = directory.file(firstName);
    const std::string address =
        "(tape:" + first + ")" + (listening ? "(:0)" : "") + "(tape:" + directory.file(failingName) + ")";
    Error error;
    Writer *writer = Writer::open(address.c_str(), error, &config);
    REQUIRE_MESSAGE(writer != nullptr, error.message);
    const std::unique_ptr<Writer, void (*)(Writer *)> releaser(writer, &Writer::release);
    const int32_t quote = peer::quoteIndex();
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    int batches = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    // The listening part has no peer and drops each record: the writer goes on until the compressed tape fails.
    while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
        result = writer->beginRecord(quote, "IBM", 3, 0, 0);

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endRecord();
        }

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endBatch();
            batches++;
        }
    }

    REQUIRE(result == DXFG_EXECUTE_FAIL);
    CHECK(batches > 0);
    CHECK(writer->error().code == DXFG_V4_QTP_ERROR_IO);
    CHECK(has(writer->error().message, "No space left on the device (test)"));

    // The error stays; the parts still tell their state, and the close ends them all and returns the error.
    CHECK(writer->beginRecord(quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(writer->error().code == DXFG_V4_QTP_ERROR_IO);
    if (listening) {
        dxfg_v4_qtp_part_status_t status{};
        REQUIRE(writer->partStatus(1, status));
        CHECK(status.state == DXFG_V4_QTP_PART_STATE_NO_CONNECTION);
        CHECK(status.dropped_no_connection > 0);
    }

    CHECK(writer->close() == DXFG_EXECUTE_FAIL);
    CHECK(writer->error().code == DXFG_V4_QTP_ERROR_IO);
    CHECK_FALSE(fileBytes(pathOf(first)).empty());
}

} // namespace

TEST_CASE("qtp writer: a tape that fails fails the writer, while a network part never does") {
    // The compressed tape that fails: binary after a binary tape, binary or text after a text tape (the writer then
    // takes the calls as for text).
    checkFailingTape("a.qds[time=none]", "b.qds.gz[time=none]");
    checkFailingTape("a.txt[format=text,time=none]", "b.qds.gz[time=none]");
    checkFailingTape("a.txt[format=text,time=none]", "b.txt.gz[format=text,time=none]");
    // Text tapes only: no binary form is encoded, the frame goes to each.
    checkFailingTape("a.txt[format=text,time=none]", "b.txt.gz[format=text,time=none]", false);
}

TEST_CASE("qtp writer: the status of each part, and the error of a part that cannot connect") {
    // A port that nobody listens on.
    NetSocket unused;
    Error error;
    REQUIRE(unused.listen("127.0.0.1:0", error));
    const std::string refused = "127.0.0.1:" + std::to_string(unused.port());
    unused.close();

    WriterDirectory directory("status");
    Opened writer("(tape:" + directory.file("a.qds") + ")(:0)(" + refused + ")");
    REQUIRE(writer->partCount() == 3);
    CHECK(writer.status(0).kind == DXFG_V4_QTP_PART_TAPE);
    const dxfg_v4_qtp_part_status_t listening = writer.status(1);
    CHECK(listening.kind == DXFG_V4_QTP_PART_LISTEN);
    CHECK(listening.state == DXFG_V4_QTP_PART_STATE_NO_CONNECTION);
    CHECK(listening.port > 0);
    CHECK(writer.status(2).kind == DXFG_V4_QTP_PART_CONNECT);
    CHECK(writer.status(2).port == 0);

    dxfg_v4_qtp_part_status_t status{};
    CHECK_FALSE(writer->partStatus(3, status));
    CHECK_FALSE(writer->partStatus(-1, status));

    // The tape and the listening part have no error; the connecting one has the one of its last attempt.
    Error partError;
    REQUIRE(writer->partError(0, partError));
    CHECK(partError.message[0] == '\0');
    REQUIRE(writer->partError(1, partError));
    CHECK(partError.message[0] == '\0');
    CHECK(peer::waitUntil([&] {
        return writer->partError(2, partError) && partError.message[0] != '\0';
    }));
    CHECK_FALSE(writer->partError(3, partError));

    // Records with no consumer are dropped by the network parts, counted, and written to the tape.
    Script script;
    script.quote(writer.writer, "AAPL", 1);
    script.endBatch(writer.writer);
    CHECK(peer::waitUntil([&] {
        return writer.status(1).dropped_no_connection == 1;
    }));
    CHECK(writer->error().code == DXFG_V4_QTP_ERROR_NONE);
    CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("qtp writer: a tape and a connecting part: the peer receives the records, the tape has the bytes of one "
          "tape") {
    // A text tape too: the writer takes the calls as for text and encodes the binary form for the part.
    for (const bool withFlags : {true, false})
    for (const char *tapeName : {"a.qds[time=none]", "a.txt[format=text,time=none]"}) {
        const std::string label = std::string(withFlags ? "opt=hs " : "opt= ") + tapeName;
        INFO(label);
        std::vector<std::unique_ptr<Consumer>> consumers;
        consumers.push_back(std::make_unique<Consumer>());
        peer::Wire &wire = consumers[0]->wire;
        NetSocket listener;
        Error error;
        REQUIRE(listener.listen("127.0.0.1:0", error));
        WriterDirectory directory("tape-and-hub");
        const std::string tape = "tape:" + directory.file(tapeName);
        Script script;

        {
            Opened writer("(" + tape + ")(127.0.0.1:" + std::to_string(listener.port()) + ")");
            REQUIRE(peer::waitUntil([&] {
                return listener.accept(wire.socket, 50, error) == NetResult::OK;
            }));
            consumers[0]->greet(withFlags ? "hs" : "");
            waitStreaming(writer, 1, 1);
            subscribeAll(script, writer.writer, consumers);
            writeSample(script, writer.writer);
            REQUIRE(wire.waitFor([&] {
                return wire.received.size() == 5;
            }));

            // A peer with opt=hs keeps REMOVE_EVENT: such records come in its form, without the sequence.
            const std::vector<std::pair<int, bool>> expected =
                withFlags
                    ? std::vector<std::pair<int, bool>>{{1, false}, {2, false}, {0, true}, {0, true}, {5, false}}
                    : std::vector<std::pair<int, bool>>{{1, false}, {2, false}, {3, false}, {4, false}, {5, false}};
            CHECK(receivedOf(wire) == expected);

            // The part counts the records after the send returns: the peer may have them before.
            CHECK(peer::waitUntil([&] {
                return writer.status(1).sent >= 5;
            }));
            const dxfg_v4_qtp_part_status_t status = writer.status(1);
            CHECK(status.kind == DXFG_V4_QTP_PART_CONNECT);
            CHECK(status.state == DXFG_V4_QTP_PART_STATE_STREAMING);
            CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        const std::string alone = std::string(tapeName).replace(0, 1, "alone");
        CHECK(script.replay("tape:" + directory.file(alone.c_str())) == fileBytes(pathOf(tape)));
    }
}

TEST_CASE("qtp writer: eight listening parts, each consumer receives every record") {
    constexpr int PARTS = 8;
    std::string address;

    for (int i = 0; i < PARTS; i++) {
        address += "(:0)";
    }

    Opened writer(address);
    REQUIRE(writer->partCount() == PARTS);
    std::vector<std::unique_ptr<Consumer>> consumers;

    for (int i = 0; i < PARTS; i++) {
        const dxfg_v4_qtp_part_status_t status = writer.status(i);
        REQUIRE(status.kind == DXFG_V4_QTP_PART_LISTEN);
        consumers.push_back(std::make_unique<Consumer>());
        Error error;
        REQUIRE(
            consumers.back()->wire.socket.connect(("127.0.0.1:" + std::to_string(status.port)).c_str(), 5000, error));
        consumers.back()->greet(i % 2 == 0 ? "hs" : "");
    }

    waitStreaming(writer, 0, PARTS);
    Script script;
    subscribeAll(script, writer.writer, consumers);

    for (int i = 0; i < 40; i++) {
        // The flags of the first record differ from those before it: they go to a peer that takes them.
        script.quote(writer.writer, i % 2 == 0 ? "AAPL" : "IBM", i, i == 0 ? 0x04 : 0);

        if (i % 10 == 9) {
            script.endBatch(writer.writer);
        }
    }

    for (int i = 0; i < PARTS; i++) {
        INFO(i);
        peer::Wire &wire = consumers[i]->wire;
        REQUIRE(wire.waitFor([&] {
            return wire.received.size() == 40;
        }));

        for (int sequence = 0; sequence < 40; sequence++) {
            CHECK(wire.received[sequence].sequence == sequence);
            CHECK(wire.received[sequence].symbol == (sequence % 2 == 0 ? "AAPL" : "IBM"));
        }

        CHECK(wire.received[0].hasFlags == (i % 2 == 0));
    }

    CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("qtp writer: the close of several parts whose peers stop reading takes one linger, not one per part") {
    constexpr int PARTS = 4;
    constexpr int LINGER = 500;
    NetPartTiming timing = peer::fastTiming();
    timing.lingerMillis = LINGER;
    std::string address;

    for (int i = 0; i < PARTS; i++) {
        address += "(:0[bufferSize=64Ki])";
    }

    Opened writer(address, &timing);
    std::vector<std::unique_ptr<Consumer>> consumers;

    for (int i = 0; i < PARTS; i++) {
        consumers.push_back(std::make_unique<Consumer>());
        Error error;
        REQUIRE(consumers.back()->wire.socket.connect(("127.0.0.1:" + std::to_string(writer.status(i).port)).c_str(),
                                                      5000, error));
        consumers.back()->greet();
        peer::subscribeToEverything(consumers.back()->wire);
    }

    waitStreaming(writer, 0, PARTS);

    // The peers read nothing: the records fill the sockets and then the rings, and the parts conflate the rest (Quotes).
    Script script;
    const auto allFull = [&] {
        for (int i = 0; i < PARTS; i++) {
            if (writer.status(i).dropped_pressure + writer.status(i).conflated == 0) {
                return false;
            }
        }

        return true;
    };

    const std::int64_t deadline = peer::nowMillis() + 30000;

    while (!allFull() && peer::nowMillis() < deadline) {
        for (int i = 0; i < 1000; i++) {
            Script::put(writer.writer, Script::Step{"AAPL", i & 0x3F, 0, false, -1});
        }

        REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    REQUIRE(allFull());
    const std::int64_t start = peer::nowMillis();
    CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    const std::int64_t elapsed = peer::nowMillis() - start;
    MESSAGE("The close took " << elapsed << " ms");
    CHECK(elapsed < LINGER * PARTS * 3 / 4);
}

namespace {

// Every record written to a network part, once it is counted: sent, filtered, conflated or dropped.
std::uint64_t countedOf(const dxfg_v4_qtp_part_status_t &status) {
    return static_cast<std::uint64_t>(status.sent + status.filtered + status.conflated + status.dropped_no_connection +
                                      status.dropped_pressure);
}

// A tape and a part that connects to a fake peer, which subscribes to every Quote and reads nothing until it is told.
struct PressureWriter {
    NetSocket listener;
    WriterDirectory directory{"pressure"};
    std::string tape;
    std::vector<std::unique_ptr<Consumer>> consumers;
    Script script;
    std::unique_ptr<Opened> writer;
    std::int64_t slowest = 0;

    PressureWriter() {
        Error error;
        REQUIRE(listener.listen("127.0.0.1:0", error));
        tape = "tape:" + directory.file("a.qds[time=none]");
        consumers.push_back(std::make_unique<Consumer>());
        writer = std::make_unique<Opened>("(" + tape + ")(127.0.0.1:" + std::to_string(listener.port()) +
                                          "[bufferSize=64Ki])");
        REQUIRE(peer::waitUntil([&] {
            return listener.accept(wire().socket, 50, error) == NetResult::OK;
        }));
        consumers[0]->greet();
        waitStreaming(*writer, 1, 1);
        // The subscription to every Quote goes first: it is applied once the records of subscribeAll() come through.
        peer::subscribeToEverything(wire());
        subscribeAll(script, writer->writer, consumers);
    }

    peer::Wire &wire() {
        return consumers[0]->wire;
    }

    dxfg_v4_qtp_part_status_t status() const {
        return writer->status(1);
    }

    // A Quote, and the longest time that one took.
    void quote(const std::string &symbol, int sequence) {
        const std::int64_t start = peer::nowMillis();
        script.quote(writer->writer, symbol, sequence);
        slowest = std::max(slowest, peer::nowMillis() - start);
    }

    // The peer reads until the part has counted every record written.
    void drain() {
        REQUIRE(wire().waitFor([&] { return countedOf(status()) == script.records(); }, 60000));
    }

    // The tape has the bytes of a tape that takes the same calls alone.
    void checkTape() {
        REQUIRE((*writer)->close() == DXFG_EXECUTE_SUCCESSFULLY);
        writer.reset();
        CHECK(script.replay("tape:" + directory.file("alone.qds[time=none]")) == fileBytes(pathOf(tape)));
    }
};

} // namespace

TEST_CASE("qtp writer: a peer that reads slowly: the part conflates the Quotes, the latest of each symbol arrives, no "
          "call waits, and the tape next to it has every record") {
    PressureWriter test;
    constexpr int SYMBOLS = 500;
    // Symbols of letters only, so that each is a cipher (the fake peer reads ciphers).
    std::vector<std::string> symbols;
    std::map<std::string, std::size_t> indexOf;

    for (int s = 0; s < SYMBOLS; s++) {
        symbols.push_back(std::string("S") + static_cast<char>('A' + s / 26) + static_cast<char>('A' + s % 26));
        indexOf[symbols.back()] = static_cast<std::size_t>(s);
    }

    std::vector<int> latest(SYMBOLS, -1);
    int i = 0;
    const auto write = [&](int count) {
        for (int j = 0; j < count; j++, i++) {
            test.quote(symbols[static_cast<std::size_t>(i % SYMBOLS)], i);
            latest[static_cast<std::size_t>(i % SYMBOLS)] = i & 0x3F;
        }

        test.script.endBatch(test.writer->writer);
    };

    // The peer reads nothing: the records fill the socket and then the ring, and the part conflates the rest. The table
    // may empty while the socket buffers of the system still grow, so the writes go on until it holds keys.
    const std::int64_t deadline = peer::nowMillis() + 30000;
    const auto underPressure = [&] {
        const dxfg_v4_qtp_part_status_t status = test.status();
        return status.conflated > 0 && status.conflation_table_size > 0;
    };

    while (!underPressure() && peer::nowMillis() < deadline) {
        write(1000);
    }

    REQUIRE(underPressure());
    write(5000);

    // The peer reads everything: the last Quote of each symbol is the last that it receives of that symbol (the part
    // counts what it sent before the peer has read it).
    test.drain();
    std::vector<int> received(SYMBOLS, -1);
    std::size_t seen = 0;
    CHECK(test.wire().waitFor([&] {
        const std::vector<peer::Received> &items = test.wire().received;

        for (; seen < items.size(); seen++) {
            const auto found = indexOf.find(items[seen].symbol);

            if (found != indexOf.end()) {
                received[found->second] = items[seen].sequence;
            }
        }

        return received == latest;
    }));
    const dxfg_v4_qtp_part_status_t status = test.status();
    CHECK(status.conflation_table_size == 0);
    CHECK(status.dropped_pressure == 0);
    // No call waited for the network (a call is a copy; this is the bound of a loaded machine).
    CHECK(test.slowest < 500);
    test.checkTape();
}

TEST_CASE("qtp writer: a peer that reads slowly: the part drops the TimeAndSale that do not fit and counts them, and "
          "the tape next to it has every record") {
    PressureWriter test;
    std::int32_t timeAndSale = -1;

    for (std::int32_t record = 0; record < scheme::RECORD_COUNT; record++) {
        if (std::strcmp(scheme::RECORDS[record].name, "TimeAndSale") == 0) {
            timeAndSale = record;
        }
    }

    REQUIRE(timeAndSale >= 0);
    int i = 0;
    // The peer reads nothing: the Quotes fill the socket until the part is under pressure.
    const std::int64_t deadline = peer::nowMillis() + 30000;

    while (test.status().conflated == 0 && peer::nowMillis() < deadline) {
        for (int j = 0; j < 1000; j++, i++) {
            test.quote("AAPL", i);
        }

        test.script.endBatch(test.writer->writer);
    }

    REQUIRE(test.status().conflated > 0);

    // Then TimeAndSale, which the ring takes while it has room: the rest is dropped. The writes go on until a drop,
    // since the socket buffers of the system may still grow.
    const std::int64_t dropDeadline = peer::nowMillis() + 30000;

    while (test.status().dropped_pressure == 0 && peer::nowMillis() < dropDeadline) {
        for (int j = 0; j < 1000; j++) {
            test.script.other(test.writer->writer, timeAndSale, "AAPL");
        }

        test.script.endBatch(test.writer->writer);
    }

    REQUIRE(test.status().dropped_pressure > 0);
    test.drain();
    const dxfg_v4_qtp_part_status_t status = test.status();
    CHECK(status.dropped_pressure > 0);
    CHECK(status.conflation_table_size == 0);
    test.checkTape();
}

TEST_CASE("qtp writer: text tapes next to binary tapes: each tape gets the bytes that a writer of that tape alone "
          "writes") {
    // The times of the binary tapes, of the writer's own text tape (the first text one) and of the other text tape:
    // the samples of the clock go to the text tapes that write times, the time fields to all or none.
    const char *const variants[][3] = {{"time=none", "time=none", "time=message"},
                                       {"time=field", "time=field", "time=field"},
                                       {"time=message", "time=text", "time=none"}};

    struct Case {
        std::size_t bufferSize;
        bool withBinary;
    };
    // A buffer of 64 bytes takes no frame whole: each goes piece by piece. The text tapes go with the binary ones or
    // alone (no binary form is encoded then).
    const Case cases[] = {{0, true}, {64, true}, {0, false}, {64, false}};

    for (const auto &variant : variants) {
        for (const Case &c : cases) {
            const std::string label = std::string(variant[0]) + " " + variant[1] + " " + variant[2] + ", buffer " +
                                      std::to_string(c.bufferSize) +
                                      (c.withBinary ? ", with binary tapes" : ", text tapes only");
            INFO(label);
            WriterDirectory directory("text-and-tapes");
            struct Part {
                const char *name;
                const char *alone;
                std::string options;
                bool binary;
            };
            const Part parts[] = {
                {"first.qds", "first-alone.qds", std::string(variant[0]) + ",opt=hs", true},
                {"text.txt", "text-alone.txt", std::string("format=text,") + variant[1], false},
                {"second.qds.gz", "second-alone.qds.gz", std::string(variant[0]) + ",opt=", true},
                {"other.txt.gz", "other-alone.txt.gz", std::string("format=text,") + variant[2] + ",opt=", false}};
            const auto address = [&directory](const char *name, const std::string &options) {
                return "tape:" + directory.file(name) + "[" + options + "]";
            };
            std::string all;

            for (const Part &part : parts) {
                if (c.withBinary || !part.binary) {
                    all += "(" + address(part.name, part.options) + ")";
                }
            }

            writeEveryFieldTo(all, c.bufferSize);

            for (const Part &part : parts) {
                if (c.withBinary || !part.binary) {
                    INFO(std::string(part.name));
                    writeEveryFieldTo(address(part.alone, part.options), 0);
                    CHECK(fileBytes(directory.file(part.alone)) == fileBytes(directory.file(part.name)));
                }
            }
        }
    }
}

TEST_CASE("qtp writer: a text tape next to a binary one and a listening part: the status of the parts, the records "
          "that a text tape cannot write") {
    WriterDirectory directory("text-parts");
    const std::string binary = "tape:" + directory.file("a.qds") + "[time=none]";
    const std::string text = "tape:" + directory.file("b.txt") + "[format=text,time=none]";
    Script script;

    {
        Opened writer("(" + binary + ")(:0)(" + text + ")");
        REQUIRE(writer->partCount() == 3);
        CHECK(writer.status(0).kind == DXFG_V4_QTP_PART_TAPE);
        CHECK(writer.status(0).state == DXFG_V4_QTP_PART_STATE_OPEN);
        CHECK(writer.status(1).kind == DXFG_V4_QTP_PART_LISTEN);
        CHECK(writer.status(2).kind == DXFG_V4_QTP_PART_TAPE);
        CHECK(writer.status(2).state == DXFG_V4_QTP_PART_STATE_OPEN);
        script.quote(writer.writer, "AAPL", 1);

        // A record with a SERIAL_OBJECT field fails in a writer with a text tape, and the writer goes on.
        int32_t message = -1;

        for (int32_t r = 0; r < scheme::RECORD_COUNT; r++) {
            if (hasBytesField(scheme::RECORDS[r])) {
                message = r;
                break;
            }
        }

        REQUIRE(message >= 0);
        CHECK(writer->beginRecord(message, "AAPL", 4, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(writer->error().code == DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);
        CHECK(has(writer->error().message, "write it with a writer of binary and blob tapes and network parts only"));
        script.quote(writer.writer, "IBM", 2, qd::REMOVE_EVENT);
        script.endBatch(writer.writer);
        CHECK(peer::waitUntil([&] {
            return writer.status(1).dropped_no_connection == 2;
        }));
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(script.replay("tape:" + directory.file("a-alone.qds") + "[time=none]") == fileBytes(directory.file("a.qds")));
    CHECK(script.replay("tape:" + directory.file("b-alone.txt") + "[format=text,time=none]") ==
          fileBytes(directory.file("b.txt")));
}

} // namespace dxfg::tape::test
