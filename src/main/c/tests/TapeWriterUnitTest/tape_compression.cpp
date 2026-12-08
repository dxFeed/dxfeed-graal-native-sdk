// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The compressed tapes: the option compression of the address, the containers that the writer writes, the sync flush
// of its file thread, the errors of the compression and the zip64 fields. The file sorts after main.cpp, and doctest
// runs the files in the order of their names: a zip tape loads the local time zone, and on Windows a load without TZ
// before the case of EST5EDT in main.cpp changes how the C runtime converts its times.

#include <doctest.h>

#include "compressor.hpp"
#include "dxfg_v4_tape.h"
#include "platform.hpp"
#include "scheme.hpp"
#include "writer.hpp"

// After the headers of the writer: zlib.h makes its names macros (Z_PREFIX).
#include "TapeContainers.hpp"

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

using dxfg::test::TapeContainer;

constexpr std::uint64_t MAGIC32 = 0xFFFFFFFFu;

// 2026-11-30 12:00:00 UTC.
constexpr std::int64_t NOON_MILLIS = 1796040000000;

std::int64_t noonClock() {
    return NOON_MILLIS;
}

// The DOS date and time of a local time, as the JDK packs it.
std::uint32_t dos(int year, int month, int day, int hour, int minute, int second) {
    return static_cast<std::uint32_t>(year - 1980) << 25 | static_cast<std::uint32_t>(month) << 21 |
           static_cast<std::uint32_t>(day) << 16 | static_cast<std::uint32_t>(hour) << 11 |
           static_cast<std::uint32_t>(minute) << 5 | static_cast<std::uint32_t>(second >> 1);
}

constexpr std::uint32_t DOS_BEFORE_1980 = 1u << 21 | 1u << 16;

// Sets the variable TZ of the C runtime for a scope and loads it.
struct TimeZone {
    std::string previous;
    bool hadPrevious = false;

    explicit TimeZone(const char *zone) {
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

    TimeZone(const TimeZone &) = delete;
    TimeZone &operator=(const TimeZone &) = delete;

    ~TimeZone() {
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

struct Directory {
    std::filesystem::path path;

    explicit Directory(const char *name) {
        path = std::filesystem::temp_directory_path() /
               (std::string("dxfg-tape-compression-") + name + "-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    ~Directory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        return (path / name).string();
    }
};

std::string readAll(const std::string &path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "Cannot read ", path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::uintmax_t sizeOf(const std::string &path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    return error ? 0 : size;
}

int32_t quoteRecord() {
    for (int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, "Quote") == 0) {
            return i;
        }
    }

    FAIL("no record Quote");
    return -1;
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
};

// Writes Quote records with symbols and BidTime values of a fixed pseudo-random sequence, a batch after each 100.
// Returns the result of the first call that fails, else of the last one.
int32_t writeQuotes(Writer *writer, int count, std::uint32_t seed = 1) {
    const int32_t quote = quoteRecord();
    int32_t bidTime = -1;
    REQUIRE(writer->findField(quote, "BidTime", &bidTime) == DXFG_EXECUTE_SUCCESSFULLY);
    std::uint32_t state = seed;

    for (int i = 0; i < count; i++) {
        state = state * 1664525u + 1013904223u;
        const std::string symbol = "S" + std::to_string(state % 100000);
        int32_t result = writer->beginRecord(quote, symbol.data(), static_cast<int32_t>(symbol.size()), 0, 0);

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->setInt(bidTime, static_cast<int32_t>(state >> 1));
        }

        if (result == DXFG_EXECUTE_SUCCESSFULLY) {
            result = writer->endRecord();
        }

        if (result == DXFG_EXECUTE_SUCCESSFULLY && (i % 100 == 99 || i + 1 == count)) {
            result = writer->endBatch();
        }

        if (result != DXFG_EXECUTE_SUCCESSFULLY) {
            return result;
        }
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

// The tape of the quotes, written into a file and read back.
std::string writeTape(const std::string &address, const std::string &file, int count, const WriterConfig &config) {
    {
        OpenWriter writer(address, &config);
        REQUIRE(writeQuotes(writer.writer, count) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE_MESSAGE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY, writer->error().message);
    }

    return readAll(file);
}

bool isGzip(const std::string &bytes) {
    return bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0x1f &&
           static_cast<unsigned char>(bytes[1]) == 0x8b;
}

bool isZip(const std::string &bytes) {
    return bytes.size() >= 4 && dxfg::test::containers::le(bytes, 0, 4) == 0x04034b50;
}

// The data of a gzip or zip file, checked whole and consistent.
std::string unpack(const std::string &bytes, bool zip, TapeContainer &container) {
    std::string data;
    std::string error;
    REQUIRE_MESSAGE(dxfg::test::readContainer(bytes, zip, data, container, error), error);
    return data;
}

std::uint64_t le(const std::string &bytes, std::uint64_t at, int width) {
    return dxfg::test::containers::le(bytes, at, width);
}

// An allocation function that fails once allocationsLeft reaches 0 (-1: no limit).
std::atomic<int> allocationsLeft{-1};

void *limitedReallocate(void *memory, std::size_t size) {
    int left = allocationsLeft.load();

    while (left > 0 && !allocationsLeft.compare_exchange_weak(left, left - 1)) {
    }

    return left == 0 ? nullptr : std::realloc(memory, size);
}

// A disk that fills up: the writes to the file from the given one fail; counts them.
struct FullDisk {
    std::atomic<int> writes{0};
    int failFrom = 1 << 30;

    static bool beforeWrite(void *context, const void *, std::size_t, Error &error) {
        auto *self = static_cast<FullDisk *>(context);

        if (++self->writes >= self->failFrom) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "No space left on the device (compression test)");
            return false;
        }

        return true;
    }
};

// The output of a Compressor in memory.
struct Memory {
    std::string bytes;

    static bool write(void *context, const unsigned char *data, std::size_t size, Error &) {
        static_cast<Memory *>(context)->bytes.append(reinterpret_cast<const char *>(data), size);
        return true;
    }
};

// The output of a Compressor counted, and kept only for its last bytes and when it is small.
struct CountingMemory {
    std::string bytes;
    std::uint64_t size = 0;

    static bool write(void *context, const unsigned char *data, std::size_t size, Error &) {
        auto *self = static_cast<CountingMemory *>(context);
        self->bytes.append(reinterpret_cast<const char *>(data), size);
        self->size += size;
        return true;
    }
};

} // namespace

TEST_CASE("compression: the option of the address, as StreamCompression.valueOf of QD") {
    struct Valid {
        const char *address;
        Compression kind;
        int level;
        Format format;
    };

    const Valid valid[] = {
        {"t.qds[compression=gzip]", Compression::GZIP, -1, Format::BINARY},
        {"t.qds[compression=GZip]", Compression::GZIP, -1, Format::BINARY},
        {"t.qds[compression=zip[level=1]]", Compression::ZIP, 1, Format::BINARY},
        {"t.qds[compression=ZIP[LEVEL=+5]]", Compression::ZIP, 5, Format::BINARY},
        {"t.qds[compression=gzip[level=-0]]", Compression::GZIP, 0, Format::BINARY},
        {"t.qds[compression=gzip[level=09]]", Compression::GZIP, 9, Format::BINARY},
        {"t.qds[compression=gzip[Level=0]]", Compression::GZIP, 0, Format::BINARY},
        {"t.qds[compression=none]", Compression::NONE, -1, Format::BINARY},
        {"t.gz[compression=None]", Compression::NONE, -1, Format::BINARY},
        {"tape:t.qds[compression=zip[level=1],format=text]", Compression::ZIP, 1, Format::TEXT},
        {"t.qds[format=text][compression=gzip[level=9]]", Compression::GZIP, 9, Format::TEXT},
        {"t.qds[compression=zip[level=2]][format=text]", Compression::ZIP, 2, Format::TEXT},
        {"t.qds[time=none,compression=zip,format=text]", Compression::ZIP, -1, Format::TEXT},
    };

    for (const Valid &item : valid) {
        const std::string shown = item.address;
        CAPTURE(shown);
        Options options;
        char *path = nullptr;
        Error error;

        REQUIRE_MESSAGE(parseAddress(item.address, path, options, error), error.message);
        CHECK(std::string(path).find('[') == std::string::npos);
        CHECK(options.compressionGiven);
        CHECK(options.compression == item.kind);
        CHECK(options.compressionLevel == item.level);
        CHECK(options.format == item.format);
        std::free(path);
    }

    {
        Options options;
        char *path = nullptr;
        Error error;

        REQUIRE(parseAddress("t.qds.gz", path, options, error));
        CHECK_FALSE(options.compressionGiven);
        std::free(path);
    }

    const char *invalidValues[] = {
        "t.qds[compression=]",
        "t.qds[compression=lzma]",
        "t.qds[compression=none[level=1]]",
        "t.qds[compression=gzip[level=]]",
        "t.qds[compression=gzip[level=+]]",
        "t.qds[compression=gzip[level=10]]",
        "t.qds[compression=gzip[level=99999999999]]",
        "t.qds[compression=gzip[level=-1]]",
        "t.qds[compression=gzip[level=1 ]]",
        "t.qds[compression=gzip[lvl=1]]",
        "t.qds[compression=zip[level=1]x]",
        "t.qds[compression=gzip ]",
        "t.qds[compression=gz]",
    };

    for (const char *address : invalidValues) {
        const std::string shown = address;
        CAPTURE(shown);
        Options options;
        char *path = nullptr;
        Error error;

        CHECK_FALSE(parseAddress(address, path, options, error));
        CHECK(path == nullptr);
        CHECK(error.code == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(std::string(error.message).find("Unsupported compression=") != std::string::npos);
    }

    const char *invalidAddresses[] = {
        "t.qds[compression=gzip,compression=zip]",
        "t.qds[compression=gzip][compression=gzip]",
        "t.qds[compression=zip[level=1]",
        "t.qds[compression=zip[level=1]]]",
        "t.qds[compression=zip]level=1]",
    };

    for (const char *address : invalidAddresses) {
        const std::string shown = address;
        CAPTURE(shown);
        Options options;
        char *path = nullptr;
        Error error;

        CHECK_FALSE(parseAddress(address, path, options, error));
        CHECK(path == nullptr);
        CHECK(error.code == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    }
}

TEST_CASE("compression: the DOS date and time of a zip entry, as ZipEntry.setTime of the JDK") {
    {
        TimeZone zone("UTC0");

        CHECK(dosDateTime(NOON_MILLIS) == dos(2026, 11, 30, 12, 0, 0));
        CHECK(dosDateTime(NOON_MILLIS + 59999) == dos(2026, 11, 30, 12, 0, 59));
        CHECK(dosDateTime(NOON_MILLIS + 61000) == dos(2026, 11, 30, 12, 1, 0));
        CHECK(dosDateTime(315532800000) == dos(1980, 1, 1, 0, 0, 0));
        CHECK(dosDateTime(315532799999) == DOS_BEFORE_1980);
        CHECK(dosDateTime(0) == DOS_BEFORE_1980);
        CHECK(dosDateTime(-1) == DOS_BEFORE_1980);
        CHECK(dosDateTime(4102444798000) == dos(2099, 12, 31, 23, 59, 58));
        // 2024-02-29, a leap day.
        CHECK(dosDateTime(1709208000000) == dos(2024, 2, 29, 12, 0, 0));
    }

    {
        // The local time: 3:30 behind UTC; 1980 starts later there.
        TimeZone zone("XXX3:30");

        CHECK(dosDateTime(NOON_MILLIS) == dos(2026, 11, 30, 8, 30, 0));
        CHECK(dosDateTime(315532800000 + 1800000) == DOS_BEFORE_1980);
        CHECK(dosDateTime(315532800000 + 12600000) == dos(1980, 1, 1, 0, 0, 0));
    }
}

TEST_CASE("compression: by the extension of the file in any case, or by the option, which wins") {
    TimeZone zone("XXX3:30");
    Directory directory("kinds");
    std::filesystem::create_directories(directory.path / "sub");
    WriterConfig config;
    config.clock = &noonClock;
    const std::string plain = writeTape(directory.file("plain.qds"), directory.file("plain.qds"), 300, config);

    REQUIRE(plain.size() > 1000);

    struct Case {
        std::string address;
        std::string file;
        Compression kind;
        std::string entry;
    };

    const std::string base = directory.path.string();
    const Case cases[] = {
        {directory.file("a.qds.gz"), directory.file("a.qds.gz"), Compression::GZIP, ""},
        {directory.file("b.QDS.GZ"), directory.file("b.QDS.GZ"), Compression::GZIP, ""},
        {directory.file("c.qds.Gz"), directory.file("c.qds.Gz"), Compression::GZIP, ""},
        {directory.file("d.qds.zip"), directory.file("d.qds.zip"), Compression::ZIP, "d.qds"},
        {directory.file("e.QDS.ZIP"), directory.file("e.QDS.ZIP"), Compression::ZIP, "e.QDS.ZIP"},
        {directory.file("f.qds.Zip"), directory.file("f.qds.Zip"), Compression::ZIP, "f.qds.Zip"},
        {directory.file("g.qds") + "[compression=gzip]", directory.file("g.qds"), Compression::GZIP, ""},
        {directory.file("h.qds") + "[compression=zip[level=9]]", directory.file("h.qds"), Compression::ZIP, "h.qds"},
        {directory.file("i.qds.gz") + "[compression=none]", directory.file("i.qds.gz"), Compression::NONE, ""},
        {directory.file("j.qds.zip") + "[compression=gzip]", directory.file("j.qds.zip"), Compression::GZIP, ""},
        {directory.file("k.qds.gz") + "[compression=zip]", directory.file("k.qds.gz"), Compression::ZIP, "k.qds.gz"},
        {base + "/sub/l.qds.zip", base + "/sub/l.qds.zip", Compression::ZIP, "l.qds"},
        {directory.file("m.zip"), directory.file("m.zip"), Compression::ZIP, "m"},
        {directory.file(".zip"), directory.file(".zip"), Compression::ZIP, ""},
    };

    for (const Case &item : cases) {
        CAPTURE(item.address);
        const std::string bytes = writeTape(item.address, item.file, 300, config);

        if (item.kind == Compression::NONE) {
            CHECK(bytes == plain);
            continue;
        }

        const bool zip = item.kind == Compression::ZIP;
        REQUIRE((zip ? isZip(bytes) : isGzip(bytes)));
        TapeContainer container;
        CHECK(unpack(bytes, zip, container) == plain);
        CHECK(container.size == plain.size());

        if (zip) {
            CHECK_MESSAGE(container.fields.find(" name=" + item.entry + " ") != std::string::npos, container.fields);
            CHECK(container.dosDateTime == dos(2026, 11, 30, 8, 30, 0));
            CHECK_FALSE(container.zip64);
            CHECK(container.fields.find("flag=0x808 method=8") != std::string::npos);
        } else {
            CHECK(container.fields == "gzip header 1f8b08000000000000ff");
        }
    }

    // A text tape too.
    const std::string text = writeTape(directory.file("text.txt") + "[format=text]", directory.file("text.txt"), 300,
                                       config);
    const std::string textZip = writeTape(directory.file("text.txt.zip") + "[format=text]",
                                          directory.file("text.txt.zip"), 300, config);
    TapeContainer container;
    CHECK(unpack(textZip, true, container) == text);
    CHECK(container.fields.find(" name=text.txt ") != std::string::npos);
}

TEST_CASE("compression: data across the output buffer of 64 KiB, at each level") {
    Directory directory("large");
    WriterConfig config;
    config.clock = &noonClock;
    config.bufferSize = 4096;
    constexpr int COUNT = 30000;
    const std::string plain = writeTape(directory.file("plain.qds"), directory.file("plain.qds"), COUNT, config);

    REQUIRE(plain.size() > 4 * Compressor::OUTPUT_SIZE);

    const char *addresses[] = {"t.qds.gz", "t.qds.zip", "t.qds[compression=gzip[level=0]]",
                               "t.qds[compression=zip[level=0]]", "t.qds[compression=zip[level=1]]",
                               "t.qds[compression=gzip[level=9]]"};

    for (const char *address : addresses) {
        const std::string shown = address;
        CAPTURE(shown);
        std::string file = directory.file(address);
        file = file.substr(0, file.find('['));
        const std::string bytes = writeTape(directory.file(address), file, COUNT, config);
        const bool zip = shown.find("zip") != std::string::npos && shown.find("gzip") == std::string::npos;
        TapeContainer container;

        CHECK(unpack(bytes, zip, container) == plain);

        if (std::string(address).find("level=0") != std::string::npos) {
            CHECK(bytes.size() > plain.size()); // stored blocks: more than one output buffer of deflate
        }
    }
}

TEST_CASE("compression: a small write reaches the file at the sync flush, without more writes") {
    Directory directory("sync");
    const std::string file = directory.file("t.qds.gz");
    WriterConfig config;
    config.clock = &noonClock;
    config.syncFlushMillis = 300;
    const std::string plain = writeTape(directory.file("plain.qds"), directory.file("plain.qds"), 1, config);
    OpenWriter writer(file, &config);

    // The end of a batch hands its bytes over to the file thread once some time has passed since the open.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    REQUIRE(writeQuotes(writer.writer, 1) == DXFG_EXECUTE_SUCCESSFULLY);
    const auto start = std::chrono::steady_clock::now();
    const auto early = sizeOf(file);
    const auto earlyAt = std::chrono::steady_clock::now() - start;
    std::string bytes;

    while (std::chrono::steady_clock::now() - start < std::chrono::seconds(10)) {
        bytes = readAll(file);

        // A sync flush ends with an empty stored block: 00 00 ff ff.
        if (bytes.size() > 14 && bytes.compare(bytes.size() - 4, 4, std::string("\x00\x00\xff\xff", 4)) == 0) {
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    const auto elapsed = std::chrono::steady_clock::now() - start;

    REQUIRE(isGzip(bytes));
    REQUIRE(bytes.compare(bytes.size() - 4, 4, std::string("\x00\x00\xff\xff", 4)) == 0);
    CHECK(elapsed >= std::chrono::milliseconds(200));
    CHECK(elapsed < std::chrono::seconds(5));

    // Nothing before the flush: deflate keeps a small input until it is flushed (the header comes with its output).
    if (earlyAt < std::chrono::milliseconds(200)) {
        CHECK(early == 0);
    }

    // The flushed deflate stream gives all the data written so far.
    z_stream stream{};
    REQUIRE(inflateInit2(&stream, -15) == Z_OK);
    std::string data(plain.size() + 1024, '\0');
    stream.next_in = reinterpret_cast<Bytef *>(&bytes[10]);
    stream.avail_in = static_cast<uInt>(bytes.size() - 10);
    stream.next_out = reinterpret_cast<Bytef *>(&data[0]);
    stream.avail_out = static_cast<uInt>(data.size());
    const int status = inflate(&stream, Z_SYNC_FLUSH);
    data.resize(data.size() - stream.avail_out);
    inflateEnd(&stream);

    CHECK((status == Z_OK || status == Z_BUF_ERROR));
    CHECK(data.size() >= plain.size() - 1);
    CHECK(plain.compare(0, data.size(), data) == 0);

    REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    TapeContainer container;
    CHECK(unpack(readAll(file), false, container) == plain);
}

TEST_CASE("compression: no memory for the compressor at the open: the writer fails and its file stays empty") {
    Directory directory("memory");
    const char *addresses[] = {"t.qds.zip", "t.qds.gz", "t.txt.zip[format=text]"};

    for (const char *address : addresses) {
        const std::string shown = address;
        CAPTURE(shown);
        std::string file = directory.file(address);
        file = file.substr(0, file.find('['));
        WriterConfig config;
        config.clock = &noonClock;
        config.reallocate = &limitedReallocate;
        int failures = 0;
        Writer *writer = nullptr;

        for (int allocations = 0; allocations < 100 && writer == nullptr; allocations++) {
            CAPTURE(allocations);
            std::error_code ignored;
            std::filesystem::remove(file, ignored);
            allocationsLeft = allocations;
            Error error;
            writer = Writer::open(directory.file(address).c_str(), error, &config);
            allocationsLeft = -1;

            if (writer == nullptr) {
                failures++;
                CHECK(error.code == DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY);
                CHECK(sizeOf(file) == 0);
            }
        }

        REQUIRE(writer != nullptr);
        // The z_stream, the output buffer and the state of deflate (and the entry name of a zip) at least.
        CHECK(failures >= 4);
        CHECK(writeQuotes(writer, 10) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        Writer::release(writer);

        const std::string bytes = readAll(file);
        TapeContainer container;
        CHECK_FALSE(unpack(bytes, std::string(address).find("zip") != std::string::npos, container).empty());
    }
}

TEST_CASE("compression: a full disk at the end of a compressed file fails the close") {
    Directory directory("full-end");

    for (const char *name : {"t.qds.gz", "t.qds.zip", "t.txt.zip[format=text]"}) {
        const std::string shown = name;
        CAPTURE(shown);
        std::string file = directory.file(name);
        file = file.substr(0, file.find('['));
        int writes = 0;

        // The writes of the whole file, all at the close for a small tape: the gzip header, the deflate stream and
        // the trailer, or the local header, the stream, the data descriptor, the central directory and its end.
        {
            FullDisk disk;
            WriterConfig config;
            config.clock = &noonClock;
            config.fileHook.context = &disk;
            config.fileHook.beforeWrite = &FullDisk::beforeWrite;
            OpenWriter writer(directory.file(name), &config);
            REQUIRE(writeQuotes(writer.writer, 5) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
            writes = disk.writes.load();
        }

        CHECK(writes >= 3);

        for (int failFrom = 1; failFrom <= writes; failFrom++) {
            CAPTURE(failFrom);
            FullDisk disk;
            disk.failFrom = failFrom;
            WriterConfig config;
            config.clock = &noonClock;
            config.fileHook.context = &disk;
            config.fileHook.beforeWrite = &FullDisk::beforeWrite;
            OpenWriter writer(directory.file(name), &config);
            REQUIRE(writeQuotes(writer.writer, 5) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(writer->close() == DXFG_EXECUTE_FAIL);
            CHECK(writer->error().code == DXFG_V4_TAPE_ERROR_IO);
            CHECK(std::string(writer->error().message).find("compression test") != std::string::npos);
            CHECK(writer->close() == DXFG_EXECUTE_FAIL);
            CHECK(disk.writes.load() == failFrom);
        }
    }
}

TEST_CASE("compression: a full disk while the file thread compresses: every later call fails") {
    Directory directory("full-thread");
    FullDisk disk;
    disk.failFrom = 1;
    WriterConfig config;
    config.clock = &noonClock;
    config.bufferSize = 4096;
    config.fileHook.context = &disk;
    config.fileHook.beforeWrite = &FullDisk::beforeWrite;
    OpenWriter writer(directory.file("t.qds[compression=zip[level=0]]"), &config);
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

    while (result == DXFG_EXECUTE_SUCCESSFULLY && std::chrono::steady_clock::now() < deadline) {
        result = writeQuotes(writer.writer, 1000);
    }

    REQUIRE(result == DXFG_EXECUTE_FAIL);
    CHECK(writer->error().code == DXFG_V4_TAPE_ERROR_IO);
    CHECK(std::string(writer->error().message).find("compression test") != std::string::npos);
    CHECK(writer->endBatch() == DXFG_EXECUTE_FAIL);
    CHECK(writer->close() == DXFG_EXECUTE_FAIL);
    CHECK(writer->error().code == DXFG_V4_TAPE_ERROR_IO);
    // The close writes no end of the file after the error.
    CHECK(disk.writes.load() == 1);
}

TEST_CASE("compression: the zip64 fields from 4 GiB, through the accounted sizes") {
    const std::string abc = "abc";
    const std::uint32_t abcCrc = 0x352441C2;
    const std::uint32_t time = dos(2026, 11, 30, 12, 0, 0);

    // Compresses "abc" counted as `uncompressed` and `compressed` more bytes into a zip entry "e".
    const auto zip = [&](std::uint64_t uncompressed, std::uint64_t compressed) {
        CompressionSettings settings;
        settings.kind = Compression::ZIP;
        settings.entryName = "e";
        settings.entryNameSize = 1;
        settings.dosDateTime = time;
        Memory memory;
        Compressor compressor;
        Error error;
        REQUIRE(compressor.open(settings, nullptr, &Memory::write, &memory, error));
        REQUIRE(compressor.write(reinterpret_cast<const unsigned char *>(abc.data()), abc.size(), error));
        compressor.addAccountedForTests(uncompressed, compressed);
        REQUIRE(compressor.finish(error));
        return memory.bytes;
    };

    SUBCASE("below 4 GiB: no zip64 fields") {
        const std::string bytes = zip(MAGIC32 - 1 - abc.size(), 0);
        const std::uint64_t end = bytes.size() - 22;
        const std::uint64_t cen = le(bytes, end + 16, 4);

        CHECK(le(bytes, end, 4) == 0x06054b50);
        CHECK(le(bytes, cen, 4) == 0x02014b50);
        CHECK(le(bytes, cen + 4, 2) == 20);
        CHECK(le(bytes, cen + 6, 2) == 20);
        CHECK(le(bytes, cen + 12, 4) == time);
        CHECK(le(bytes, cen + 16, 4) == abcCrc);
        CHECK(le(bytes, cen + 24, 4) == MAGIC32 - 1);
        CHECK(le(bytes, cen + 30, 2) == 0); // no extra field
        // The data descriptor of 4-byte sizes before the central directory.
        CHECK(le(bytes, cen - 16, 4) == 0x08074b50);
        CHECK(le(bytes, cen - 4, 4) == MAGIC32 - 1);
    }

    SUBCASE("a size of 4 GiB: the size in the zip64 extra field and the descriptor of 8-byte sizes") {
        const std::string bytes = zip(MAGIC32 - abc.size(), 0);
        const std::uint64_t end = bytes.size() - 22;
        const std::uint64_t cen = le(bytes, end + 16, 4);

        CHECK(le(bytes, end - 20, 4) != 0x07064b50); // no zip64 END: the offsets are small
        CHECK(le(bytes, cen, 4) == 0x02014b50);
        CHECK(le(bytes, cen + 4, 2) == 45);
        CHECK(le(bytes, cen + 6, 2) == 45);
        CHECK(le(bytes, cen + 20, 4) < MAGIC32);
        CHECK(le(bytes, cen + 24, 4) == MAGIC32);
        CHECK(le(bytes, cen + 30, 2) == 12);
        CHECK(le(bytes, cen + 42, 4) == 0);
        CHECK(le(bytes, cen + 46, 1) == 'e');
        CHECK(le(bytes, cen + 47, 2) == 1);
        CHECK(le(bytes, cen + 49, 2) == 8);
        CHECK(le(bytes, cen + 51, 8) == MAGIC32);
        CHECK(le(bytes, end + 12, 4) == 46 + 1 + 12);
        CHECK(le(bytes, cen - 24, 4) == 0x08074b50);
        CHECK(le(bytes, cen - 20, 4) == abcCrc);
        CHECK(le(bytes, cen - 16, 8) == le(bytes, cen + 20, 4));
        CHECK(le(bytes, cen - 8, 8) == MAGIC32);
    }

    SUBCASE("sizes and the central directory past 4 GiB: the zip64 END record and its locator") {
        const std::uint64_t more = std::uint64_t{5} << 30;
        const std::string bytes = zip(more, more);
        const std::uint64_t end = bytes.size() - 22;
        const std::uint64_t locator = end - 20;
        const std::uint64_t zip64End = locator - 56;

        CHECK(le(bytes, end, 4) == 0x06054b50);
        CHECK(le(bytes, end + 8, 2) == 1);
        CHECK(le(bytes, end + 10, 2) == 1);
        CHECK(le(bytes, end + 16, 4) == MAGIC32);
        CHECK(le(bytes, locator, 4) == 0x07064b50);
        CHECK(le(bytes, locator + 4, 4) == 0);
        CHECK(le(bytes, locator + 16, 4) == 1);
        CHECK(le(bytes, zip64End, 4) == 0x06064b50);
        CHECK(le(bytes, zip64End + 4, 8) == 44);
        CHECK(le(bytes, zip64End + 12, 2) == 45);
        CHECK(le(bytes, zip64End + 14, 2) == 45);
        CHECK(le(bytes, zip64End + 24, 8) == 1);
        CHECK(le(bytes, zip64End + 32, 8) == 1);

        const std::uint64_t cenSize = le(bytes, zip64End + 40, 8);
        const std::uint64_t cenOffset = le(bytes, zip64End + 48, 8);
        const std::uint64_t cen = zip64End - cenSize;

        // The offsets count the accounted bytes: the locator points at the zip64 END as written.
        CHECK(le(bytes, locator + 8, 8) == zip64End + more);
        CHECK(cenOffset == cen + more);
        CHECK(le(bytes, end + 12, 4) == cenSize);
        CHECK(cenSize == 46 + 1 + 20);
        CHECK(le(bytes, cen, 4) == 0x02014b50);
        CHECK(le(bytes, cen + 20, 4) == MAGIC32);
        CHECK(le(bytes, cen + 24, 4) == MAGIC32);
        CHECK(le(bytes, cen + 42, 4) == 0); // the local header stays at 0
        CHECK(le(bytes, cen + 47, 2) == 1);
        CHECK(le(bytes, cen + 49, 2) == 16);
        CHECK(le(bytes, cen + 51, 8) == more + abc.size());
        CHECK(le(bytes, cen + 59, 8) == le(bytes, cen - 16, 8));
        CHECK(le(bytes, cen - 24, 4) == 0x08074b50);
        CHECK(le(bytes, cen - 8, 8) == more + abc.size());
    }
}

TEST_CASE("compression: the gzip trailer keeps the size modulo 4 GiB") {
    CompressionSettings settings;
    settings.kind = Compression::GZIP;
    Memory memory;
    Compressor compressor;
    Error error;
    REQUIRE(compressor.open(settings, nullptr, &Memory::write, &memory, error));
    REQUIRE(compressor.write(reinterpret_cast<const unsigned char *>("abc"), 3, error));
    compressor.addAccountedForTests(std::uint64_t{1} << 32, 0);
    REQUIRE(compressor.finish(error));

    CHECK(le(memory.bytes, memory.bytes.size() - 8, 4) == 0x352441C2);
    CHECK(le(memory.bytes, memory.bytes.size() - 4, 4) == 3);
}

TEST_CASE("compression: a zip entry of more than 4 GiB, read back whole (and by the JDK, as QD reads it)") {
    // 4 GiB and 1 MiB of zeros at level 1: a few megabytes of output.
    constexpr std::uint64_t SIZE = (std::uint64_t{1} << 32) + (std::uint64_t{1} << 20);
    const std::string zeros(std::size_t{4} << 20, '\0');
    CompressionSettings settings;
    settings.kind = Compression::ZIP;
    settings.level = 1;
    settings.entryName = "big.qds";
    settings.entryNameSize = 7;
    settings.dosDateTime = dos(2026, 11, 30, 12, 0, 0);
    CountingMemory memory;
    Compressor compressor;
    Error error;
    REQUIRE(compressor.open(settings, nullptr, &CountingMemory::write, &memory, error));

    for (std::uint64_t written = 0; written < SIZE;) {
        const std::size_t size = static_cast<std::size_t>(std::min<std::uint64_t>(zeros.size(), SIZE - written));
        REQUIRE(compressor.write(reinterpret_cast<const unsigned char *>(zeros.data()), size, error));
        written += size;
    }

    REQUIRE(compressor.finish(error));
    compressor.release();

    TapeContainer container;
    std::string readError;
    bool allZeros = true;
    REQUIRE_MESSAGE(dxfg::test::readContainer(
                        memory.bytes, true,
                        [&allZeros](const char *data, std::size_t size) {
                            allZeros = allZeros && std::all_of(data, data + size, [](char c) { return c == 0; });
                        },
                        container, readError),
                    readError);
    CHECK(allZeros);
    CHECK(container.size == SIZE);
    CHECK(container.zip64);
    CHECK(container.fields.find("size=zip64 name=big.qds extra=12 ") != std::string::npos);
    CHECK(container.fields.find("ext width=8") != std::string::npos);

    // The JDK reads the entry as QD does (ZipInputStream after StreamCompression.detectCompressionByHeader) and by
    // its central directory (ZipFile); the CMake build gives the java of the build and the check.
    const char *java = std::getenv("TAPE_TEST_JAVA");
    const char *check = std::getenv("TAPE_TEST_ZIP_CHECK");

    if (java == nullptr || check == nullptr || *java == '\0') {
        MESSAGE("No Java for the check of the zip64 entry by the JDK (TAPE_TEST_JAVA, TAPE_TEST_ZIP_CHECK)");
        return;
    }

    Directory directory("zip64");
    const std::string file = directory.file("big.qds.zip");
    {
        std::ofstream out(file, std::ios::binary);
        out.write(memory.bytes.data(), static_cast<std::streamsize>(memory.bytes.size()));
        REQUIRE(out.good());
    }

    std::string command = "\"" + std::string(java) + "\" \"" + check + "\" \"" + file + "\" " + std::to_string(SIZE);
#ifdef _WIN32
    // cmd /c drops the first and the last quote of the line.
    command = "\"" + command + "\"";
#endif
    CHECK_MESSAGE(std::system(command.c_str()) == 0, command);
}

TEST_CASE("compression: the timed wait of the file thread ends at its time or when notified") {
    Mutex mutex;
    Condition condition;

    {
        Lock lock(mutex);
        const std::int64_t start = monotonicMillis();
        condition.waitFor(mutex, 50);
        condition.waitFor(mutex, 0);
        condition.waitFor(mutex, -5);
        CHECK(monotonicMillis() - start < 5000);
    }

    // A notification ends a long wait early.
    bool notified = false;
    std::thread notifier([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        Lock lock(mutex);
        notified = true;
        condition.notifyAll();
    });
    {
        Lock lock(mutex);
        const std::int64_t start = monotonicMillis();

        while (!notified && monotonicMillis() - start < 20000) {
            condition.waitFor(mutex, 60000);
        }

        CHECK(notified);
        CHECK(monotonicMillis() - start < 10000);
    }
    notifier.join();

    // A wait of the given time, counted by the monotonic clock (a spurious wake-up only shortens one wait).
    {
        Lock lock(mutex);
        const std::int64_t start = monotonicMillis();

        while (monotonicMillis() - start < 120) {
            condition.waitFor(mutex, 120 - (monotonicMillis() - start));
        }

        CHECK(monotonicMillis() - start < 5000);
    }
}

} // namespace dxfg::tape::test
