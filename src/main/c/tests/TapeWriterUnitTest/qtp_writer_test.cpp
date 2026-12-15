// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// A writer of several parts (an address "(a)(b)"): each record is encoded once and goes to every part. The tapes are
// compared byte for byte with the tapes of a writer of one part that took the same calls; the network parts are read by
// the fake peer of net_peer.hpp. The C functions are tested on the library by TapeWriterTest.

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "net_peer.hpp"
#include "writer.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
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
// (the fake peer reads it back), with their event flags, and the ends of the batches.
struct Script {
    struct Step {
        std::string symbol;
        int sequence = 0;
        std::int32_t eventFlags = 0;
        bool endBatch = false;
    };

    std::vector<Step> steps;

    static void put(Writer *writer, const Step &step) {
        if (step.endBatch) {
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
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
        steps.push_back(Step{symbol, sequence & 0x3F, eventFlags, false});
        put(writer, steps.back());
    }

    void endBatch(Writer *writer) {
        steps.push_back(Step{std::string(), 0, 0, true});
        put(writer, steps.back());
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

TEST_CASE("qtp writer: the errors of an address of several parts, and no file is made before they are found") {
    WriterDirectory directory("errors");
    const std::string tape = "tape:" + directory.file("a.qds");

    CHECK(has(openFailure("(" + tape + ")(tape:" + directory.file("b.txt") + "[format=text])"),
              "A text tape must be the only part"));
    CHECK(has(openFailure("(" + tape + "[time=field])(tape:" + directory.file("b.qds") + ")"),
              "time=field must be given to all the tapes"));
    CHECK(has(openFailure("(" + tape + "[dxscheme.bat=seconds])(:0[dxscheme.bat=millis])"), "different dxscheme.bat"));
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

} // namespace

TEST_CASE("qtp writer: a tape that fails fails the writer, while a network part never does") {
    WriterDirectory directory("tape-fails");
    NetPartTiming timing = peer::fastTiming();
    WriterConfig config;
    config.netTiming = &timing;
    config.clock = &fixedClock;
    config.bufferSize = 64;
    config.syncFlushMillis = 10;
    config.fileHook.beforeWrite = &FullGzipDisk::beforeWrite;
    const std::string address = "(tape:" + directory.file("a.qds") + "[time=none])(:0)(tape:" +
                                directory.file("b.qds.gz") + "[time=none])";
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
    dxfg_v4_qtp_part_status_t status{};
    REQUIRE(writer->partStatus(1, status));
    CHECK(status.state == DXFG_V4_QTP_PART_STATE_NO_CONNECTION);
    CHECK(status.dropped_no_connection > 0);
    CHECK(writer->close() == DXFG_EXECUTE_FAIL);
    CHECK(writer->error().code == DXFG_V4_QTP_ERROR_IO);
    CHECK_FALSE(fileBytes(directory.file("a.qds")).empty());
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
    for (const bool withFlags : {true, false}) {
        INFO(withFlags);
        std::vector<std::unique_ptr<Consumer>> consumers;
        consumers.push_back(std::make_unique<Consumer>());
        peer::Wire &wire = consumers[0]->wire;
        NetSocket listener;
        Error error;
        REQUIRE(listener.listen("127.0.0.1:0", error));
        WriterDirectory directory("tape-and-hub");
        const std::string tape = "tape:" + directory.file("a.qds") + "[time=none]";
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

            const dxfg_v4_qtp_part_status_t status = writer.status(1);
            CHECK(status.kind == DXFG_V4_QTP_PART_CONNECT);
            CHECK(status.state == DXFG_V4_QTP_PART_STATE_STREAMING);
            CHECK(status.sent >= 5);
            CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(script.replay("tape:" + directory.file("alone.qds") + "[time=none]") ==
              fileBytes(directory.file("a.qds")));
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

    // The peers read nothing: the records fill the sockets and then the rings, which drop the rest.
    Script script;
    const auto allFull = [&] {
        for (int i = 0; i < PARTS; i++) {
            if (writer.status(i).dropped_pressure == 0) {
                return false;
            }
        }

        return true;
    };

    const std::int64_t deadline = peer::nowMillis() + 30000;

    while (!allFull() && peer::nowMillis() < deadline) {
        for (int i = 0; i < 1000; i++) {
            Script::put(writer.writer, Script::Step{"AAPL", i & 0x3F, 0, false});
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

} // namespace dxfg::tape::test
