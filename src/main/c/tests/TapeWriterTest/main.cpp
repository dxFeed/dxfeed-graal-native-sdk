// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tape writer (dxfg_v4_tape.h): C++ code of the library that runs without an isolate. Its scheme functions, the
// addresses that open a writer, the errors and the life cycle of a writer, the records through the C API with the order
// of the calls, and a call of the writer next to an entry point of the image in one process.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <thread>

namespace dxfg {
namespace test {

namespace {

// The serial types of QD that the writer supports (com.devexperts.qd.SerialFieldType identifiers).
const std::set<int32_t> SUPPORTED_SERIAL_TYPES = {2, 8, 10, 24, 40, 56, 72, 88, 104, 120, 152};

// A directory of its own for the tapes of a test, removed with everything in it.
struct TempDirectory {
    std::filesystem::path path;

    explicit TempDirectory(const char *name) {
        path = std::filesystem::temp_directory_path() / name;
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    ~TempDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        const auto bytes = (path / name).u8string();
        return {bytes.begin(), bytes.end()};
    }
};

// The path of a UTF-8 file name (std::filesystem::u8path is deprecated in C++20).
std::filesystem::path toPath(const std::string &file) {
    return std::u8string(file.begin(), file.end());
}

int32_t findRecord(const char *name) {
    int32_t count = 0;

    REQUIRE(dxfg_v4_tape_get_record_count(&count) == DXFG_EXECUTE_SUCCESSFULLY);

    for (int32_t record = 0; record < count; record++) {
        const char *recordName = nullptr;

        REQUIRE(dxfg_v4_tape_get_record_name(record, &recordName) == DXFG_EXECUTE_SUCCESSFULLY);

        if (std::string(recordName) == name) {
            return record;
        }
    }

    return -1;
}

// Opens a writer that must fail and returns the message of the failure.
std::string openError(const char *address) {
    char error[512] = "unchanged";
    dxfg_v4_tape_writer_t *writer = nullptr;

    CHECK(dxfg_v4_tape_writer_open(address, error, sizeof(error), &writer) == DXFG_EXECUTE_FAIL);
    CHECK(writer == nullptr);

    return error;
}

} // namespace

TEST_CASE("The writer does not write records yet") {
    int32_t available = -1;

    CHECK(dxfg_v4_tape_is_available(&available) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(available == 0);
    CHECK(dxfg_v4_tape_is_available(nullptr) == DXFG_EXECUTE_FAIL);
}

TEST_CASE("The scheme has the records of the OPRA feed and no record of serialized objects") {
    const char *version = nullptr;
    int32_t count = 0;

    REQUIRE(dxfg_v4_tape_get_qd_version(&version) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(version).rfind("QDS-", 0) == 0);
    REQUIRE(dxfg_v4_tape_get_record_count(&count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count > 300);

    for (const char *name : {"Quote", "Trade", "TimeAndSale", "Summary", "Profile", "OptionSale", "Greeks",
                             "TheoPrice", "Underlying", "Series"}) {
        CAPTURE(name);
        CHECK(findRecord(name) >= 0);
    }

    CHECK(findRecord("Message") < 0);
    CHECK(findRecord("Configuration") < 0);

    for (int32_t record = 0; record < count; record++) {
        int32_t fields = 0;

        REQUIRE(dxfg_v4_tape_get_field_count(record, &fields) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(fields > 0);

        for (int32_t field = 0; field < fields; field++) {
            const char *name = nullptr;
            int32_t serialType = -1;

            REQUIRE(dxfg_v4_tape_get_field_name(record, field, &name) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_tape_get_field_serial_type(record, field, &serialType) == DXFG_EXECUTE_SUCCESSFULLY);
            CAPTURE(name);
            CHECK(SUPPORTED_SERIAL_TYPES.count(serialType) == 1);
        }
    }
}

TEST_CASE("The fields of Quote have the serial types of QD") {
    const int32_t quote = findRecord("Quote");
    int32_t fields = 0;
    std::set<std::string> names;

    REQUIRE(quote >= 0);
    REQUIRE(dxfg_v4_tape_get_field_count(quote, &fields) == DXFG_EXECUTE_SUCCESSFULLY);

    for (int32_t field = 0; field < fields; field++) {
        const char *name = nullptr;
        int32_t serialType = -1;

        REQUIRE(dxfg_v4_tape_get_field_name(quote, field, &name) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_get_field_serial_type(quote, field, &serialType) == DXFG_EXECUTE_SUCCESSFULLY);
        names.insert(name);

        const std::string text = name;

        if (text == "BidTime" || text == "AskTime") {
            CHECK(serialType == 56); // TIME_SECONDS
        } else if (text == "BidExchangeCode" || text == "AskExchangeCode") {
            CHECK(serialType == 2); // UTF_CHAR
        } else if (text == "BidPrice" || text == "AskPrice" || text == "BidSize" || text == "AskSize") {
            CHECK(serialType == 120); // WIDE_DECIMAL
        }
    }

    for (const char *name : {"BidTime", "BidExchangeCode", "BidPrice", "BidSize", "AskTime", "AskExchangeCode",
                             "AskPrice", "AskSize"}) {
        CAPTURE(name);
        CHECK(names.count(name) == 1);
    }
}

TEST_CASE("The scheme functions check their arguments") {
    int32_t count = 0;
    const char *name = nullptr;
    int32_t value = 0;

    REQUIRE(dxfg_v4_tape_get_record_count(&count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_get_qd_version(nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_record_count(nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_record_name(-1, &name) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_record_name(count, &name) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_record_name(0, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_field_count(count, &value) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_field_count(0, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_field_name(0, -1, &name) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_field_name(-1, 0, &name) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_field_serial_type(0, 1 << 20, &value) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_get_field_serial_type(0, 0, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(name == nullptr);
}

TEST_CASE("A writer creates an empty tape, closes it once and is released") {
    const TempDirectory directory("dxfg-tape-writer-test-life");
    // A non-ASCII file name: the address is UTF-8 on every platform.
    const std::string file = directory.file("\xD1\x82\xD0\xB5\xD1\x81\xD1\x82.qds");
    const std::string address = "tape:" + file + "[format=binary,time=none][saveAs=raw_data,opt=hs]";
    char error[256] = {};
    dxfg_v4_tape_writer_t *writer = nullptr;

    REQUIRE(dxfg_v4_tape_writer_open(address.c_str(), error, sizeof(error), &writer) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer != nullptr);

    const auto path = toPath(file);

    CHECK(std::filesystem::exists(path));
    CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::filesystem::file_size(path) == 0);

    int32_t code = -1;
    char message[64] = "unchanged";

    CHECK(dxfg_v4_tape_writer_get_error(writer, message, sizeof(message), &code) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(code == DXFG_V4_TAPE_ERROR_NONE);
    CHECK(std::string(message).empty());
    CHECK(dxfg_v4_tape_writer_get_error(writer, nullptr, 0, &code) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_release(writer) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("A writer released without close closes its file") {
    const TempDirectory directory("dxfg-tape-writer-test-release");
    const std::string file = directory.file("released.qds");
    dxfg_v4_tape_writer_t *writer = nullptr;

    REQUIRE(dxfg_v4_tape_writer_open(file.c_str(), nullptr, 0, &writer) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_release(writer) == DXFG_EXECUTE_SUCCESSFULLY);
    // The file is closed, so it can be removed (on Windows too) and created again.
    CHECK(std::filesystem::remove(toPath(file)));
    REQUIRE(dxfg_v4_tape_writer_open(file.c_str(), nullptr, 0, &writer) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_release(writer) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("A malformed address or an unsupported option is an error with a message") {
    CHECK(openError("file.qds[format=csv]").find("format=csv") != std::string::npos);
    CHECK(openError("file.qds[time=sometimes]").find("time=sometimes") != std::string::npos);
    CHECK(openError("file.qds[saveAs=events]").find("saveAs=events") != std::string::npos);
    CHECK(openError("file.qds[opt=h1]").find("opt=h1") != std::string::npos);
    CHECK(openError("file.qds[compression=gzip]").find("compression") != std::string::npos);
    CHECK(openError("file.qds[format]").find("no value") != std::string::npos);
    CHECK(openError("file.qds[format=text][format=binary]").find("twice") != std::string::npos);
    CHECK(openError("[format=text]").find("no file name") != std::string::npos);
    CHECK(openError("tape:").find("no file name") != std::string::npos);
    CHECK(openError("a[format=text]b.qds").find("at its end") != std::string::npos);
    CHECK(openError("file.qds]").find("without '['") != std::string::npos);
    CHECK(openError(nullptr).find("must not be NULL") != std::string::npos);
}

TEST_CASE("A file that cannot be created is an error with the message of the system") {
    const TempDirectory directory("dxfg-tape-writer-test-io");
    const std::string file = directory.file("missing-directory/file.qds");
    char error[512] = {};
    dxfg_v4_tape_writer_t *writer = nullptr;

    CHECK(dxfg_v4_tape_writer_open(file.c_str(), error, sizeof(error), &writer) == DXFG_EXECUTE_FAIL);
    CHECK(writer == nullptr);
    CHECK(std::string(error).find("file.qds") != std::string::npos);

    // A buffer of one byte gets an empty string; no buffer is no error.
    char tiny[1] = {'x'};

    CHECK(dxfg_v4_tape_writer_open(file.c_str(), tiny, sizeof(tiny), &writer) == DXFG_EXECUTE_FAIL);
    CHECK(tiny[0] == '\0');
    CHECK(dxfg_v4_tape_writer_open(file.c_str(), nullptr, 0, &writer) == DXFG_EXECUTE_FAIL);
}

TEST_CASE("The writer functions check their arguments") {
    dxfg_v4_tape_writer_t *writer = nullptr;
    int32_t code = 0;

    CHECK(dxfg_v4_tape_writer_open("file.qds", nullptr, 0, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_close(nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_release(nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_get_error(nullptr, nullptr, 0, &code) == DXFG_EXECUTE_FAIL);
    CHECK(writer == nullptr);
}

namespace {

// A writer of the C API released at the end of the scope.
struct CWriter {
    dxfg_v4_tape_writer_t *writer = nullptr;

    explicit CWriter(const std::string &address) {
        char error[512] = {};

        REQUIRE_MESSAGE(dxfg_v4_tape_writer_open(address.c_str(), error, sizeof(error), &writer) ==
                            DXFG_EXECUTE_SUCCESSFULLY,
                        error);
    }

    CWriter(const CWriter &) = delete;
    CWriter &operator=(const CWriter &) = delete;

    ~CWriter() {
        dxfg_v4_tape_writer_release(writer);
    }

    int32_t code() const {
        int32_t code = -1;

        REQUIRE(dxfg_v4_tape_writer_get_error(writer, nullptr, 0, &code) == DXFG_EXECUTE_SUCCESSFULLY);

        return code;
    }

    std::string message() const {
        char message[512] = {};
        int32_t code = -1;

        REQUIRE(dxfg_v4_tape_writer_get_error(writer, message, sizeof(message), &code) == DXFG_EXECUTE_SUCCESSFULLY);

        return message;
    }

    int32_t field(int32_t record, const char *name) const {
        int32_t field = -1;

        REQUIRE(dxfg_v4_tape_writer_find_field(writer, record, name, &field) == DXFG_EXECUTE_SUCCESSFULLY);

        return field;
    }
};

std::string readFile(const std::string &file) {
    std::ifstream in(toPath(file), std::ios::binary);

    REQUIRE(in.good());

    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("Records and fields are found by name") {
    int32_t quote = -1;
    int32_t record = -1;

    REQUIRE(dxfg_v4_tape_find_record("Quote", &quote) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(quote == findRecord("Quote"));
    REQUIRE(dxfg_v4_tape_find_record("Trade.1min", &record) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(record == findRecord("Trade.1min"));

    record = -7;

    CHECK(dxfg_v4_tape_find_record("NoSuchRecord", &record) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_find_record("Message", &record) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_find_record(nullptr, &record) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_find_record("Quote", nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(record == -7);

    const TempDirectory directory("dxfg-tape-writer-test-find");
    const CWriter message(directory.file("message.qds"));
    const CWriter field(directory.file("field.qds[time=field]"));
    int32_t number = -7;

    CHECK(message.field(quote, "BidTime") == 0);
    CHECK(message.field(quote, "AskSize") == 7);
    CHECK(field.field(quote, "EventTime") == 0);
    CHECK(field.field(quote, "EventSequence") == 1);
    CHECK(field.field(quote, "BidTime") == 2);
    CHECK(dxfg_v4_tape_writer_find_field(message.writer, quote, "EventTime", &number) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(message.message().find("EventTime") != std::string::npos);
    CHECK(dxfg_v4_tape_writer_find_field(message.writer, -1, "BidTime", &number) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_find_field(message.writer, quote, nullptr, &number) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_find_field(message.writer, quote, "BidTime", nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_find_field(nullptr, quote, "BidTime", &number) == DXFG_EXECUTE_FAIL);
    CHECK(number == -7);
}

TEST_CASE("A writer writes records into a binary tape") {
    const TempDirectory directory("dxfg-tape-writer-test-records");
    const std::string file = directory.file("records.qds");
    const int32_t quote = findRecord("Quote");
    const int32_t textMessage = findRecord("TextMessage");

    {
        const CWriter tape("tape:" + file + "[time=none]");
        const int32_t bidExchange = tape.field(quote, "BidExchangeCode");
        const int32_t bidPrice = tape.field(quote, "BidPrice");
        const int32_t bidTime = tape.field(quote, "BidTime");
        const int32_t text = tape.field(textMessage, "Text");

        CHECK(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_int(tape.writer, bidTime, 1796040000) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_string(tape.writer, bidExchange, "Q", 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_wide_decimal(tape.writer, bidPrice, 0x123) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_long(tape.writer, bidPrice, 0x124) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        // NULL with the length 0 is the empty symbol and the null string.
        CHECK(dxfg_v4_tape_writer_begin_record(tape.writer, textMessage, nullptr, 0, 0, 0) ==
              DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_string(tape.writer, text, nullptr, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY); // an empty batch
        CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    const std::string bytes = readFile(file);
    const char *version = nullptr;

    REQUIRE(dxfg_v4_tape_get_qd_version(&version) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(bytes.size() > 64);
    // DESCRIBE_PROTOCOL first, the version of QD in it, the end of the tape last.
    CHECK(bytes.compare(1, 5, "\x01" "DXP3") == 0);
    CHECK(bytes.find(version) != std::string::npos);
    CHECK(bytes.find(std::string("\x05" "Quote", 6)) != std::string::npos);
    // The Quote record: IBM, the record 0, BidTime, 'Q', BidPrice 0x124 and five zeros.
    CHECK(bytes.find(std::string("\x24\x4D\x00\xF0\x6B\x0D\x65\x40\x51\x81\x24\x00\x00\x00\x00\x00", 16)) !=
          std::string::npos);
    CHECK(bytes.back() == '\0');
}

TEST_CASE("The order of the calls: each cell of the table") {
    const TempDirectory directory("dxfg-tape-writer-test-order");
    const std::string file = directory.file("order.qds");
    const int32_t quote = findRecord("Quote");
    const CWriter tape(file + "[time=none]");
    dxfg_v4_tape_writer_t *writer = tape.writer;
    const int32_t bidTime = tape.field(quote, "BidTime");

    // No record open: set and end fail, end batch succeeds.
    CHECK(dxfg_v4_tape_writer_set_int(writer, bidTime, 1) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
    CHECK(dxfg_v4_tape_writer_set_long(writer, bidTime, 1) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_wide_decimal(writer, bidTime, 1) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_string(writer, bidTime, "1", 1) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
    CHECK(dxfg_v4_tape_writer_end_batch(writer) == DXFG_EXECUTE_SUCCESSFULLY);

    // A record open: begin fails and the record fails at its end with that error.
    REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
    CHECK(dxfg_v4_tape_writer_set_int(writer, bidTime, 1) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);

    // A record open: end batch fails, and so does the record.
    REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_batch(writer) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);

    // A set of the wrong type fails the record; the writer goes on with the next one.
    REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_long(writer, bidTime, 1) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(tape.message().find("BidTime") != std::string::npos);
    CHECK(dxfg_v4_tape_writer_set_int(writer, bidTime, 1) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(tape.message().find("BidTime") != std::string::npos);
    REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);

    // The symbol: a NULL with a length, a negative length and invalid UTF-8.
    CHECK(dxfg_v4_tape_writer_begin_record(writer, quote, nullptr, 1, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", -1, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_begin_record(writer, quote, "\xC3", 1, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_begin_record(writer, -1, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);

    // Close with a record open: the record is discarded; a second close returns the same.
    REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "AAPL", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_V4_TAPE_RECORD_DISCARDED);
    CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_V4_TAPE_RECORD_DISCARDED);

    // Closed: everything fails but the close, the error and the release.
    CHECK(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
    CHECK(tape.message().find("closed") != std::string::npos);
    CHECK(dxfg_v4_tape_writer_set_int(writer, bidTime, 1) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_batch(writer) == DXFG_EXECUTE_FAIL);

    // The one good record is in the tape and the discarded one is not.
    const std::string bytes = readFile(file);

    CHECK(bytes.find(std::string("\x24\x4D\x00\x00\x00", 5)) != std::string::npos);
    CHECK(bytes.find(std::string("\xE0\x86\x0C", 3)) == std::string::npos);
}

TEST_CASE("The record functions check the writer and the text format writes no records yet") {
    const int32_t quote = findRecord("Quote");

    CHECK(dxfg_v4_tape_writer_begin_record(nullptr, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_int(nullptr, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_long(nullptr, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_wide_decimal(nullptr, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_string(nullptr, 0, "", 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_record(nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_batch(nullptr) == DXFG_EXECUTE_FAIL);

    const TempDirectory directory("dxfg-tape-writer-test-text");
    const std::string file = directory.file("text.txt");

    {
        const CWriter tape(file + "[format=text]");

        CHECK(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(tape.message().find("text format") != std::string::npos);
        CHECK(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(file).empty());
}

#ifdef __linux__
TEST_CASE("An error of the file is sticky: the next call and the close return it") {
    // /dev/full takes the file but fails every write with ENOSPC.
    const int32_t quote = findRecord("Quote");
    const CWriter tape("/dev/full[time=none]");
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;

    REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    // The end of a batch hands the bytes to the file thread some time after the last hand-over.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    REQUIRE(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);

    for (int i = 0; i < 1000 && result == DXFG_EXECUTE_SUCCESSFULLY; i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        result = dxfg_v4_tape_writer_end_batch(tape.writer);
    }

    CHECK(result == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_set_int(tape.writer, 0, 1) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(tape.message().find("Cannot write") != std::string::npos);
    CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_FAIL);
}
#endif

TEST_CASE("The writer and the entry points of the image are in one library") {
    static const Isolate isolate{};
    const char *buildQdVersion = nullptr;
    const char *tapeQdVersion = nullptr;

    REQUIRE(isolate.thread != nullptr);
    REQUIRE(dxfg_v4_system_get_build_info(isolate.thread, DXFG_V4_BUILD_INFO_QD_VERSION, &buildQdVersion) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(buildQdVersion != nullptr);
    REQUIRE(dxfg_v4_tape_get_qd_version(&tapeQdVersion) == DXFG_EXECUTE_SUCCESSFULLY);
    // The tape header names the QD of the scheme tables, which is the QD of the image.
    CHECK(std::string(tapeQdVersion) == "QDS-" + std::string(buildQdVersion));
    CHECK(dxfg_v4_String_release(isolate.thread, buildQdVersion) == DXFG_EXECUTE_SUCCESSFULLY);
}

} // namespace test
} // namespace dxfg
