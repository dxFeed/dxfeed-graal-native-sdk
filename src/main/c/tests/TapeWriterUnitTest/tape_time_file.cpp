// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The time file of time=long and time=text (FileWriterImpl of QD): its name, its lines, its compression, the marks of
// the binary mode across the buffers and the errors of the file. The bytes of whole tapes against QD are the goldens
// of TapeWriterGoldenTest; these cases check what the goldens do not reach. The file sorts after main.cpp (see
// tape_compression.cpp: the time zone of the C runtime).

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "platform.hpp"
#include "scheme.hpp"
#include "writer.hpp"

// After the headers of the writer: zlib.h makes its names macros (Z_PREFIX).
#include "TapeContainers.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace dxfg::tape::test {

namespace {

// 2026-11-30 12:00:00 UTC, 08:30 in GMT-03:30.
constexpr std::int64_t NOON = 1796040000000;

std::int64_t timeNoonClock() {
    return NOON;
}

#ifdef _WIN32
constexpr const char *EOL = "\r\n";
#else
constexpr const char *EOL = "\n";
#endif

struct TimeDirectory {
    std::filesystem::path path;

    explicit TimeDirectory(const char *name) {
        path = std::filesystem::temp_directory_path() /
               (std::string("dxfg-tape-time-") + name + "-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    TimeDirectory(const TimeDirectory &) = delete;
    TimeDirectory &operator=(const TimeDirectory &) = delete;

    ~TimeDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        return (path / name).string();
    }
};

std::string readBytes(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "Cannot read ", path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool exists(const std::string &path) {
    std::error_code ignored;
    return std::filesystem::exists(path, ignored);
}

std::int32_t quote() {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, "Quote") == 0) {
            return i;
        }
    }

    FAIL("no record Quote");
    return -1;
}

// A writer released at the end of the scope.
struct TimeWriter {
    Writer *writer = nullptr;

    explicit TimeWriter(const std::string &address, const WriterConfig *config = nullptr) {
        Error error;
        writer = Writer::open(address.c_str(), error, config);
        REQUIRE_MESSAGE(writer != nullptr, error.message);
    }

    TimeWriter(const TimeWriter &) = delete;
    TimeWriter &operator=(const TimeWriter &) = delete;

    ~TimeWriter() {
        Writer::release(writer);
    }

    Writer *operator->() const {
        return writer;
    }
};

// The error of an open that fails, "" when the writer opens.
std::string openError(const std::string &address, const WriterConfig *config = nullptr) {
    Error error;
    Writer *writer = Writer::open(address.c_str(), error, config);

    if (writer != nullptr) {
        Writer::release(writer);
        return "";
    }

    return error.message;
}

// A Quote record of the symbol at the time; the result of the first call that fails.
std::int32_t writeQuote(Writer *writer, const char *symbol, std::int64_t timeMillis, std::int32_t bidTime = 1) {
    const std::int32_t record = quote();
    std::int32_t field = -1;
    REQUIRE(writer->findField(record, "BidTime", &field) == DXFG_EXECUTE_SUCCESSFULLY);
    std::int32_t result =
        writer->beginRecord(record, symbol, static_cast<std::int32_t>(std::strlen(symbol)), 0, timeMillis);

    if (result == DXFG_EXECUTE_SUCCESSFULLY) {
        result = writer->setInt(field, bidTime);
    }

    return result == DXFG_EXECUTE_SUCCESSFULLY ? writer->endRecord() : result;
}

// The batches of the tests: a time repeats within a batch and across two batches, then two new times.
void writeBatches(Writer *writer) {
    REQUIRE(writeQuote(writer, "AAPL", NOON + 123) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writeQuote(writer, "IBM", NOON + 123) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writeQuote(writer, "MSFT", NOON + 123) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writeQuote(writer, "MSFT", NOON + 1124) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writeQuote(writer, "IBM", NOON + 2125) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
}

void closeWriter(const TimeWriter &writer) {
    REQUIRE_MESSAGE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY, writer->error().message);
}

// The lines of a time file: "<time>:<position>" each, ended by the line separator of the platform.
struct TimeLine {
    std::string time;
    std::uint64_t position = 0;
};

std::vector<TimeLine> timeLines(const std::string &text) {
    std::vector<TimeLine> lines;
    std::size_t at = 0;
    const std::size_t eol = std::strlen(EOL);

    while (at < text.size()) {
        const std::size_t end = text.find(EOL, at);
        REQUIRE_MESSAGE(end != std::string::npos, "A line without the separator of the platform: ", text.substr(at));
        const std::string line = text.substr(at, end - at);
        REQUIRE_MESSAGE(line.find('\n') == std::string::npos, "A line with another separator: ", line);
        const std::size_t colon = line.rfind(':');
        REQUIRE_MESSAGE(colon != std::string::npos, "A line without a position: ", line);
        lines.push_back({line.substr(0, colon), std::stoull(line.substr(colon + 1))});
        at = end + eol;
    }

    return lines;
}

std::string unpackFile(const std::string &path, bool zip) {
    std::string data;
    std::string error;
    dxfg::test::TapeContainer container;
    REQUIRE_MESSAGE(dxfg::test::readContainer(readBytes(path), zip, data, container, error), error);
    return data;
}

// The name of the first entry of a zip file.
std::string zipEntryName(const std::string &bytes) {
    REQUIRE(bytes.size() >= 30);
    const auto length = static_cast<std::size_t>(dxfg::test::containers::le(bytes, 26, 2));
    REQUIRE(bytes.size() >= 30 + length);
    return bytes.substr(30, length);
}

// A disk that fills up for the time file: its writes from the given one fail.
struct FullTimeDisk {
    int writes = 0;
    int failFrom = 1;

    static bool beforeWrite(void *context, const void *, std::size_t, Error &error) {
        auto *self = static_cast<FullTimeDisk *>(context);

        if (++self->writes >= self->failFrom) {
            error.set(DXFG_V4_QTP_ERROR_IO, "No space left on the device (time file test)");
            return false;
        }

        return true;
    }
};

// Sets the variable TZ of the C runtime for a scope and loads it.
struct TimeFileZone {
    std::string previous;
    bool hadPrevious = false;

    explicit TimeFileZone(const char *zone) {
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

    TimeFileZone(const TimeFileZone &) = delete;
    TimeFileZone &operator=(const TimeFileZone &) = delete;

    ~TimeFileZone() {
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

} // namespace

TEST_CASE("time file: time=long marks each new time at the position of its bytes, in lines of the platform") {
    TimeDirectory directory("long");
    const std::string tape = directory.file("x.qds");
    WriterConfig config;
    config.clock = &timeNoonClock;

    {
        TimeWriter writer(tape + "[time=long]", &config);
        writeBatches(writer.writer);
        closeWriter(writer);
    }

    const std::string data = readBytes(tape);
    const std::string text = readBytes(directory.file("x.time"));
    const auto lines = timeLines(text);

    REQUIRE(lines.size() == 3);
    CHECK(lines[0].time == std::to_string(NOON + 123));
    CHECK(lines[1].time == std::to_string(NOON + 1124));
    CHECK(lines[2].time == std::to_string(NOON + 2125));
    // The first data follows the header (DESCRIBE_PROTOCOL with time=long); the later ones follow the earlier data.
    CHECK(lines[0].position > 0);
    CHECK(data.find("long") < lines[0].position);
    CHECK(lines[0].position < lines[1].position);
    CHECK(lines[1].position < lines[2].position);
    CHECK(lines[2].position < data.size());
    // No heartbeats: the time is in the time file only, so a tape of time=none has the same data after its header.
    CHECK(data.find("MSFT") > lines[0].position);
}

TEST_CASE("time file: a tape closed without records leaves the tape and its time file empty") {
    for (const std::string format : {"", "format=text,"}) {
        for (const std::string time : {"long", "text"}) {
            const std::string options = "[" + format + "time=" + time + "]";
            CAPTURE(options);
            TimeDirectory directory("empty");
            const std::string tape = directory.file("x.qds");

            {
                TimeWriter writer(tape + options);
                closeWriter(writer);
            }

            // The header comes with the first data, so both files stay empty.
            CHECK(readBytes(tape).empty());
            CHECK(readBytes(directory.file("x.time")).empty());
        }
    }
}

TEST_CASE("time file: the positions are those of the bytes, whatever the buffers and the lists of the marks") {
    TimeDirectory directory("buffers");
    std::string expectedData;
    std::string expectedTime;

    for (const std::size_t bufferSize : {std::size_t{0}, std::size_t{256}, std::size_t{100}, std::size_t{64}}) {
        CAPTURE(bufferSize);
        const std::string name = "b" + std::to_string(bufferSize) + ".qds";
        const std::string tape = directory.file(name.c_str());
        WriterConfig config;
        config.clock = &timeNoonClock;
        config.bufferSize = bufferSize;

        {
            TimeWriter writer(tape + "[time=long]", &config);

            // A new time for each record of one symbol, in batches of 50: a mark comes every few bytes (a message of a
            // record with all but one field 0, the symbol the same as before), more often than one for 16 bytes, so the
            // list of the marks of a buffer fills before the buffer does.
            for (int i = 0; i < 300; i++) {
                REQUIRE(writeQuote(writer.writer, "A", NOON + 10000 + i, 0) == DXFG_EXECUTE_SUCCESSFULLY);

                if (i % 50 == 49) {
                    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
                }
            }

            // Then other symbols, some batches with two times.
            for (int i = 0; i < 300; i++) {
                const std::string symbol = "S" + std::to_string(i % 7);
                REQUIRE(writeQuote(writer.writer, symbol.c_str(), NOON + i / 2, i) == DXFG_EXECUTE_SUCCESSFULLY);

                if (i % 3 == 2) {
                    REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
                }
            }

            closeWriter(writer);
        }

        const std::string data = readBytes(tape);
        const std::string timeFile = readBytes(directory.file(("b" + std::to_string(bufferSize) + ".time").c_str()));

        if (bufferSize == 0) {
            expectedData = data;
            expectedTime = timeFile;
            CHECK(timeLines(timeFile).size() > 16);
        } else {
            CHECK(data == expectedData);
            CHECK(timeFile == expectedTime);
        }
    }
}

TEST_CASE("time file: time=text writes the times as QD's TimeFormat with the zone and the milliseconds") {
    TimeFileZone zone("XXX3:30");
    TimeDirectory directory("text");
    const std::string tape = directory.file("x.qds");
    WriterConfig config;
    config.clock = &timeNoonClock;

    {
        TimeWriter writer(tape + "[time=text]", &config);
        writeBatches(writer.writer);
        closeWriter(writer);
    }

    const auto lines = timeLines(readBytes(directory.file("x.time")));

    REQUIRE(lines.size() == 3);
    CHECK(lines[0].time == "20261130-083000.123-0330");
    CHECK(lines[1].time == "20261130-083001.124-0330");
    CHECK(lines[2].time == "20261130-083002.125-0330");
    CHECK(readBytes(tape).find("text") != std::string::npos);
}

TEST_CASE("time file: the positions of the text format are those of its lines, after the header") {
    TimeDirectory directory("format-text");
    const std::string tape = directory.file("x.txt");
    WriterConfig config;
    config.clock = &timeNoonClock;

    {
        TimeWriter writer(tape + "[format=text,time=long]", &config);
        writeBatches(writer.writer);
        closeWriter(writer);
    }

    const std::string data = readBytes(tape);
    const auto lines = timeLines(readBytes(directory.file("x.time")));

    REQUIRE(lines.size() == 3);
    // The header is the first line (==DXP3 with time=long); the data of the first time follows it.
    CHECK(data.compare(0, 6, "==DXP3") == 0);
    CHECK(data.find("\ttime=long\t") < lines[0].position);
    CHECK(lines[0].position == data.find('\n') + 1);

    for (std::size_t i = 1; i < lines.size(); i++) {
        CAPTURE(lines[i].position);
        REQUIRE(lines[i].position < data.size());
        // A later mark is at the start of the line of its first record.
        CHECK(data[lines[i].position - 1] == '\n');
        CHECK(data.compare(lines[i].position, 6, "Quote\t") == 0);
    }
}

TEST_CASE("time file: its name, as FileUtils.getTimeFilePath of QD") {
    struct Case {
        const char *file;
        const char *timeFile;
        bool zip;
        bool compressed;
    };

    const Case cases[] = {
        {"x.qds", "x.time", false, false},
        {"x", "x.time", false, false},
        {"x.qds.gz", "x.time.gz", false, true},
        // The extension of the compression in another case is not stripped, though it compresses.
        {"x.QDS.GZ", "x.QDS.time", false, true},
        {"x.txt.zip", "x.time.zip", true, true},
        {"x.y.qds", "x.y.time", false, false},
    };

    for (const auto &item : cases) {
        CAPTURE(item.file);
        TimeDirectory directory("name");
        const std::string tape = directory.file(item.file);
        WriterConfig config;
        config.clock = &timeNoonClock;

        {
            TimeWriter writer(tape + "[time=long]", &config);
            writeBatches(writer.writer);
            closeWriter(writer);
        }

        const std::string timePath = directory.file(item.timeFile);
        REQUIRE(exists(timePath));
        const std::string text = item.compressed ? unpackFile(timePath, item.zip) : readBytes(timePath);
        CHECK(timeLines(text).size() == 3);

        if (item.zip) {
            // The entry is named as the file without ".zip" (ZipOutputStream of StreamCompression).
            CHECK(zipEntryName(readBytes(timePath)) == "x.time");
        }
    }
}

TEST_CASE("time file: the option compression compresses the time file too") {
    TimeDirectory directory("option");
    const std::string tape = directory.file("x.qds");
    WriterConfig config;
    config.clock = &timeNoonClock;

    {
        TimeWriter writer(tape + "[time=long,compression=gzip]", &config);
        writeBatches(writer.writer);
        closeWriter(writer);
    }

    CHECK(timeLines(unpackFile(directory.file("x.time"), false)).size() == 3);
}

TEST_CASE("time file: a file named .time is rejected for time=long and time=text only") {
    TimeDirectory directory("reject");
    const std::string message = "File extension must differ from \".time\" when timestamps are written";

    CHECK(openError(directory.file("t.time") + "[time=long]").find(message) != std::string::npos);
    CHECK(openError(directory.file("t.time") + "[time=text]").find(message) != std::string::npos);
    CHECK(openError(directory.file("t.time.gz") + "[time=long]").find(message) != std::string::npos);
    CHECK(openError(directory.file("t.time.zip") + "[time=text]").find(message) != std::string::npos);
    CHECK(!exists(directory.file("t.time")));

    // The extension is compared in its case, and only the name of the file counts.
    CHECK(openError(directory.file("t.time") + "[time=message]").empty());
#if defined(_WIN32)
    // A file system without case: the time file t.time is the tape t.TIME itself, which the writer holds open.
    CHECK(!openError(directory.file("t.TIME") + "[time=long]").empty());
#elif !defined(__APPLE__)
    // (Not on macOS, whose file system has no case by default either: the two files would be one.)
    CHECK(openError(directory.file("t.TIME") + "[time=long]").empty());
#endif
    std::filesystem::create_directories(directory.path / "d.time");
    CHECK(openError(directory.file("d.time") + "/tape[time=long]").empty());
}

TEST_CASE("time file: the option time takes long and text, and names the others in its error") {
    TimeDirectory directory("option-error");
    const std::string error = openError(directory.file("x.qds") + "[time=day]");

    CHECK(error.find("Unsupported time=day: message, none, field, long or text") != std::string::npos);
}

TEST_CASE("time file: a time file that cannot be created fails the open, and an existing tape keeps its content") {
    for (const std::string name : {"x.qds", "x.qds.gz", "x.qds.zip"}) {
        CAPTURE(name);
        TimeDirectory directory("create");
        std::filesystem::create_directories(directory.path / ("x.time" + name.substr(5)));
        const std::string tape = directory.file(name.c_str());
        {
            std::ofstream out(tape, std::ios::binary);
            out << "old tape";
        }

        CHECK(!openError(tape + "[time=long]").empty());
        CHECK(readBytes(tape) == "old tape");
    }
}

TEST_CASE("time file: a full disk under the time file fails the writer") {
    for (const bool compressed : {false, true}) {
        CAPTURE(compressed);
        TimeDirectory directory("full");
        const std::string tape = directory.file(compressed ? "x.qds.gz" : "x.qds");
        FullTimeDisk disk;
        WriterConfig config;
        config.clock = &timeNoonClock;
        config.timeFileHook = {&disk, &FullTimeDisk::beforeWrite};

        TimeWriter writer(tape + "[time=long]", &config);

        // The file thread writes the time lines after the data: a later call or the close reports the error.
        std::int32_t result = DXFG_EXECUTE_SUCCESSFULLY;

        for (int i = 0; i < 10 && result == DXFG_EXECUTE_SUCCESSFULLY; i++) {
            result = writeQuote(writer.writer, "AAPL", NOON + i);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                result = writer->endBatch();
            }
        }

        const std::int32_t closed = writer->close();

        CHECK(closed == DXFG_EXECUTE_FAIL);
        CHECK(std::string(writer->error().message).find("time file test") != std::string::npos);
        CHECK(disk.writes >= 1);
    }
}

} // namespace dxfg::tape::test
