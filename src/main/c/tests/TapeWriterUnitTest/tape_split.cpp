// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The split tapes of FileWriterImpl of QD (split, tmpDir, storageTime, storageSize): the checks of the names and the
// values of the options, the files of the periods, the idle close, the retention, the moves from tmpDir and a failed
// rotation. The bytes of whole split tapes against QD are the goldens of TapeWriterGoldenTest; these cases check what
// the goldens do not reach. The file sorts after main.cpp (see tape_compression.cpp: the time zone of the C runtime).

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "platform.hpp"
#include "scheme.hpp"
#include "tape_files.hpp"
#include "writer.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace dxfg::tape::test {

namespace {

// 2026-11-30 12:00:00 UTC, 08:30 in GMT-03:30: the files of a second after it are named 20261130-083000-0330 on.
constexpr std::int64_t NOON = 1796040000000;
constexpr std::int64_t HOUR = 3600000;

std::int64_t splitNoonClock() {
    return NOON;
}

// The retention clock of the storageTime case: 3.5 s after noon.
std::int64_t splitLaterClock() {
    return NOON + 3500;
}

// The idle clock of the idle close, which the cases move.
std::atomic<std::int64_t> idleNow{0};

std::int64_t splitIdleClock() {
    return idleNow.load();
}

struct SplitDirectory {
    std::filesystem::path path;

    explicit SplitDirectory(const char *name) {
        path = std::filesystem::temp_directory_path() /
               (std::string("dxfg-tape-split-") + name + "-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    SplitDirectory(const SplitDirectory &) = delete;
    SplitDirectory &operator=(const SplitDirectory &) = delete;

    ~SplitDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        return (path / name).string();
    }
};

// The names of the files in a directory, sorted; none when it does not exist.
std::vector<std::string> namesIn(const std::filesystem::path &directory) {
    std::vector<std::string> names;
    std::error_code error;

    for (const auto &entry : std::filesystem::directory_iterator(directory, error)) {
        names.push_back(entry.path().filename().string());
    }

    std::sort(names.begin(), names.end());
    return names;
}

std::string readSplitBytes(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "Cannot read ", path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool existsPath(const std::string &path) {
    std::error_code ignored;
    return std::filesystem::exists(path, ignored);
}

std::int32_t quoteRecord() {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, "Quote") == 0) {
            return i;
        }
    }

    FAIL("no record Quote");
    return -1;
}

// A writer released at the end of the scope.
struct SplitWriter {
    Writer *writer = nullptr;

    explicit SplitWriter(const std::string &address, const WriterConfig *config = nullptr) {
        Error error;
        writer = Writer::open(address.c_str(), error, config);
        REQUIRE_MESSAGE(writer != nullptr, error.message);
    }

    SplitWriter(const SplitWriter &) = delete;
    SplitWriter &operator=(const SplitWriter &) = delete;

    ~SplitWriter() {
        Writer::release(writer);
    }

    Writer *operator->() const {
        return writer;
    }
};

// The error of an open that fails, "" when the writer opens.
std::string splitOpenError(const std::string &address, const WriterConfig *config = nullptr) {
    Error error;
    Writer *writer = Writer::open(address.c_str(), error, config);

    if (writer != nullptr) {
        Writer::release(writer);
        return "";
    }

    return error.message;
}

bool has(const std::string &text, const char *part) {
    return text.find(part) != std::string::npos;
}

// A Quote record of AAPL at the time; the result of the first call that fails.
std::int32_t writeAt(Writer *writer, std::int64_t timeMillis, std::int32_t bidTime = 1) {
    const std::int32_t record = quoteRecord();
    std::int32_t field = -1;
    REQUIRE(writer->findField(record, "BidTime", &field) == DXFG_EXECUTE_SUCCESSFULLY);
    std::int32_t result = writer->beginRecord(record, "AAPL", 4, 0, timeMillis);

    if (result == DXFG_EXECUTE_SUCCESSFULLY) {
        result = writer->setInt(field, bidTime);
    }

    return result == DXFG_EXECUTE_SUCCESSFULLY ? writer->endRecord() : result;
}

// A batch of one record at the time.
void batchAt(Writer *writer, std::int64_t timeMillis) {
    REQUIRE_MESSAGE(writeAt(writer, timeMillis) == DXFG_EXECUTE_SUCCESSFULLY, writer->error().message);
    REQUIRE_MESSAGE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY, writer->error().message);
}

void closeSplit(const SplitWriter &writer) {
    REQUIRE_MESSAGE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY, writer->error().message);
}

// A whole file of a binary tape: the header (DESCRIBE_PROTOCOL), the description of Quote and the footer.
void checkBinaryFile(const std::string &path) {
    CAPTURE(path);
    const std::string bytes = readSplitBytes(path);
    REQUIRE(!bytes.empty());
    CHECK(bytes.find("DXP3") < 8);
    CHECK(has(bytes, "Quote"));
    CHECK(bytes.back() == '\0');
}

// A whole file of a text tape: the header, the description of Quote and the footer "==".
void checkTextFile(const std::string &path) {
    CAPTURE(path);
    const std::string text = readSplitBytes(path);
    CHECK(text.rfind("==DXP3", 0) == 0);
    CHECK(has(text, "=Quote"));
    CHECK(text.size() >= 3);
    CHECK(has(text.substr(text.size() - 4), "=="));
}

// Waits up to 10 s for a file to appear.
bool waitFor(const std::string &path) {
    for (int i = 0; i < 2000; i++) {
        if (existsPath(path)) {
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    return false;
}

// Sets the variable TZ of the C runtime for a scope and loads it.
struct SplitZone {
    std::string previous;
    bool hadPrevious = false;

    explicit SplitZone(const char *zone) {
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

    SplitZone(const SplitZone &) = delete;
    SplitZone &operator=(const SplitZone &) = delete;

    ~SplitZone() {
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

std::int64_t period(const char *text) {
    std::int64_t millis = -1;
    REQUIRE_MESSAGE(parseTimePeriod(text, std::strlen(text), millis), text);
    return millis;
}

bool badPeriod(const char *text) {
    std::int64_t millis = -1;
    return !parseTimePeriod(text, std::strlen(text), millis);
}

std::int64_t configLong(const char *text) {
    std::int64_t value = -1;
    REQUIRE_MESSAGE(parseConfigLong(text, std::strlen(text), value), text);
    return value;
}

bool badConfigLong(const char *text) {
    std::int64_t value = -1;
    return !parseConfigLong(text, std::strlen(text), value);
}

} // namespace

TEST_CASE("split: the values of split and storageTime are TimePeriods of QD") {
    CHECK(period("inf") == UNLIMITED);
    CHECK(period("INF") == UNLIMITED);
    CHECK(period("1h") == HOUR);
    CHECK(period("15m") == 15 * 60000);
    CHECK(period("30s") == 30000);
    CHECK(period("30") == 30000);
    CHECK(period("1.5s") == 1500);
    CHECK(period("0.5") == 500);
    CHECK(period("2.25S") == 2250);
    CHECK(period("1d") == 24 * HOUR);
    CHECK(period("P1DT12H") == 36 * HOUR);
    CHECK(period("p1dt12h") == 36 * HOUR);
    CHECK(period("1h30m") == 90 * 60000);
    CHECK(period("1d2h3m4.5s") == 24 * HOUR + 2 * HOUR + 3 * 60000 + 4500);

    CHECK(badPeriod(""));
    CHECK(badPeriod("h"));
    CHECK(badPeriod("P"));
    CHECK(badPeriod("1x"));
    CHECK(badPeriod("1h1h"));
    CHECK(badPeriod("1s1m"));
    CHECK(badPeriod("-1h"));
}

TEST_CASE("split: the value of storageSize is a long of ConfigUtil of QD") {
    CHECK(configLong("max") == INT64_MAX);
    CHECK(configLong("MAX") == INT64_MAX);
    CHECK(configLong("10") == 10);
    CHECK(configLong("10k") == 10000);
    CHECK(configLong("10K") == 10000);
    CHECK(configLong("1Ki") == 1024);
    CHECK(configLong("2Mi") == 2 * 1024 * 1024);
    CHECK(configLong("1G") == 1000000000);
    CHECK(configLong("1T") == 1000000000000);
    CHECK(configLong("1.5k") == 1500);
    CHECK(configLong("1e3") == 1000);
    CHECK(configLong("-5") == -5);

    CHECK(badConfigLong(""));
    CHECK(badConfigLong("abc"));
    CHECK(badConfigLong("1.5"));
    CHECK(badConfigLong("1.0001k"));
    CHECK(badConfigLong("9223372036854775808"));
    CHECK(badConfigLong("8Ei"));
}

TEST_CASE("split: the checks of the names and the options, in the order of FileWriterImpl, create no file") {
    SplitDirectory directory("checks");
    std::string message;

    message = splitOpenError(directory.file("x~.qds[storageSize=1]"));
    CHECK(has(message, "Storage time or size can be limited only in split mode"));
    message = splitOpenError(directory.file("x.qds[storageTime=1h]"));
    CHECK(has(message, "Storage time or size can be limited only in split mode"));
    message = splitOpenError(directory.file("x.qds[split=1h]"));
    CHECK(has(message, "There must be timestamp marker '~' in file name when using \"split\" option"));
    message = splitOpenError(directory.file("x~~.qds[split=1h]"));
    CHECK(has(message, "There can be only one timestamp label in file name"));
    message = splitOpenError(directory.file("x~.qds"));
    CHECK(has(message, "\"split\" option must be used when file named contains timestamp marker '~'"));
    // The time file comes before the marker.
    message = splitOpenError(directory.file("x.time[split=1h,time=long]"));
    CHECK(has(message, "File extension must differ from \".time\" when timestamps are written"));
    message = splitOpenError(directory.file("x~.qds[split=0]"));
    CHECK(has(message, "split=0"));
    CHECK(has(message, "not 0"));
    message = splitOpenError(directory.file("x~.qds[split=1x]"));
    CHECK(has(message, "Unsupported split=1x"));
    message = splitOpenError(directory.file("x~.qds[split=1h,storageTime=soon]"));
    CHECK(has(message, "storageTime=soon"));
    message = splitOpenError(directory.file("x~.qds[split=1h,storageSize=1.5]"));
    CHECK(has(message, "storageSize=1.5"));
    message = splitOpenError(directory.file("x~.qds[tempDir=x]"));
    CHECK(has(message, "split, tmpDir, storageTime or storageSize"));

    // Each option is given once.
    for (const std::string option : {"split=1h", "tmpDir=t", "storageTime=1h", "storageSize=1"}) {
        CAPTURE(option);
        message = splitOpenError(directory.file("x~.qds[split=1h,") + option + "," + option + "]");
        const std::string twice = "The option " + option.substr(0, option.find('=')) + " is given twice";
        CHECK(has(message, twice.c_str()));
    }

    CHECK(namesIn(directory.path).empty());
}

TEST_CASE("split: the first file opens at the first record, the next at the first record of the next period") {
    const SplitZone zone("XXX3:30");

    for (const std::string format : {"", "format=text,"}) {
        CAPTURE(format);
        SplitDirectory directory("periods");
        const std::string tape = directory.file("x-~.qds");
        WriterConfig config;
        config.clock = &splitNoonClock;

        {
            SplitWriter writer(tape + "[" + format + "split=1s]", &config);

            // No file before the first record (the name needs its time).
            CHECK(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(namesIn(directory.path).empty());

            REQUIRE(writeAt(writer.writer, NOON + 100) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writeAt(writer.writer, NOON + 999) == DXFG_EXECUTE_SUCCESSFULLY);
            // Exactly at the next multiple of the period: the next file.
            REQUIRE(writeAt(writer.writer, NOON + 1000) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            // Back in time: the current file.
            batchAt(writer.writer, NOON + 500);
            // A period skipped: the file is named by the boundary of the time.
            batchAt(writer.writer, NOON + 3700);
            closeSplit(writer);
        }

        const auto names = namesIn(directory.path);
        REQUIRE(names == std::vector<std::string>{"x-20261130-083000-0330.qds", "x-20261130-083001-0330.qds",
                                                  "x-20261130-083003-0330.qds"});

        for (const auto &name : names) {
            if (format.empty()) {
                checkBinaryFile(directory.file(name.c_str()));
            } else {
                checkTextFile(directory.file(name.c_str()));
            }
        }
    }
}

TEST_CASE("split: a period below a second names the files a second apart") {
    const SplitZone zone("XXX3:30");
    SplitDirectory directory("subsecond");
    const std::string tape = directory.file("x-~.qds");

    {
        SplitWriter writer(tape + "[split=0.25s]");
        batchAt(writer.writer, NOON);
        batchAt(writer.writer, NOON + 250);
        batchAt(writer.writer, NOON + 500);
        closeSplit(writer);
    }

    CHECK(namesIn(directory.path) == std::vector<std::string>{"x-20261130-083000-0330.qds", "x-20261130-083001-0330.qds",
                                                              "x-20261130-083002-0330.qds"});
}

TEST_CASE("split: a file open for twice the period closes between batches, and the next record opens a new one") {
    const SplitZone zone("XXX3:30");

    for (const std::string format : {"", "format=text,"}) {
        CAPTURE(format);
        SplitDirectory directory("idle");
        const std::string tape = directory.file("x-~.qds");
        const std::string tmp = directory.file("tmp");
        WriterConfig config;
        config.clock = &splitNoonClock;
        config.idleClock = &splitIdleClock;
        config.idleCheckMillis = 2;
        idleNow = 0;

        {
            SplitWriter writer(tape + "[" + format + "split=1h,tmpDir=" + tmp + "]", &config);

            // The end of a batch a while after the open hands the buffer to the file thread, which opens the file in
            // tmpDir; the idle checks start with it.
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            batchAt(writer.writer, NOON);

            for (int i = 0; i < 2000 && namesIn(tmp).empty(); i++) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }

            REQUIRE(namesIn(tmp).size() == 1);

            // Inside a batch the file stays open.
            REQUIRE(writeAt(writer.writer, NOON + 1) == DXFG_EXECUTE_SUCCESSFULLY);
            idleNow = 2 * HOUR;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            CHECK_FALSE(existsPath(directory.file("x-20261130-083000-0330.qds")));
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);

            // Between batches the file thread closes it and moves it from tmpDir.
            REQUIRE(waitFor(directory.file("x-20261130-083000-0330.qds")));
            CHECK(namesIn(tmp).empty());

            // The next record opens a file named by its time (a second after the last name), described again.
            batchAt(writer.writer, NOON + 2);
            closeSplit(writer);
        }

        const auto names = namesIn(directory.path);
        REQUIRE(names ==
                std::vector<std::string>{"tmp", "x-20261130-083000-0330.qds", "x-20261130-083001-0330.qds"});
        CHECK(namesIn(tmp).empty());

        for (const auto &name : {names[1], names[2]}) {
            if (format.empty()) {
                checkBinaryFile(directory.file(name.c_str()));
            } else {
                checkTextFile(directory.file(name.c_str()));
            }
        }
    }
}

TEST_CASE("split: storageSize keeps the newest files within the size, at least one, with their time files") {
    const SplitZone zone("XXX3:30");
    SplitDirectory directory("size");
    const std::string tape = directory.file("x-~.qds");

    {
        SplitWriter writer(tape + "[split=1s,time=long,storageSize=1]");

        for (int i = 0; i < 4; i++) {
            batchAt(writer.writer, NOON + 1000 * i);
        }

        closeSplit(writer);
    }

    CHECK(namesIn(directory.path) ==
          std::vector<std::string>{"x-20261130-083003-0330.qds", "x-20261130-083003-0330.time"});
}

TEST_CASE("split: storageTime keeps the files of the time before now, and a file of another tape stays") {
    const SplitZone zone("XXX3:30");
    SplitDirectory directory("time");
    const std::string tape = directory.file("x-~.qds");
    {
        // Not a file of the tape: another prefix, and a bad stamp.
        std::ofstream(directory.file("y-20261130-083000-0330.qds")) << "y";
        std::ofstream(directory.file("x-20261130-0830-0330.qds")) << "x";
    }
    WriterConfig config;
    config.clock = &splitLaterClock;

    {
        SplitWriter writer(tape + "[split=1s,storageTime=2s]", &config);

        for (int i = 0; i < 4; i++) {
            batchAt(writer.writer, NOON + 1000 * i);
        }

        closeSplit(writer);
    }

    // Now is 3.5 s after noon: the file of noon is older than 1.5 s after noon, the rest are kept.
    CHECK(namesIn(directory.path) ==
          std::vector<std::string>{"x-20261130-0830-0330.qds", "x-20261130-083001-0330.qds",
                                   "x-20261130-083002-0330.qds", "x-20261130-083003-0330.qds",
                                   "y-20261130-083000-0330.qds"});
}

TEST_CASE("split: tmpDir holds the open files, which move to their places when they close") {
    const SplitZone zone("XXX3:30");

    for (const bool byCopy : {false, true}) {
        CAPTURE(byCopy);
        WriterConfig config;
        config.moveByCopy = byCopy;

        {
            // A tape of one file, with its time file: both in tmpDir until the close.
            SplitDirectory directory("tmp-one");
            const std::string tmp = directory.file("work/tmp");

            {
                SplitWriter writer(directory.file("x.qds") + "[time=long,tmpDir=" + tmp + "]", &config);
                batchAt(writer.writer, NOON);
                CHECK_FALSE(existsPath(directory.file("x.qds")));
                const auto open = namesIn(tmp);
                REQUIRE(open.size() == 2);
                CHECK(open[0].rfind("x.qds", 0) == 0);
                CHECK(open[0].size() > std::strlen("x.qds.tmp"));
                CHECK(open[1].rfind("x.time", 0) == 0);
                closeSplit(writer);
            }

            CHECK(namesIn(directory.path) == std::vector<std::string>{"work", "x.qds", "x.time"});
            CHECK(namesIn(tmp).empty());
            checkBinaryFile(directory.file("x.qds"));
        }

        {
            // A split tape: each file moves at its rotation.
            SplitDirectory directory("tmp-split");
            const std::string tmp = directory.file("tmp");

            {
                SplitWriter writer(directory.file("x-~.qds.gz") + "[split=1s,tmpDir= " + tmp + " ]", &config);
                batchAt(writer.writer, NOON);
                batchAt(writer.writer, NOON + 1000);
                closeSplit(writer);
            }

            CHECK(namesIn(directory.path) ==
                  std::vector<std::string>{"tmp", "x-20261130-083000-0330.qds.gz", "x-20261130-083001-0330.qds.gz"});
            CHECK(namesIn(tmp).empty());
        }
    }
}

TEST_CASE("split: a file that cannot be created fails the writer, and the close ends the files it has") {
    const SplitZone zone("XXX3:30");
    SplitDirectory directory("fail");
    const std::string tape = directory.file("x-~.qds");
    // The place of the second file is a directory.
    std::filesystem::create_directories(directory.path / "x-20261130-083001-0330.qds");

    {
        SplitWriter writer(tape + "[split=1s]");
        batchAt(writer.writer, NOON);

        // The rotation fails on the file thread: a later call or the close reports it, and it stays.
        std::int32_t result = writeAt(writer.writer, NOON + 1000);

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endBatch();
        }

        const std::int32_t closed = writer->close();
        CHECK(closed == DXFG_EXECUTE_FAIL);
        CHECK(writer->error().code == DXFG_V4_QTP_ERROR_IO);
        CHECK(has(writer->error().message, "x-20261130-083001-0330.qds"));
        CHECK(writer->close() == DXFG_EXECUTE_FAIL);
        CHECK(writeAt(writer.writer, NOON + 2000) == DXFG_EXECUTE_FAIL);
    }

    checkBinaryFile(directory.file("x-20261130-083000-0330.qds"));
}

TEST_CASE("split: a file that cannot move from tmpDir fails the writer, and stays whole in tmpDir") {
    const SplitZone zone("XXX3:30");

    for (const bool byCopy : {false, true}) {
        CAPTURE(byCopy);
        WriterConfig config;
        config.moveByCopy = byCopy;
        SplitDirectory directory("move-fail");
        const std::string tmp = directory.file("tmp");
        // The place of the first file is a directory, which neither a move nor a copy replaces.
        const std::string first = "x-20261130-083000-0330.qds";
        std::filesystem::create_directories(directory.path / first / "keep");

        {
            SplitWriter writer(directory.file("x-~.qds") + "[split=1s,tmpDir=" + tmp + "]", &config);
            batchAt(writer.writer, NOON);

            // The move fails in the close handler of the rotation, on the file thread: a later call or the close
            // reports it, and it stays.
            std::int32_t result = writeAt(writer.writer, NOON + 1000);

            if (result == DXFG_EXECUTE_SUCCESSFULLY) {
                result = writer->endBatch();
            }

            CHECK(writer->close() == DXFG_EXECUTE_FAIL);
            CHECK(writer->error().code == DXFG_V4_QTP_ERROR_IO);
            CHECK(has(writer->error().message, first.c_str()));
            CHECK(writer->close() == DXFG_EXECUTE_FAIL);
            CHECK(writeAt(writer.writer, NOON + 2000) == DXFG_EXECUTE_FAIL);
        }

        // The directory in the way is untouched, and the data of the first file is whole in tmpDir.
        CHECK(namesIn(directory.path / first) == std::vector<std::string>{"keep"});
        const auto left = namesIn(tmp);
        const auto kept = std::find_if(left.begin(), left.end(),
                                       [&first](const std::string &name) { return name.rfind(first, 0) == 0; });
        REQUIRE(kept != left.end());
        checkBinaryFile((std::filesystem::path(tmp) / *kept).string());
    }
}

TEST_CASE("split: the marker counts in the file name only, and split=inf writes one file named by its first time") {
    const SplitZone zone("XXX3:30");
    SplitDirectory directory("marker");
    std::filesystem::create_directories(directory.path / "d~");

    CHECK(has(splitOpenError(directory.file("d~/x.qds[split=1h]")), "There must be timestamp marker '~'"));

    {
        // Without split a '~' of the directory is a part of the path, as File.getName() of QD leaves it out.
        SplitWriter writer(directory.file("d~/x.qds"));
        batchAt(writer.writer, NOON);
        closeSplit(writer);
    }

    checkBinaryFile(directory.file("d~/x.qds"));

    {
        SplitWriter writer(directory.file("d~/y-~.qds") + "[split=inf]");
        batchAt(writer.writer, NOON);
        batchAt(writer.writer, NOON + 400 * 24 * HOUR);
        closeSplit(writer);
    }

    CHECK(namesIn(directory.path / "d~") == std::vector<std::string>{"x.qds", "y-20261130-083000-0330.qds"});
}

TEST_CASE("split: a file that the idle check opens with the buffer of the caller stays open (the re-check)") {
    const SplitZone zone("XXX3:30");

    // Text reaches the re-check: the idle check formats the frames of the caller's buffer, and a frame of the next
    // period closes the first file and opens the second one. Binary closes the first file when the caller crosses the
    // boundary, so no idle check runs until the next file is open; it is checked for the same outcome.
    for (const std::string format : {"format=text,", ""}) {
        CAPTURE(format);
        SplitDirectory directory("recheck");
        const std::string tape = directory.file("x-~.qds");
        const std::string tmp = directory.file("tmp");
        WriterConfig config;
        config.idleClock = &splitIdleClock;
        config.idleCheckMillis = 2;
        idleNow = 0;

        {
            SplitWriter writer(tape + "[" + format + "split=1h,tmpDir=" + tmp + "]", &config);
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            batchAt(writer.writer, NOON);

            for (int i = 0; i < 2000 && namesIn(tmp).empty(); i++) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }

            REQUIRE(namesIn(tmp).size() == 1);

            // The next period starts in a batch whose buffer the idle check takes: the first file closes with it, and
            // the second one, open from now, is not idle.
            REQUIRE(writeAt(writer.writer, NOON + HOUR) == DXFG_EXECUTE_SUCCESSFULLY);
            idleNow = 2 * HOUR;
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(waitFor(directory.file("x-20261130-083000-0330.qds")));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            CHECK_FALSE(existsPath(directory.file("x-20261130-093000-0330.qds")));

            // The next record goes to the open file.
            batchAt(writer.writer, NOON + HOUR + 1);
            closeSplit(writer);
        }

        CHECK(namesIn(directory.path) ==
              std::vector<std::string>{"tmp", "x-20261130-083000-0330.qds", "x-20261130-093000-0330.qds"});
    }
}

} // namespace dxfg::tape::test
