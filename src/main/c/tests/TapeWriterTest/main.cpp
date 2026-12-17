// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tape writer (dxfg_v4_tape.h): C++ code of the library that runs without an isolate. Its scheme functions, the
// addresses that open a writer, the errors and the life cycle of a writer, the records through the C API with the order
// of the calls, a call of the writer next to an entry point of the image in one process, and the QD version in the
// header of a tape that the QD of the image writes.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <decimal.hpp>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace dxfg {
namespace test {

namespace {

// The serial types of QD that the writer supports (com.devexperts.qd.SerialFieldType identifiers).
const std::set<int32_t> SUPPORTED_SERIAL_TYPES = {2, 8, 10, 24, 40, 56, 72, 88, 104, 120, 152, 249};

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

// The isolate of the tests that call an entry point of the image: one for the process.
const Isolate &sharedIsolate() {
    static const Isolate isolate{};

    return isolate;
}

} // namespace

TEST_CASE("The writer is available, and the feature query of the image says the same") {
    int32_t available = -1;

    CHECK(dxfg_v4_tape_is_available(&available) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(available == 1);
    CHECK(dxfg_v4_tape_is_available(nullptr) == DXFG_EXECUTE_FAIL);

    const Isolate &isolate = sharedIsolate();
    int32_t supported = -1;

    REQUIRE(isolate.thread != nullptr);
    REQUIRE(dxfg_v4_system_is_feature_supported(isolate.thread, DXFG_V4_FEATURE_TAPE_WRITER, &supported) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(supported == available);
}

TEST_CASE("The scheme has the event records, and Message and Configuration with serialized objects") {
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

    // Message (the field Message) and Configuration (Version, then Configuration): SERIAL_OBJECT, 0xF9.
    const int32_t message = findRecord("Message");
    const int32_t configuration = findRecord("Configuration");
    int32_t fieldCount = 0;
    int32_t type = 0;
    const char *fieldName = nullptr;

    REQUIRE(message >= 0);
    REQUIRE(configuration >= 0);
    REQUIRE(dxfg_v4_tape_get_field_count(message, &fieldCount) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(fieldCount == 1);
    REQUIRE(dxfg_v4_tape_get_field_name(message, 0, &fieldName) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(fieldName) == "Message");
    REQUIRE(dxfg_v4_tape_get_field_serial_type(message, 0, &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == 0xF9);
    REQUIRE(dxfg_v4_tape_get_field_count(configuration, &fieldCount) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(fieldCount == 2);
    REQUIRE(dxfg_v4_tape_get_field_name(configuration, 1, &fieldName) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(fieldName) == "Configuration");
    REQUIRE(dxfg_v4_tape_get_field_serial_type(configuration, 1, &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == 0xF9);

    int32_t decimalFields = 0;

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
            decimalFields += serialType == 24 ? 1 : 0; // DECIMAL
        }
    }

    // Every decimal of the scheme is WIDE_DECIMAL, so dxfg_v4_tape_writer_set_double() on a DECIMAL field is checked by
    // the parity table of its conversion only (TapeWriterGoldenTest). A scheme with a DECIMAL field needs a test of
    // set_double on it, like the one of WIDE_DECIMAL below.
    CHECK_MESSAGE(decimalFields == 0, "The scheme has ", decimalFields, " DECIMAL fields: test set_double on them");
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
    CHECK(openError("file.qds[format=json]").find("format=json") != std::string::npos);
    CHECK(openError("file.qds[format=blob:Quote]").find("blob:<record>:<symbol>") != std::string::npos);
    CHECK(openError("file.qds[time=sometimes]").find("time=sometimes") != std::string::npos);
    CHECK(openError("file.qds[saveAs=events]").find("saveAs=events") != std::string::npos);
    CHECK(openError("file.qds[opt=h1]").find("opt=h1") != std::string::npos);
    CHECK(openError("file.qds[compression=bzip2]").find("compression=bzip2") != std::string::npos);
    CHECK(openError("file.qds[dxscheme.bat=nanos]").find("dxscheme.bat=nanos") != std::string::npos);
    CHECK(openError("file.qds[dxscheme.bat=]").find("dxscheme.bat=") != std::string::npos);
    CHECK(openError("file.qds[dxscheme.bat=millis,dxscheme.bat=millis]").find("twice") != std::string::npos);
    CHECK(openError("file.qds[dxscheme.price=int]").find("dxscheme.price") != std::string::npos);
    CHECK(openError("file.qds[format]").find("no value") != std::string::npos);
    CHECK(openError("file.qds[format=text][format=binary]").find("twice") != std::string::npos);
    CHECK(openError("[format=text]").find("no file name") != std::string::npos);
    CHECK(openError("tape:").find("no file name") != std::string::npos);
    CHECK(openError("a[format=text]b.qds").find("at its end") != std::string::npos);
    CHECK(openError("file.qds]").find("without '['") != std::string::npos);
    CHECK(openError(nullptr).find("must not be NULL") != std::string::npos);
}

TEST_CASE("saveAs takes each message type of QD in any case, and an unknown one is an error that lists them") {
    const TempDirectory directory("dxfg-tape-writer-test-save-as");
    const std::string file = directory.file("save-as.qds");

    for (const char *type : {"heartbeat", "RAW_DATA", "Ticker_Data", "stream_data", "history_data",
                             "history_add_subscription", "ticker_remove_subscription", "rmi_request", "text_format"}) {
        for (const char *format : {"binary", "text"}) {
            const std::string address = "tape:" + file + "[saveAs=" + type + ",format=" + format + "]";
            dxfg_v4_tape_writer_t *writer = nullptr;
            char error[256] = {};

            INFO(address);
            CHECK(dxfg_v4_tape_writer_open(address.c_str(), error, sizeof(error), &writer) ==
                  DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(std::string(error).empty());
            CHECK(dxfg_v4_tape_writer_release(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        }
    }

    // The whole list fits the message with a long value too, which is cut short.
    const std::string longValue(200, 'x');

    for (const std::string &value : {std::string("events"), std::string("raw data"), std::string(), longValue}) {
        const std::string message = openError(("file.qds[saveAs=" + value + "]").c_str());

        INFO(message);
        CHECK(message.find("saveAs=" + value.substr(0, 32) + ":") != std::string::npos);
        CHECK(message.find("heartbeat, ") != std::string::npos);
        CHECK(message.find("raw_data, ticker_data, ") != std::string::npos);
        CHECK(message.find("history_add_subscription, ") != std::string::npos);
        CHECK(message.find("or text_format") != std::string::npos);
    }

    // The cut of a long value falls between UTF-8 characters: "x" and 20 two-byte "e acute" are cut to 31 bytes.
    std::string utf8Value = "x";
    std::string utf8Shown = "x";

    for (int i = 0; i < 20; i++) {
        utf8Value += "\xC3\xA9";
        utf8Shown += i < 15 ? "\xC3\xA9" : "";
    }

    CHECK(openError(("file.qds[saveAs=" + utf8Value + "]").c_str()).find("saveAs=" + utf8Shown + ": heartbeat, ") !=
          std::string::npos);

    CHECK(openError("file.qds[saveAs=raw_data,saveAs=heartbeat]").find("twice") != std::string::npos);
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

// Up to 3.20.0 the open of a text tape that could not be created crashed the process: the failed open finished a sink
// that had never opened.
TEST_CASE("A text or binary tape that cannot be created fails to open, with or without a buffer for the error") {
    const TempDirectory directory("dxfg-tape-writer-test-uncreatable");
    // A file in a directory that does not exist, and a directory as the file.
    const std::string files[] = {directory.file("missing-directory/file.qds"), directory.file("directory")};

    REQUIRE(std::filesystem::create_directory(toPath(files[1])));

    for (const char *format : {"text", "binary"}) {
        for (const auto &file : files) {
            const std::string address = "tape:" + file + "[format=" + format + "]";
            INFO(address);

            CHECK(openError(address.c_str()).find("Cannot create the file") != std::string::npos);

            dxfg_v4_tape_writer_t *writer = nullptr;

            CHECK(dxfg_v4_tape_writer_open(address.c_str(), nullptr, 0, &writer) == DXFG_EXECUTE_FAIL);
            CHECK(writer == nullptr);
        }
    }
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

TEST_CASE("The serial types of a writer follow its dxscheme.bat: the Bid and Ask times in milliseconds with millis") {
    constexpr int32_t TIME_SECONDS = 56;
    constexpr int32_t SEQUENCE = 72;
    constexpr int32_t TIME_MILLIS = 152;
    const TempDirectory directory("dxfg-tape-writer-test-bat");
    const CWriter byDefault(directory.file("default.qds"));
    const CWriter seconds(directory.file("seconds.qds[dxscheme.bat=Seconds]"));
    const CWriter millis(directory.file("millis.qds[dxscheme.bat=millis]"));
    const CWriter millisField(directory.file("millis-field.qds[time=field,dxscheme.bat=MILLIS]"));
    const int32_t quote = findRecord("Quote");
    const int32_t marketMaker = findRecord("MarketMaker");
    int32_t count = 0;
    int32_t type = -1;
    std::set<std::string> differ{};

    REQUIRE(quote >= 0);
    REQUIRE(marketMaker >= 0);
    REQUIRE(dxfg_v4_tape_get_record_count(&count) == DXFG_EXECUTE_SUCCESSFULLY);

    // Every field: the type of the default scheme without the option and with seconds; with millis, TIME_MILLIS for
    // the Bid and Ask times of Quote, its regional records and MarketMaker only, as QD with dxscheme.bat=millis.
    for (int32_t record = 0; record < count; record++) {
        const char *recordName = nullptr;
        int32_t fields = 0;

        REQUIRE(dxfg_v4_tape_get_record_name(record, &recordName) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_get_field_count(record, &fields) == DXFG_EXECUTE_SUCCESSFULLY);

        for (int32_t field = 0; field < fields; field++) {
            const char *fieldName = nullptr;
            int32_t schemeType = -1;
            int32_t defaultType = -1;
            int32_t secondsType = -1;
            int32_t millisType = -1;

            REQUIRE(dxfg_v4_tape_get_field_name(record, field, &fieldName) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_tape_get_field_serial_type(record, field, &schemeType) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_tape_writer_get_field_serial_type(byDefault.writer, record, field, &defaultType) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_tape_writer_get_field_serial_type(seconds.writer, record, field, &secondsType) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, record, field, &millisType) ==
                    DXFG_EXECUTE_SUCCESSFULLY);

            const std::string name = std::string(recordName) + "." + fieldName;

            CAPTURE(name);
            CHECK(defaultType == schemeType);
            CHECK(secondsType == schemeType);

            if (millisType != schemeType) {
                differ.insert(name);
                CHECK(schemeType == TIME_SECONDS);
                CHECK(millisType == TIME_MILLIS);
            }
        }
    }

    // Quote, Quote&A to Quote&Z and MarketMaker, two fields each.
    CHECK(differ.size() == 56);

    for (const auto &name : differ) {
        CAPTURE(name);

        const auto dot = name.find('.');
        const std::string record = name.substr(0, dot);
        const std::string field = name.substr(dot + 1);

        CHECK((field == "BidTime" || field == "AskTime"));
        CHECK((record == "Quote" || record == "MarketMaker" || (record.size() == 7 && record.rfind("Quote&", 0) == 0)));
    }

    // The fields as the writer numbers them: the virtual time fields of time=field first.
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millisField.writer, quote, 0, &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == TIME_SECONDS);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millisField.writer, quote, 1, &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == SEQUENCE);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millisField.writer, quote, millisField.field(quote, "BidTime"),
                                                    &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == TIME_MILLIS);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millisField.writer, marketMaker,
                                                    millisField.field(marketMaker, "AskTime"),
                                                    &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == TIME_MILLIS);

    int32_t fields = 0;

    REQUIRE(dxfg_v4_tape_get_field_count(quote, &fields) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millisField.writer, quote, fields + 1, &type) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type != TIME_SECONDS);

    // The arguments: the type is written on success only, and the error is the last error of the writer.
    type = -7;

    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, quote, fields, &type) == DXFG_EXECUTE_FAIL);
    CHECK(millis.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millisField.writer, quote, fields + 2, &type) ==
          DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, quote, -1, &type) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, -1, 0, &type) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, count, 0, &type) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, quote, 0, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(nullptr, quote, 0, &type) == DXFG_EXECUTE_FAIL);
    CHECK(type == -7);

    // A millis time takes a long, not an int: the int fails the record. The type is told with a record open, without
    // changing the record, and after the close.
    const int32_t bidTime = millis.field(quote, "BidTime");

    REQUIRE(dxfg_v4_tape_writer_begin_record(millis.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_int(millis.writer, bidTime, 1796040000) == DXFG_EXECUTE_FAIL);
    CHECK(millis.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(millis.message().find("BidTime") != std::string::npos);
    CHECK(dxfg_v4_tape_writer_end_record(millis.writer) == DXFG_EXECUTE_FAIL);
    REQUIRE(dxfg_v4_tape_writer_begin_record(millis.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_long(millis.writer, bidTime, 1796040000123) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, quote, bidTime, &type) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == TIME_MILLIS);
    CHECK(dxfg_v4_tape_writer_end_record(millis.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_close(millis.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    type = -7;
    CHECK(dxfg_v4_tape_writer_get_field_serial_type(millis.writer, quote, bidTime, &type) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == TIME_MILLIS);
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

TEST_CASE("The record functions check the writer and the text format writes records") {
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
        const CWriter tape(file + "[format=text,time=none]");

        CHECK(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    // The header, the description of the record, its line and the footer, with the line ends of the platform.
#ifdef _WIN32
    const std::string eol = "\r\n";
#else
    const std::string eol = "\n";
#endif
    const std::string text = readFile(file);

    CHECK(text.rfind("==DXP3\ttype=tape\t", 0) == 0);
    CHECK(text.find(eol + "=Quote\tEventSymbol\t") != std::string::npos);
    CHECK(text.find(eol + "Quote\tIBM\t") != std::string::npos);
    REQUIRE(text.size() >= 2 + eol.size());
    CHECK(text.compare(text.size() - 2 - eol.size(), std::string::npos, "==" + eol) == 0);
}

TEST_CASE("Several fields are found in one call, and a name that is not found is -1 and an error") {
    const int32_t quote = findRecord("Quote");
    const TempDirectory directory("dxfg-tape-writer-test-find-fields");
    const CWriter message(directory.file("message.qds[time=none]"));
    const CWriter field(directory.file("field.qds[time=field]"));

    const char *names[] = {"BidTime", "AskSize", "BidPrice"};
    int32_t fields[] = {-7, -7, -7};

    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, names, 3, fields) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(fields[0] == message.field(quote, "BidTime"));
    CHECK(fields[1] == message.field(quote, "AskSize"));
    CHECK(fields[2] == message.field(quote, "BidPrice"));

    // time=field: the virtual fields come first and the others follow.
    const char *timeNames[] = {"EventSequence", "BidTime", "EventTime"};

    CHECK(dxfg_v4_tape_writer_find_fields(field.writer, quote, timeNames, 3, fields) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(fields[0] == 1);
    CHECK(fields[1] == 2);
    CHECK(fields[2] == 0);

    // A name that is not found (and a NULL one): -1, the others still found, the first one named in the error.
    const char *missing[] = {"BidTime", "NoSuchField", "AskSize", nullptr, "EventTime"};
    int32_t missingFields[] = {-7, -7, -7, -7, -7};

    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, missing, 5, missingFields) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(message.message().find("NoSuchField") != std::string::npos);
    CHECK(message.message().find("the name 1") != std::string::npos);
    CHECK(missingFields[0] == message.field(quote, "BidTime"));
    CHECK(missingFields[1] == -1);
    CHECK(missingFields[2] == message.field(quote, "AskSize"));
    CHECK(missingFields[3] == -1);
    CHECK(missingFields[4] == -1); // EventTime is a field of time=field only

    const char *nullFirst[] = {"BidTime", nullptr, "NoSuchField"};

    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, nullFirst, 3, fields) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(message.message().find("NULL") != std::string::npos);
    CHECK(fields[0] == message.field(quote, "BidTime"));
    CHECK(fields[1] == -1);
    CHECK(fields[2] == -1);

    // The arguments: nothing is written on these errors.
    int32_t untouched[] = {-7, -7, -7};

    CHECK(dxfg_v4_tape_writer_find_fields(nullptr, quote, names, 3, untouched) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, -1, names, 3, untouched) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, 1 << 20, names, 3, untouched) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, names, -1, untouched) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, nullptr, 3, untouched) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, names, 3, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(untouched[0] == -7);
    CHECK(untouched[1] == -7);
    CHECK(untouched[2] == -7);

    // No names: success, nothing written, NULL pointers allowed.
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, nullptr, 0, nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, names, 0, untouched) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(untouched[0] == -7);

    // A closed writer still finds its fields, as dxfg_v4_tape_writer_find_field() does.
    REQUIRE(dxfg_v4_tape_writer_close(message.writer) == DXFG_EXECUTE_SUCCESSFULLY);

    int32_t closedFields[] = {-7, -7, -7};
    int32_t bidPrice = -7;

    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, names, 3, closedFields) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_find_field(message.writer, quote, "BidPrice", &bidPrice) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(closedFields[0] == message.field(quote, "BidTime"));
    CHECK(closedFields[2] == bidPrice);
    CHECK(dxfg_v4_tape_writer_find_fields(message.writer, quote, missing, 5, missingFields) == DXFG_EXECUTE_FAIL);
    CHECK(message.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("Finding fields with a record open does not change the record") {
    const TempDirectory directory("dxfg-tape-writer-test-find-open");
    const int32_t quote = findRecord("Quote");
    const char *names[] = {"BidExchangeCode", "BidPrice"};
    const char *wrong[] = {"BidPrice", "NoSuchField"};

    // The same records, with the calls of find_fields inside them (one that fails) or without them.
    const auto write = [&](const std::string &file, bool find) {
        const CWriter tape(file);
        int32_t fields[2] = {};

        REQUIRE(dxfg_v4_tape_writer_find_fields(tape.writer, quote, names, 2, fields) == DXFG_EXECUTE_SUCCESSFULLY);
        const int32_t bidTime = tape.field(quote, "BidTime");

        // In the order of the record (the fast path of the binary format) and out of it (the stored form).
        for (const bool inOrder : {true, false}) {
            REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 1796040000123) ==
                    DXFG_EXECUTE_SUCCESSFULLY);

            if (inOrder) {
                CHECK(dxfg_v4_tape_writer_set_int(tape.writer, bidTime, 1796040000) == DXFG_EXECUTE_SUCCESSFULLY);
            } else {
                CHECK(dxfg_v4_tape_writer_set_double(tape.writer, fields[1], 7.5) == DXFG_EXECUTE_SUCCESSFULLY);
            }

            if (find) {
                int32_t found[2] = {};

                CHECK(dxfg_v4_tape_writer_find_fields(tape.writer, quote, names, 2, found) ==
                      DXFG_EXECUTE_SUCCESSFULLY);
                CHECK(dxfg_v4_tape_writer_find_fields(tape.writer, quote, wrong, 2, found) == DXFG_EXECUTE_FAIL);
                CHECK(dxfg_v4_tape_writer_find_fields(tape.writer, -1, names, 2, found) == DXFG_EXECUTE_FAIL);
            }

            CHECK(dxfg_v4_tape_writer_set_string(tape.writer, fields[0], "Q", 1) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_set_double(tape.writer, fields[1], 150.55) == DXFG_EXECUTE_SUCCESSFULLY);

            if (!inOrder) {
                CHECK(dxfg_v4_tape_writer_set_int(tape.writer, bidTime, 1796040000) == DXFG_EXECUTE_SUCCESSFULLY);
            }

            CHECK(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    };

    for (const char *options : {"[time=none]", "[time=field]", "[format=text,time=none]"}) {
        CAPTURE(options);
        const std::string with = directory.file("with.qds") + options;
        const std::string without = directory.file("without.qds") + options;

        write(with, true);
        write(without, false);
        CHECK(readFile(directory.file("with.qds")) == readFile(directory.file("without.qds")));
    }
}

namespace {

// The doubles of the set_double tests: the rounding of QD, NaN, the infinities, -0.0, the extremes of a double and a
// long, and values that WideDecimal cannot hold exactly.
const double TEST_DOUBLES[] = {0.0,
                               -0.0,
                               150.55,
                               -150.55,
                               100,
                               0.5,
                               0.0001,
                               1e-12,
                               1e18,
                               9.223372036854776e18,
                               -9.223372036854776e18,
                               1.0 / 3,
                               123456789.987654321,
                               1e-130,
                               1e130,
                               std::numeric_limits<double>::denorm_min(),
                               std::numeric_limits<double>::max(),
                               std::numeric_limits<double>::lowest(),
                               std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()};

// Writes Quote and Trade records whose WIDE_DECIMAL fields are each double of TEST_DOUBLES, in the order of the record
// and out of it, by set(writer, field, value), and returns the bytes of the tape.
std::string writeDoubles(const std::string &file, const std::string &options,
                         const std::function<int32_t(dxfg_v4_tape_writer_t *, int32_t, double)> &set) {
    const int32_t quote = findRecord("Quote");
    const int32_t trade = findRecord("Trade");

    {
        const CWriter tape(file + options);
        const char *quoteNames[] = {"BidTime", "BidExchangeCode", "BidPrice", "BidSize",
                                    "AskTime", "AskExchangeCode", "AskPrice", "AskSize"};
        const char *tradeNames[] = {"Price", "Size", "Change", "DayVolume", "DayTurnover"};
        int32_t q[8] = {};
        int32_t t[5] = {};

        REQUIRE(dxfg_v4_tape_writer_find_fields(tape.writer, quote, quoteNames, 8, q) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_find_fields(tape.writer, trade, tradeNames, 5, t) == DXFG_EXECUTE_SUCCESSFULLY);

        int64_t timeMillis = 1796040000000;

        for (const double value : TEST_DOUBLES) {
            // In order: the fast path of the binary format.
            REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, timeMillis++) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_set_int(tape.writer, q[0], 1796040000) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_set_string(tape.writer, q[1], "Q", 1) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, q[2], value) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, q[3], -value) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_set_int(tape.writer, q[4], 1796040001) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_set_string(tape.writer, q[5], "Z", 1) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, q[6], value * 7) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, q[7], value / 3) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);

            // Out of order and a field set twice: the stored form.
            REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, trade, "AAPL", 4, 0, timeMillis++) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, t[4], value) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, t[0], value + 0.25) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, t[2], -value) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(set(tape.writer, t[0], value * 1e-3) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        }

        CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    return readFile(file);
}

} // namespace

TEST_CASE("A double sets a WIDE_DECIMAL field to the WideDecimal of QD, in both formats and on both paths") {
    // WideDecimal.composeWide of QD (TapeWriterGoldenTest compares the conversion with QD on a large table).
    CHECK(dxfg::tape::decimal::composeWide(150.55) == ((15055 << 8) | 130));
    CHECK(dxfg::tape::decimal::composeWide(std::numeric_limits<double>::quiet_NaN()) == 0);
    CHECK(dxfg::tape::decimal::composeWide(std::numeric_limits<double>::infinity()) == 0x100);
    CHECK(dxfg::tape::decimal::composeWide(-std::numeric_limits<double>::infinity()) == -0x100);

    const TempDirectory directory("dxfg-tape-writer-test-double");

    for (const char *options : {"[time=none]", "[time=field]", "[time=message]", "[format=text,time=none]",
                                "[format=text]"}) {
        CAPTURE(options);

        const std::string byDouble =
            writeDoubles(directory.file("double.qds"), options, &dxfg_v4_tape_writer_set_double);
        const std::string byRaw =
            writeDoubles(directory.file("raw.qds"), options, [](dxfg_v4_tape_writer_t *writer, int32_t field,
                                                                 double value) {
                return dxfg_v4_tape_writer_set_wide_decimal(writer, field, dxfg::tape::decimal::composeWide(value));
            });

        CHECK(byDouble.size() > 1000);
        CHECK(byDouble == byRaw);
    }
}

TEST_CASE("A double on a field that is not decimal fails the record at its end") {
    const TempDirectory directory("dxfg-tape-writer-test-double-type");
    const int32_t quote = findRecord("Quote");
    const int32_t textMessage = findRecord("TextMessage");

    CHECK(dxfg_v4_tape_writer_set_double(nullptr, 0, 1.5) == DXFG_EXECUTE_FAIL);

    for (const char *options : {"[time=field]", "[format=text,time=field]"}) {
        CAPTURE(options);
        const CWriter tape(directory.file("type.qds") + options);
        dxfg_v4_tape_writer_t *writer = tape.writer;
        const int32_t bidTime = tape.field(quote, "BidTime");
        const int32_t bidExchange = tape.field(quote, "BidExchangeCode");
        const int32_t bidPrice = tape.field(quote, "BidPrice");
        const int32_t text = tape.field(textMessage, "Text");

        // No record open.
        CHECK(dxfg_v4_tape_writer_set_double(writer, bidPrice, 1.5) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);

        // A TIME_SECONDS, a UTF_CHAR, a virtual time field (EventTime) and a field out of range: each fails the
        // record with INVALID_ARGUMENT, and the record fails at its end with the first of the errors.
        for (const int32_t field : {bidTime, bidExchange, 0, 1 << 20, -1}) {
            CAPTURE(field);
            REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 1796040000123) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_set_double(writer, field, 1.5) == DXFG_EXECUTE_FAIL);
            CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);

            const std::string message = tape.message();

            if (field == bidTime) {
                CHECK(message.find("BidTime") != std::string::npos);
                CHECK(message.find("a double") != std::string::npos);
            }

            CHECK(dxfg_v4_tape_writer_set_double(writer, bidPrice, 2.5) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
            CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
            CHECK(tape.message() == message);
        }

        // A UTF_CHAR_ARRAY field.
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, textMessage, "IBM", 3, 0, 1796040000123) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_double(writer, text, 1.5) == DXFG_EXECUTE_FAIL);
        CHECK(tape.message().find("Text") != std::string::npos);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);

        // The writer goes on with the next record.
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 1796040000123) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_double(writer, bidPrice, 2.5) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);

        // Closed.
        CHECK(dxfg_v4_tape_writer_set_double(writer, bidPrice, 2.5) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
    }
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

    // A batch: every record fails with the error of the file.
    dxfg_v4_tape_record_t records[2] = {};
    int32_t errors[2] = {-1, -1};
    int32_t failed = -1;

    for (auto &record : records) {
        record.struct_size = sizeof(dxfg_v4_tape_record_t);
        record.record = quote;
    }

    CHECK(dxfg_v4_tape_writer_write_batch(tape.writer, records, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
    CHECK(failed == 2);
    CHECK(errors[0] == DXFG_V4_TAPE_ERROR_IO);
    CHECK(errors[1] == DXFG_V4_TAPE_ERROR_IO);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_FAIL);
    CHECK(tape.code() == DXFG_V4_TAPE_ERROR_IO);
    CHECK(tape.message().find("Cannot write") != std::string::npos);
    CHECK(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_FAIL);
}
#endif

namespace {

dxfg_v4_tape_value_t number(int64_t value) {
    return {value, nullptr};
}

dxfg_v4_tape_value_t text(const char *value) {
    return {static_cast<int64_t>(std::strlen(value)), value};
}

// A record of a batch: the values are borrowed from the vector, which must outlive the call.
dxfg_v4_tape_record_t batchRecord(int32_t record, const char *symbol, const std::vector<dxfg_v4_tape_value_t> &values,
                                  int32_t eventFlags = 0, int64_t timeMillis = 0) {
    dxfg_v4_tape_record_t result{};

    result.struct_size = sizeof(dxfg_v4_tape_record_t);
    result.record = record;
    result.symbol = symbol;
    result.symbol_length = symbol == nullptr ? 0 : static_cast<int32_t>(std::strlen(symbol));
    result.event_flags = eventFlags;
    result.time_millis = timeMillis;
    result.value_count = static_cast<int32_t>(values.size());
    result.values = values.empty() ? nullptr : values.data();

    return result;
}

// Writes a Quote (time=none) with the calls of a record: the symbol, then BidTime, BidExchangeCode, BidPrice.
void writeQuote(dxfg_v4_tape_writer_t *writer, int32_t quote, const char *symbol, int32_t bidTime,
                const char *exchange, int64_t bidPrice) {
    REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, symbol, static_cast<int32_t>(std::strlen(symbol)), 0, 0) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_tape_writer_set_int(writer, 0, bidTime) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_tape_writer_set_string(writer, 1, exchange, static_cast<int32_t>(std::strlen(exchange))) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_tape_writer_set_wide_decimal(writer, 2, bidPrice) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);
}

} // namespace

TEST_CASE("The batch call checks its arguments and fails as a whole") {
    const TempDirectory directory("dxfg-tape-writer-test-batch-arguments");
    const std::string file = directory.file("arguments.qds");
    const int32_t quote = findRecord("Quote");
    const std::vector<dxfg_v4_tape_value_t> values = {number(1796040000), text("Q"), number(0x5DC82)};
    dxfg_v4_tape_record_t records[2] = {batchRecord(quote, "IBM", values), batchRecord(quote, "AAPL", values)};
    int32_t errors[2] = {-1, -1};
    int32_t failed = -1;

    // No writer: each record fails with a wrong argument.
    CHECK(dxfg_v4_tape_writer_write_batch(nullptr, records, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
    CHECK(failed == 2);
    CHECK(errors[0] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
    CHECK(errors[1] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);

    {
        const CWriter tape(file + "[time=none]");
        dxfg_v4_tape_writer_t *writer = tape.writer;

        // NULL records with a count, a negative count.
        CHECK(dxfg_v4_tape_writer_write_batch(writer, nullptr, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(failed == 2);
        CHECK(errors[1] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(dxfg_v4_tape_writer_write_batch(writer, records, -1, nullptr, &failed) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(failed == 0);

        // The struct_size of the first record: less than 8 or not a multiple of 8.
        for (const int32_t size : {0, 4, 12, -56}) {
            CAPTURE(size);
            records[0].struct_size = size;
            errors[0] = errors[1] = -1;

            CHECK(dxfg_v4_tape_writer_write_batch(writer, records, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
            CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
            CHECK(tape.message().find("struct_size") != std::string::npos);
            CHECK(failed == 2);
            CHECK(errors[0] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
            CHECK(errors[1] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        }

        records[0].struct_size = sizeof(dxfg_v4_tape_record_t);

        // NULL records without a count: only the end of the batch; no output is fine too.
        CHECK(dxfg_v4_tape_writer_write_batch(writer, nullptr, 0, nullptr, nullptr) == DXFG_EXECUTE_SUCCESSFULLY);

        // A record open: the call fails, writes nothing, and the open record fails at its end.
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "MSFT", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_write_batch(writer, records, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(failed == 2);
        CHECK(errors[0] == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(errors[1] == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);

        // Closed: the call fails.
        CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_write_batch(writer, records, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
        CHECK(tape.message().find("closed") != std::string::npos);
        CHECK(failed == 2);
        CHECK(errors[0] == DXFG_V4_TAPE_ERROR_INVALID_STATE);
    }

    // Nothing was written: no record, so no byte.
    CHECK(readFile(file).empty());
}

TEST_CASE("A record of a batch that fails is not written, the others are") {
    const TempDirectory directory("dxfg-tape-writer-test-batch-failures");
    const std::string expectedFile = directory.file("expected.qds");
    const std::string actualFile = directory.file("actual.qds");
    const int32_t quote = findRecord("Quote");
    const int32_t textMessage = findRecord("TextMessage");

    {
        const CWriter tape(expectedFile + "[time=none]");
        const int32_t textField = tape.field(textMessage, "Text");

        writeQuote(tape.writer, quote, "IBM", 1796040000, "Q", 0x5DC82);
        writeQuote(tape.writer, quote, "AAPL", 1796040001, "", 0x5DC83);
        REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, textMessage, nullptr, 0, 0, 0) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_set_string(tape.writer, textField, "", 0) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        writeQuote(tape.writer, quote, "MSFT", 1796040002, "\xC3\xA9", 0x5DC84);
        REQUIRE(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        writeQuote(tape.writer, quote, "SPY", 1796040003, "A", 0x5DC85);
        REQUIRE(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    {
        const CWriter tape(actualFile + "[time=none]");
        const int32_t textField = tape.field(textMessage, "Text");
        const std::vector<dxfg_v4_tape_value_t> ibm = {number(1796040000), text("Q"), number(0x5DC82)};
        // The exchange code as the empty string, which is 0.
        const std::vector<dxfg_v4_tape_value_t> aapl = {number(1796040001), text(""), number(0x5DC83)};
        const std::vector<dxfg_v4_tape_value_t> msft = {number(1796040002), number(0xE9), number(0x5DC84)};
        // A string for BidTime, a number out of the range of an int, a number for a UTF_CHAR_ARRAY field, a string
        // longer than an int, a negative length, a code point out of range.
        const std::vector<dxfg_v4_tape_value_t> stringForInt = {text("1"), text("Q"), number(1)};
        const std::vector<dxfg_v4_tape_value_t> outOfInt = {number(int64_t{1} << 31)};
        const std::vector<dxfg_v4_tape_value_t> tooLong = {number(0), {int64_t{1} << 31, "Q"}};
        const std::vector<dxfg_v4_tape_value_t> negativeLength = {number(0), {-1, "Q"}};
        const std::vector<dxfg_v4_tape_value_t> badCodePoint = {number(0), number(0x110000)};
        std::vector<dxfg_v4_tape_value_t> textValues(static_cast<size_t>(textField + 1), number(0));
        std::vector<dxfg_v4_tape_value_t> textNumber = textValues;
        textValues[static_cast<size_t>(textField)] = text("");
        textNumber[static_cast<size_t>(textField)] = number(3);
        // One value more than the fields of Quote.
        const std::vector<dxfg_v4_tape_value_t> tooMany(9, number(0));

        std::vector<dxfg_v4_tape_record_t> records = {
            batchRecord(quote, "IBM", ibm),            // 0: written
            batchRecord(quote, nullptr, ibm),          // 1: a NULL symbol with a length (set below)
            batchRecord(quote, "AAPL", aapl),          // 2: written
            batchRecord(quote, "X", stringForInt),     // 3: a string for an int field
            batchRecord(textMessage, nullptr, textValues), // 4: written, the empty symbol as NULL with 0
            batchRecord(quote, "X", outOfInt),         // 5: out of the range of an int
            batchRecord(quote, "X", tooLong),          // 6: a string longer than an int
            batchRecord(quote, "X", negativeLength),   // 7: a negative length
            batchRecord(quote, "X", badCodePoint),     // 8: not a code point
            batchRecord(textMessage, "X", textNumber), // 9: a number for a UTF_CHAR_ARRAY field
            batchRecord(quote, "X", tooMany),          // 10: too many values
            batchRecord(quote, "X", {}),               // 11: values NULL with a count (set below)
            batchRecord(quote, "X", ibm),              // 12: a reserved member (set below)
            batchRecord(quote, "X", ibm),              // 13: the other reserved member (set below)
            batchRecord(-1, "X", ibm),                 // 14: no such record
            batchRecord(quote, "\xC3", ibm),           // 15: a symbol that is not UTF-8
            batchRecord(quote, "MSFT", msft),          // 16: written
        };

        records[1].symbol_length = 3;
        records[11].value_count = 2;
        records[12].instrument_id = 1;
        records[13].flags = 1;

        std::vector<int32_t> errors(records.size(), -1);
        int32_t failed = -1;

        CHECK(dxfg_v4_tape_writer_write_batch(tape.writer, records.data(), static_cast<int32_t>(records.size()),
                                              errors.data(), &failed) == DXFG_EXECUTE_FAIL);
        CHECK(failed == 13);

        for (size_t i = 0; i < records.size(); i++) {
            CAPTURE(i);
            const bool written = i == 0 || i == 2 || i == 4 || i == 16;

            CHECK(errors[i] == (written ? DXFG_V4_TAPE_ERROR_NONE : DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT));
        }

        // The error of the first record that failed, with its index.
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(tape.message().find("record 1 of the batch") != std::string::npos);
        CHECK(tape.message().find("symbol") != std::string::npos);

        // The writer goes on: the next batch is written.
        const std::vector<dxfg_v4_tape_value_t> spy = {number(1796040003), number('A'), number(0x5DC85)};
        const dxfg_v4_tape_record_t next = batchRecord(quote, "SPY", spy);

        CHECK(dxfg_v4_tape_writer_write_batch(tape.writer, &next, 1, errors.data(), &failed) ==
              DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(failed == 0);
        CHECK(errors[0] == DXFG_V4_TAPE_ERROR_NONE);
        REQUIRE(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(actualFile) == readFile(expectedFile));
}

TEST_CASE("A SERIAL_OBJECT field takes the bytes of an object in a binary tape, by calls and by batches") {
    const TempDirectory directory("dxfg-tape-writer-test-bytes");
    const std::string expectedFile = directory.file("expected.qds");
    const std::string actualFile = directory.file("actual.qds");
    const int32_t message = findRecord("Message");
    const int32_t configuration = findRecord("Configuration");
    const int32_t quote = findRecord("Quote");
    // The Java serialization of the string "hi", as Marshalled.getBytes() of QD gives it.
    static const char OBJECT[] = "\xAC\xED\x00\x05\x74\x00\x02\x68\x69";
    const auto objectSize = static_cast<int32_t>(sizeof(OBJECT) - 1);

    REQUIRE(message >= 0);
    REQUIRE(configuration >= 0);
    CHECK(dxfg_v4_tape_writer_set_bytes(nullptr, 0, OBJECT, objectSize) == DXFG_EXECUTE_FAIL);

    {
        const CWriter tape(expectedFile + "[time=none]");
        dxfg_v4_tape_writer_t *writer = tape.writer;
        const int32_t object = tape.field(message, "Message");
        const int32_t version = tape.field(configuration, "Version");
        const int32_t config = tape.field(configuration, "Configuration");
        const int32_t bidPrice = tape.field(quote, "BidPrice");

        // No record open.
        CHECK(dxfg_v4_tape_writer_set_bytes(writer, object, OBJECT, objectSize) == DXFG_EXECUTE_FAIL);
        CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);

        // The bytes, the null object (NULL, or not set) and the empty array.
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_bytes(writer, object, OBJECT, objectSize) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_bytes(writer, object, nullptr, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_bytes(writer, object, "", 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        // Out of order: the stored form.
        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, configuration, "IBM", 3, 0, 0) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_bytes(writer, config, OBJECT, objectSize) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_int(writer, version, 7) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY);

        // Wrong bytes, bytes for another field and another setter for the object: each fails the record.
        const std::vector<std::pair<const char *, std::function<int32_t()>>> failures = {
            {"Wrong bytes", [&] { return dxfg_v4_tape_writer_set_bytes(writer, object, nullptr, 3); }},
            {"Wrong bytes", [&] { return dxfg_v4_tape_writer_set_bytes(writer, object, OBJECT, -1); }},
            {"from a string", [&] { return dxfg_v4_tape_writer_set_string(writer, object, "a", 1); }},
            {"from an int", [&] { return dxfg_v4_tape_writer_set_int(writer, object, 0); }},
        };

        for (const auto &[part, call] : failures) {
            CAPTURE(part);
            REQUIRE(dxfg_v4_tape_writer_begin_record(writer, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(call() == DXFG_EXECUTE_FAIL);
            CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
            CHECK(tape.message().find(part) != std::string::npos);
            CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
        }

        REQUIRE(dxfg_v4_tape_writer_begin_record(writer, quote, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_tape_writer_set_bytes(writer, bidPrice, OBJECT, objectSize) == DXFG_EXECUTE_FAIL);
        CHECK(tape.message().find("BidPrice") != std::string::npos);
        CHECK(tape.message().find("from bytes") != std::string::npos);
        CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);

        CHECK(dxfg_v4_tape_writer_end_batch(writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    {
        const CWriter tape(actualFile + "[time=none]");
        const int32_t version = tape.field(configuration, "Version");
        const std::vector<dxfg_v4_tape_value_t> bytes = {{objectSize, OBJECT}};
        const std::vector<dxfg_v4_tape_value_t> null = {number(0)};
        const std::vector<dxfg_v4_tape_value_t> empty = {text("")};
        std::vector<dxfg_v4_tape_value_t> config(static_cast<size_t>(version + 2), number(0));
        config[static_cast<size_t>(version)] = number(7);
        config[static_cast<size_t>(version + 1)] = {objectSize, OBJECT};
        // A number other than 0 for the object, and a negative length.
        const std::vector<dxfg_v4_tape_value_t> numberForObject = {number(5)};
        const std::vector<dxfg_v4_tape_value_t> negativeLength = {{-1, OBJECT}};

        std::vector<dxfg_v4_tape_record_t> records = {
            batchRecord(message, "IBM", bytes),            // 0: written
            batchRecord(message, "IBM", null),             // 1: written, the null object
            batchRecord(message, "IBM", {}),               // 2: written, not set
            batchRecord(message, "X", numberForObject),    // 3: a number for the object
            batchRecord(message, "IBM", empty),            // 4: written, the empty array
            batchRecord(message, "X", negativeLength),     // 5: a negative length
            batchRecord(configuration, "IBM", config),     // 6: written
        };
        std::vector<int32_t> errors(records.size(), -1);
        int32_t failed = -1;

        CHECK(dxfg_v4_tape_writer_write_batch(tape.writer, records.data(), static_cast<int32_t>(records.size()),
                                              errors.data(), &failed) == DXFG_EXECUTE_FAIL);
        CHECK(failed == 2);

        for (size_t i = 0; i < records.size(); i++) {
            CAPTURE(i);
            CHECK(errors[i] == (i == 3 || i == 5 ? DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT : DXFG_V4_TAPE_ERROR_NONE));
        }

        CHECK(tape.message().find("an object") != std::string::npos);
        REQUIRE(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    const std::string expected = readFile(expectedFile);

    CHECK(readFile(actualFile) == expected);
    // The description names the type SERIAL_OBJECT (0xF9, a compact int of two bytes); the record has the size of the
    // object and its bytes.
    CHECK(expected.find(std::string("\x07" "Message" "\x80\xF9", 10)) != std::string::npos);
    CHECK(expected.find(std::string("\x09", 1) + std::string(OBJECT, sizeof(OBJECT) - 1)) != std::string::npos);
}

TEST_CASE("A text or csv tape rejects the records with a SERIAL_OBJECT field, by calls and by batches") {
    const int32_t message = findRecord("Message");
    const int32_t configuration = findRecord("Configuration");
    const int32_t quote = findRecord("Quote");

    for (const char *tapeName : {"text.txt[format=text,time=none]", "tape.csv[format=csv,time=none]"}) {
        CAPTURE(tapeName);
        const TempDirectory directory("dxfg-tape-writer-test-bytes-text");
        const CWriter tape(directory.file(tapeName));
        dxfg_v4_tape_writer_t *writer = tape.writer;
        // A symbol that the fast path takes and one that it leaves to the slow path.
        const std::string longSymbol(100, 'S');

        for (const int32_t record : {message, configuration}) {
            for (const std::string &symbol : {std::string("IBM"), longSymbol}) {
                CAPTURE(record);
                CAPTURE(symbol);
                CHECK(dxfg_v4_tape_writer_begin_record(writer, record, symbol.data(),
                                                       static_cast<int32_t>(symbol.size()), 0, 0) == DXFG_EXECUTE_FAIL);
                CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
                CHECK(tape.message().find("SERIAL_OBJECT") != std::string::npos);
                CHECK(tape.message().find("binary") != std::string::npos);
                CHECK(tape.message().find("text and csv formats") != std::string::npos);
                // No record is open.
                CHECK(dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_FAIL);
                CHECK(tape.code() == DXFG_V4_TAPE_ERROR_INVALID_STATE);
            }
        }

        const std::vector<dxfg_v4_tape_value_t> none = {};
        const std::vector<dxfg_v4_tape_value_t> ibm = {number(1796040000), text("Q"), number(0x5DC82)};
        const dxfg_v4_tape_record_t records[] = {batchRecord(message, "IBM", none), batchRecord(quote, "IBM", ibm)};
        int32_t errors[2] = {-1, -1};
        int32_t failed = -1;

        CHECK(dxfg_v4_tape_writer_write_batch(writer, records, 2, errors, &failed) == DXFG_EXECUTE_FAIL);
        const std::string batchError = tape.message();
        CAPTURE(batchError);
        CHECK(failed == 1);
        CHECK(errors[0] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(errors[1] == DXFG_V4_TAPE_ERROR_NONE);
        CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }
}

namespace {

// The struct of an older release: the members up to time_millis.
struct ShortRecord {
    int32_t struct_size;
    int32_t record;
    const char *symbol;
    int32_t symbol_length;
    int32_t event_flags;
    int64_t time_millis;
};

// The struct of a later release: two more members.
struct LongRecord {
    dxfg_v4_tape_record_t record;
    int64_t more[2];
};

} // namespace

TEST_CASE("A batch reads the members that struct_size covers") {
    static_assert(sizeof(ShortRecord) == 32, "the short struct");
    static_assert(sizeof(LongRecord) == sizeof(dxfg_v4_tape_record_t) + 16, "the long struct");

    const TempDirectory directory("dxfg-tape-writer-test-batch-size");
    const std::string expectedFile = directory.file("expected.qds");
    const std::string shortFile = directory.file("short.qds");
    const std::string longFile = directory.file("long.qds");
    const int32_t quote = findRecord("Quote");
    const int32_t timeAndSale = findRecord("TimeAndSale");

    // The records without values, with flags and times.
    {
        const CWriter tape(expectedFile);

        REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, quote, "IBM", 3, 0, 1796040000123) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_begin_record(tape.writer, timeAndSale, "AAPL", 4, 0x02, 1796040000124) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_end_record(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_end_batch(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    // A shorter struct: the missing members (value_count and values) are 0.
    {
        const CWriter tape(shortFile);
        const ShortRecord records[2] = {{32, quote, "IBM", 3, 0, 1796040000123},
                                        {32, timeAndSale, "AAPL", 4, 0x02, 1796040000124}};
        int32_t failed = -1;

        CHECK(dxfg_v4_tape_writer_write_batch(tape.writer, reinterpret_cast<const dxfg_v4_tape_record_t *>(records),
                                              2, nullptr, &failed) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(failed == 0);
        REQUIRE(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(shortFile) == readFile(expectedFile));

    // A longer struct: accepted while the unknown members are 0; a record with one that is not 0 fails, and so does a
    // record whose struct_size differs from the first one.
    {
        const CWriter tape(longFile);
        LongRecord records[4] = {};
        const std::vector<dxfg_v4_tape_value_t> none{};

        records[0].record = batchRecord(quote, "IBM", none, 0, 1796040000123);
        records[1].record = batchRecord(quote, "BAD", none, 0, 1796040000123);
        records[1].more[1] = 5;
        records[2].record = batchRecord(quote, "BAD", none, 0, 1796040000123);
        records[3].record = batchRecord(timeAndSale, "AAPL", none, 0x02, 1796040000124);

        for (auto &record : records) {
            record.record.struct_size = sizeof(LongRecord);
        }

        records[2].record.struct_size = sizeof(dxfg_v4_tape_record_t);

        int32_t errors[4] = {-1, -1, -1, -1};
        int32_t failed = -1;

        CHECK(dxfg_v4_tape_writer_write_batch(tape.writer, &records[0].record, 4, errors, &failed) ==
              DXFG_EXECUTE_FAIL);
        CHECK(failed == 2);
        CHECK(errors[0] == DXFG_V4_TAPE_ERROR_NONE);
        CHECK(errors[1] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(errors[2] == DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT);
        CHECK(errors[3] == DXFG_V4_TAPE_ERROR_NONE);
        CHECK(tape.message().find("record 1 of the batch") != std::string::npos);
        REQUIRE(dxfg_v4_tape_writer_close(tape.writer) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    CHECK(readFile(longFile) == readFile(expectedFile));
}

TEST_CASE("The writer and the entry points of the image are in one library") {
    const Isolate &isolate = sharedIsolate();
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

// MDAPI-710: the QD of the image wrote QDS-3.359+file-UNKNOWN into the header of its tapes on macOS x64.
TEST_CASE("The QD of the image writes the QD version of the writer into the header of a tape") {
    const Isolate &isolate = sharedIsolate();
    const TempDirectory directory("dxfg-tape-writer-test-qd-header");
    const std::string file = directory.file("qd.txt");
    const std::string address = "tape:" + file + "[format=text,time=none]";
    const char *tapeQdVersion = nullptr;
    dxfg_v4_endpoint_builder_t *builder = nullptr;
    dxfg_v4_endpoint_t *endpoint = nullptr;
    dxfg_v4_publisher_t *publisher = nullptr;

    REQUIRE(isolate.thread != nullptr);
    REQUIRE(dxfg_v4_tape_get_qd_version(&tapeQdVersion) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_DXEndpoint_newBuilder(isolate.thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_Builder_withRole(isolate.thread, builder, DXFG_ENDPOINT_ROLE_PUBLISHER) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    // Without a subscription a publisher drops its events; the wildcard subscribes the tape to everything.
    CHECK(dxfg_v4_DXEndpoint_Builder_withProperty(isolate.thread, builder, "dxfeed.wildcard.enable", "true") ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_Builder_build(isolate.thread, builder, &endpoint) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_JavaObjectHandler_release(isolate.thread, &builder->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(endpoint != nullptr);
    REQUIRE(dxfg_v4_DXEndpoint_getPublisher(isolate.thread, endpoint, &publisher) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_connect(isolate.thread, endpoint, address.c_str()) == DXFG_EXECUTE_SUCCESSFULLY);

    dxfg_v4_quote_t quote{};
    quote.market_event.event_type.clazz = DXFG_EVENT_QUOTE;
    quote.market_event.event_symbol = "IBM";
    quote.bid_price = 1.5;

    dxfg_v4_event_type_t *events[] = {&quote.market_event.event_type};
    dxfg_v4_event_type_list list{1, events};

    CHECK(dxfg_v4_DXPublisher_publishEvents(isolate.thread, publisher, &list) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_JavaObjectHandler_release(isolate.thread, &publisher->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    // Waits for the quote to reach the tape and closes it, so the file has everything that QD wrote.
    CHECK(dxfg_v4_DXEndpoint_awaitProcessed(isolate.thread, endpoint) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_DXEndpoint_closeAndAwaitTermination(isolate.thread, endpoint) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_JavaObjectHandler_release(isolate.thread, &endpoint->handler) == DXFG_EXECUTE_SUCCESSFULLY);

    // The header is the first line, ==DXP3<TAB>type=tape<TAB>version=QDS-3.359<TAB>opt=hs...: the whole value of
    // version= is compared, so a suffix such as +file-UNKNOWN fails the test.
    const std::string bytes = readFile(file);
    const std::string header = bytes.substr(0, bytes.find('\n'));
    const std::string key = "\tversion=";
    const auto keyStart = header.find(key);

    CAPTURE(header);
    REQUIRE(header.rfind("==DXP3\t", 0) == 0);
    REQUIRE(keyStart != std::string::npos);

    const auto valueStart = keyStart + key.size();

    CHECK(header.substr(valueStart, header.find('\t', valueStart) - valueStart) == std::string(tapeQdVersion));
}

TEST_CASE("The QTP functions of an address of several parts, and the tape ones give the same bytes") {
    const TempDirectory directory("dxfg-tape-writer-test-qtp");
    const std::string qtpTape = "tape:" + directory.file("qtp.qds") + "[time=none]";
    const std::string tapeTape = "tape:" + directory.file("tape.qds") + "[time=none]";
    char message[256] = "";
    dxfg_v4_qtp_writer_t *qtp = nullptr;
    REQUIRE(dxfg_v4_qtp_writer_open(("(" + qtpTape + ")(:0)").c_str(), message, sizeof(message), &qtp) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_tape_writer_t *tape = nullptr;
    REQUIRE(dxfg_v4_tape_writer_open(tapeTape.c_str(), message, sizeof(message), &tape) == DXFG_EXECUTE_SUCCESSFULLY);

    int32_t count = 0;
    REQUIRE(dxfg_v4_qtp_writer_get_part_count(qtp, &count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 2);
    dxfg_v4_qtp_part_status_t status{};
    REQUIRE(dxfg_v4_qtp_writer_get_part_status(qtp, 1, &status) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(status.kind == DXFG_V4_QTP_PART_LISTEN);
    CHECK(status.port > 0);
    CHECK(dxfg_v4_qtp_writer_get_part_status(qtp, 2, &status) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_get_part_status(qtp, 0, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_get_part_status(nullptr, 0, &status) == DXFG_EXECUTE_FAIL);
    char partMessage[64] = "x";
    REQUIRE(dxfg_v4_qtp_writer_get_part_error(qtp, 1, partMessage, sizeof(partMessage)) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(partMessage[0] == '\0');
    CHECK(dxfg_v4_qtp_writer_get_part_error(qtp, -1, partMessage, sizeof(partMessage)) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_get_part_count(nullptr, &count) == DXFG_EXECUTE_FAIL);

    // A wrong part is no error of the writer.
    int32_t code = -1;
    REQUIRE(dxfg_v4_qtp_writer_get_error(qtp, message, sizeof(message), &code) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(code == DXFG_V4_QTP_ERROR_NONE);

    // The same batch through write_batch, in the types of each group.
    int32_t quote = -1;
    REQUIRE(dxfg_v4_qtp_find_record("Quote", &quote) == DXFG_EXECUTE_SUCCESSFULLY);
    int32_t fieldCount = 0;
    REQUIRE(dxfg_v4_qtp_get_field_count(quote, &fieldCount) == DXFG_EXECUTE_SUCCESSFULLY);
    int32_t tapeFieldCount = 0;
    REQUIRE(dxfg_v4_tape_get_field_count(quote, &tapeFieldCount) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(tapeFieldCount == fieldCount);
    std::vector<dxfg_v4_qtp_value_t> qtpValues(static_cast<std::size_t>(fieldCount));
    std::vector<dxfg_v4_tape_value_t> tapeValues(static_cast<std::size_t>(fieldCount));

    for (int32_t i = 0; i < fieldCount; i++) {
        qtpValues[static_cast<std::size_t>(i)].value = i;
        tapeValues[static_cast<std::size_t>(i)].value = i;
    }

    dxfg_v4_qtp_record_t qtpRecords[2] = {};
    dxfg_v4_tape_record_t tapeRecords[2] = {};
    const char *symbols[2] = {"AAPL", "IBM"};

    for (int i = 0; i < 2; i++) {
        qtpRecords[i].struct_size = sizeof(dxfg_v4_qtp_record_t);
        qtpRecords[i].record = quote;
        qtpRecords[i].symbol = symbols[i];
        qtpRecords[i].symbol_length = static_cast<int32_t>(std::strlen(symbols[i]));
        qtpRecords[i].event_flags = i == 1 ? 0x02 /* REMOVE_EVENT */ : 0;
        qtpRecords[i].value_count = fieldCount;
        qtpRecords[i].values = qtpValues.data();
        tapeRecords[i].struct_size = sizeof(dxfg_v4_tape_record_t);
        tapeRecords[i].record = quote;
        tapeRecords[i].symbol = symbols[i];
        tapeRecords[i].symbol_length = qtpRecords[i].symbol_length;
        tapeRecords[i].event_flags = qtpRecords[i].event_flags;
        tapeRecords[i].value_count = fieldCount;
        tapeRecords[i].values = tapeValues.data();
    }

    int32_t failed = -1;
    CHECK(dxfg_v4_qtp_writer_write_batch(qtp, qtpRecords, 2, nullptr, &failed) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(failed == 0);
    CHECK(dxfg_v4_tape_writer_write_batch(tape, tapeRecords, 2, nullptr, &failed) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(failed == 0);
    CHECK(dxfg_v4_qtp_writer_close(qtp) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_close(tape) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_release(qtp) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_release(tape) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(readFile(directory.file("qtp.qds")) == readFile(directory.file("tape.qds")));
}

namespace {

// Builds the scheme of the runtime scheme test: Trade (id 5, with time) with a 64-bit price and its VOID half, and
// Plain (id 2, no time) whose time-like first field is left VOID, as QD lists their int fields.
dxfg_v4_qtp_scheme_t *buildRuntimeScheme() {
    dxfg_v4_qtp_scheme_t *scheme = nullptr;
    REQUIRE(dxfg_v4_qtp_scheme_new(&scheme) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(scheme != nullptr);
    char error[256] = "unchanged";
    int32_t trade = -1;
    REQUIRE(dxfg_v4_qtp_scheme_add_record(scheme, "Trade", 5, 1, error, sizeof(error), &trade) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(trade == 0);
    const struct {
        const char *name;
        int32_t serialType;
    } tradeFields[] = {{"Time", 56}, {"Sequence", 72}, {"Price", 120}, {"Price$VoidTail", 0}, {"Size", 8},
                       {"Text", 10}};

    for (const auto &field : tradeFields) {
        REQUIRE(dxfg_v4_qtp_scheme_add_field(scheme, trade, field.name, field.serialType, error, sizeof(error)) ==
                DXFG_EXECUTE_SUCCESSFULLY);
    }

    int32_t plain = -1;
    REQUIRE(dxfg_v4_qtp_scheme_add_record(scheme, "Plain", 2, 0, error, sizeof(error), &plain) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(plain == 1);
    REQUIRE(dxfg_v4_qtp_scheme_add_field(scheme, plain, "Plain.$Void", 0, error, sizeof(error)) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_qtp_scheme_add_field(scheme, plain, "Value", 24, error, sizeof(error)) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    // Success leaves the buffer as it was.
    CHECK(std::string(error) == "unchanged");
    return scheme;
}

} // namespace

TEST_CASE("The scheme functions build a scheme and report its errors through the buffer") {
    char error[256] = "";
    int32_t record = -1;
    CHECK(dxfg_v4_qtp_scheme_new(nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_scheme_add_record(nullptr, "Trade", 0, 0, error, sizeof(error), &record) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("must not be NULL") != std::string::npos);
    CHECK(dxfg_v4_qtp_scheme_add_field(nullptr, 0, "Price", 24, error, sizeof(error)) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("must not be NULL") != std::string::npos);
    CHECK(dxfg_v4_qtp_scheme_release(nullptr) == DXFG_EXECUTE_SUCCESSFULLY);

    dxfg_v4_qtp_scheme_t *scheme = buildRuntimeScheme();
    CHECK(dxfg_v4_qtp_scheme_add_record(scheme, "Trade", 6, 0, error, sizeof(error), &record) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("has the record Trade already") != std::string::npos);
    CHECK(dxfg_v4_qtp_scheme_add_record(scheme, "Quote", 5, 0, error, sizeof(error), &record) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("has the id 5 of the record Trade") != std::string::npos);
    CHECK(dxfg_v4_qtp_scheme_add_record(scheme, "Quote", 3, 0, error, sizeof(error), nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(record == -1);
    CHECK(dxfg_v4_qtp_scheme_add_field(scheme, 1, "Flag", 1, error, sizeof(error)) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("is not one that the writer writes: VOID (0)") != std::string::npos);
    CHECK(dxfg_v4_qtp_scheme_add_field(scheme, 2, "Flag", 8, nullptr, 0) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_scheme_release(scheme) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("A writer opened with a scheme numbers and names its records and fields, and writes them") {
    const TempDirectory directory("dxfg-tape-writer-test-scheme");
    const std::string binaryFile = directory.file("runtime.qds");
    const std::string textFile = directory.file("runtime.txt");
    dxfg_v4_qtp_scheme_t *scheme = buildRuntimeScheme();
    char error[256] = "";
    dxfg_v4_qtp_writer_t *writer = nullptr;
    dxfg_v4_qtp_writer_t *text = nullptr;

    CHECK(dxfg_v4_qtp_writer_open_with_scheme(nullptr, scheme, error, sizeof(error), &writer) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_open_with_scheme(binaryFile.c_str(), nullptr, error, sizeof(error), &writer) ==
          DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("must not be NULL") != std::string::npos);
    CHECK(dxfg_v4_qtp_writer_open_with_scheme(binaryFile.c_str(), scheme, error, sizeof(error), nullptr) ==
          DXFG_EXECUTE_FAIL);
    REQUIRE(dxfg_v4_qtp_writer_open_with_scheme(binaryFile.c_str(), scheme, error, sizeof(error), &writer) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_qtp_writer_open_with_scheme((textFile + "[format=text]").c_str(), scheme, error, sizeof(error),
                                                &text) == DXFG_EXECUTE_SUCCESSFULLY);

    // The writers have copies of the scheme: it may be released at once.
    CHECK(dxfg_v4_qtp_scheme_release(scheme) == DXFG_EXECUTE_SUCCESSFULLY);

    int32_t count = 0;
    REQUIRE(dxfg_v4_qtp_writer_get_record_count(writer, &count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 2);
    CHECK(dxfg_v4_qtp_writer_get_record_count(writer, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_get_record_count(nullptr, &count) == DXFG_EXECUTE_FAIL);
    const char *name = nullptr;
    REQUIRE(dxfg_v4_qtp_writer_get_record_name(writer, 1, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "Plain");
    CHECK(dxfg_v4_qtp_writer_get_record_name(writer, 2, &name) == DXFG_EXECUTE_FAIL);
    int32_t trade = -1;
    REQUIRE(dxfg_v4_qtp_writer_find_record(writer, "Trade", &trade) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(trade == 0);
    int32_t quote = -1;
    CHECK(dxfg_v4_qtp_writer_find_record(writer, "Quote", &quote) == DXFG_EXECUTE_FAIL);
    CHECK(quote == -1);

    // The fields without the VOID ones; the binary tape has time=message, the text one time=field (EventTime and
    // EventSequence first).
    REQUIRE(dxfg_v4_qtp_writer_get_field_count(writer, trade, &count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 5);
    REQUIRE(dxfg_v4_qtp_writer_get_field_count(text, trade, &count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 7);
    REQUIRE(dxfg_v4_qtp_writer_get_field_name(writer, trade, 3, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "Size");
    REQUIRE(dxfg_v4_qtp_writer_get_field_name(text, trade, 1, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "EventSequence");
    CHECK(dxfg_v4_qtp_writer_get_field_name(writer, trade, 5, &name) == DXFG_EXECUTE_FAIL);
    int32_t price = -1;
    REQUIRE(dxfg_v4_qtp_writer_find_field(writer, trade, "Price", &price) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(price == 2);
    int32_t serialType = 0;
    REQUIRE(dxfg_v4_qtp_writer_get_field_serial_type(writer, trade, price, &serialType) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(serialType == 120);
    REQUIRE(dxfg_v4_qtp_writer_get_field_count(writer, 1, &count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 1);

    for (dxfg_v4_qtp_writer_t *each : {writer, text}) {
        const int32_t first = each == text ? 2 : 0;
        REQUIRE(dxfg_v4_qtp_writer_begin_record(each, trade, "AAPL", 4, 0, 1796040000000) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_qtp_writer_set_double(each, first + 2, 12.5) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_qtp_writer_set_int(each, first + 3, 100) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_qtp_writer_set_string(each, first + 4, "x", 1) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_qtp_writer_end_record(each) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_qtp_writer_close(each) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(dxfg_v4_qtp_writer_release(each) == DXFG_EXECUTE_SUCCESSFULLY);
    }

    const std::string binary = readFile(binaryFile);
    CHECK(binary.find("Trade") != std::string::npos);
    CHECK(binary.find("Price") != std::string::npos);
    CHECK(binary.find("Void") == std::string::npos);
    const std::string written = readFile(textFile);
    CHECK(written.find("=Trade\tEventSymbol\tEventTime\tTime\tSequence\tPrice\tSize\tText") != std::string::npos);
    CHECK(written.find("=Plain") == std::string::npos); // described when first written
    CHECK(written.find("Trade\tAAPL\t") != std::string::npos);
}

TEST_CASE("A writer opened with a scheme rejects dxscheme options and an empty scheme, and creates no file") {
    const TempDirectory directory("dxfg-tape-writer-test-scheme-errors");
    dxfg_v4_qtp_scheme_t *scheme = buildRuntimeScheme();
    dxfg_v4_qtp_scheme_t *empty = nullptr;
    REQUIRE(dxfg_v4_qtp_scheme_new(&empty) == DXFG_EXECUTE_SUCCESSFULLY);
    char error[512] = "";
    dxfg_v4_qtp_writer_t *writer = nullptr;

    const std::string bat = directory.file("bat.qds");
    CHECK(dxfg_v4_qtp_writer_open_with_scheme((bat + "[dxscheme.bat=millis]").c_str(), scheme, error, sizeof(error),
                                              &writer) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("dxscheme.bat") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(toPath(bat)));

    const std::string price = directory.file("price.qds");
    CHECK(dxfg_v4_qtp_writer_open((price + "[dxscheme.price=int]").c_str(), error, sizeof(error), &writer) ==
          DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("dxfg_v4_qtp_writer_open_with_scheme") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(toPath(price)));

    const std::string none = directory.file("empty.qds");
    CHECK(dxfg_v4_qtp_writer_open_with_scheme(none.c_str(), empty, error, sizeof(error), &writer) ==
          DXFG_EXECUTE_FAIL);
    CHECK(std::string(error).find("no records") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(toPath(none)));
    CHECK(writer == nullptr);

    CHECK(dxfg_v4_qtp_scheme_release(empty) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_scheme_release(scheme) == DXFG_EXECUTE_SUCCESSFULLY);
}
} // namespace test
} // namespace dxfg
