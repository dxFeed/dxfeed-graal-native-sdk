// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tape writer (dxfg_v4_tape.h): C++ code of the library that runs without an isolate. Its scheme functions, the
// addresses that open a writer, the errors and the life cycle of a writer, and a call of the writer next to an entry
// point of the image in one process.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>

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
