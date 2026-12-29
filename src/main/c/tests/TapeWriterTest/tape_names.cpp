// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The deprecated tape functions (dxfg_v4_tape.h) next to their QTP twins: the same results, errors and bytes of a tape.
// This file goes away together with dxfg_v4_tape.h. The macro is defined empty before the headers, which disables the
// deprecation of the tape functions (the way integrators can silence it).
#define DXFG_DEPRECATED(message)

#include <doctest.h>
#include <dxfg_api.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace dxfg {
namespace test {

namespace {

// A directory of its own for the tapes of a test, removed with everything in it.
struct TapeDirectory {
    std::filesystem::path path;

    explicit TapeDirectory(const char *name) {
        path = std::filesystem::temp_directory_path() / name;
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    ~TapeDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }

    std::string file(const char *name) const {
        const auto bytes = (path / name).u8string();
        return {bytes.begin(), bytes.end()};
    }
};

std::string tapeBytes(const std::string &file) {
    std::ifstream in(std::filesystem::path(std::u8string(file.begin(), file.end())), std::ios::binary);

    REQUIRE(in.good());

    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int32_t recordOf(const char *name) {
    int32_t record = -1;

    REQUIRE(dxfg_v4_qtp_find_record(name, &record) == DXFG_EXECUTE_SUCCESSFULLY);

    return record;
}

// The same last error of a writer of each group: the code and the message.
void checkSameError(dxfg_v4_tape_writer_t *tape, dxfg_v4_qtp_writer_t *qtp, int32_t expectedCode) {
    char tapeMessage[512] = "tape";
    char qtpMessage[512] = "qtp";
    int32_t tapeCode = -1;
    int32_t qtpCode = -1;

    REQUIRE(dxfg_v4_tape_writer_get_error(tape, tapeMessage, sizeof(tapeMessage), &tapeCode) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_qtp_writer_get_error(qtp, qtpMessage, sizeof(qtpMessage), &qtpCode) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(tapeCode == expectedCode);
    CHECK(qtpCode == expectedCode);
    CHECK(std::string(tapeMessage) == std::string(qtpMessage));
}

} // namespace

TEST_CASE("The tape scheme functions give what the QTP ones give") {
    int32_t tapeAvailable = -1;
    int32_t qtpAvailable = -1;
    const char *tapeVersion = nullptr;
    const char *qtpVersion = nullptr;
    int32_t tapeCount = 0;
    int32_t qtpCount = 0;

    CHECK(dxfg_v4_tape_is_available(&tapeAvailable) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_is_available(&qtpAvailable) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(tapeAvailable == qtpAvailable);
    REQUIRE(dxfg_v4_tape_get_qd_version(&tapeVersion) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_qtp_get_qd_version(&qtpVersion) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(tapeVersion) == std::string(qtpVersion));
    REQUIRE(dxfg_v4_tape_get_record_count(&tapeCount) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_qtp_get_record_count(&qtpCount) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(tapeCount == qtpCount);

    for (int32_t record = 0; record < qtpCount; record++) {
        const char *tapeName = nullptr;
        const char *qtpName = nullptr;
        int32_t tapeFields = 0;
        int32_t qtpFields = 0;

        REQUIRE(dxfg_v4_tape_get_record_name(record, &tapeName) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_qtp_get_record_name(record, &qtpName) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(std::string(tapeName) == std::string(qtpName));
        REQUIRE(dxfg_v4_tape_get_field_count(record, &tapeFields) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_qtp_get_field_count(record, &qtpFields) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(tapeFields == qtpFields);

        for (int32_t field = 0; field < qtpFields; field++) {
            const char *tapeField = nullptr;
            const char *qtpField = nullptr;
            int32_t tapeType = -1;
            int32_t qtpType = -1;

            REQUIRE(dxfg_v4_tape_get_field_name(record, field, &tapeField) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_qtp_get_field_name(record, field, &qtpField) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(std::string(tapeField) == std::string(qtpField));
            REQUIRE(dxfg_v4_tape_get_field_serial_type(record, field, &tapeType) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(dxfg_v4_qtp_get_field_serial_type(record, field, &qtpType) == DXFG_EXECUTE_SUCCESSFULLY);
            CHECK(tapeType == qtpType);
        }
    }

    int32_t tapeRecord = -1;
    int32_t qtpRecord = -1;

    CHECK(dxfg_v4_tape_find_record("Quote", &tapeRecord) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_find_record("Quote", &qtpRecord) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(tapeRecord == qtpRecord);
    tapeRecord = -1;
    qtpRecord = -1;
    CHECK(dxfg_v4_tape_find_record("NoSuchRecord", &tapeRecord) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_find_record("NoSuchRecord", &qtpRecord) == DXFG_EXECUTE_FAIL);
    CHECK(tapeRecord == -1);
    CHECK(qtpRecord == -1);
}

TEST_CASE("A tape writer and a QTP writer given the same calls give the same results and the same bytes") {
    const TapeDirectory directory("dxfg-tape-writer-test-tape-names");
    const std::string tapeFile = directory.file("tape.qds");
    const std::string qtpFile = directory.file("qtp.qds");
    const std::string options = "[time=none,dxscheme.bat=millis]";
    const int32_t quote = recordOf("Quote");
    const int32_t textMessage = recordOf("TextMessage");
    const int32_t message = recordOf("Message");
    char tapeError[256] = "";
    char qtpError[256] = "";
    dxfg_v4_tape_writer_t *tape = nullptr;
    dxfg_v4_qtp_writer_t *qtp = nullptr;

    // open: the same failure for a wrong option, then a writer of each group.
    CHECK(dxfg_v4_tape_writer_open("file.qds[format=json]", tapeError, sizeof(tapeError), &tape) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_open("file.qds[format=json]", qtpError, sizeof(qtpError), &qtp) == DXFG_EXECUTE_FAIL);
    CHECK(tape == nullptr);
    CHECK(qtp == nullptr);
    CHECK(std::string(tapeError) == std::string(qtpError));
    REQUIRE(dxfg_v4_tape_writer_open((tapeFile + options).c_str(), tapeError, sizeof(tapeError), &tape) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_qtp_writer_open((qtpFile + options).c_str(), qtpError, sizeof(qtpError), &qtp) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    const auto fieldOf = [&](int32_t record, const char *name) {
        int32_t tapeField = -1;
        int32_t qtpField = -1;

        REQUIRE(dxfg_v4_tape_writer_find_field(tape, record, name, &tapeField) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_qtp_writer_find_field(qtp, record, name, &qtpField) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(tapeField == qtpField);

        return qtpField;
    };
    const int32_t bidTime = fieldOf(quote, "BidTime");
    const int32_t bidExchange = fieldOf(quote, "BidExchangeCode");
    const int32_t bidPrice = fieldOf(quote, "BidPrice");
    const int32_t bidSize = fieldOf(quote, "BidSize");
    const int32_t askExchange = fieldOf(quote, "AskExchangeCode");
    const int32_t text = fieldOf(textMessage, "Text");
    const int32_t object = fieldOf(message, "Message");

    // find_fields, with a name that is not a field.
    const char *names[] = {"AskPrice", "NoSuchField", "BidPrice"};
    int32_t tapeFields[3] = {-2, -2, -2};
    int32_t qtpFields[3] = {-2, -2, -2};

    CHECK(dxfg_v4_tape_writer_find_fields(tape, quote, names, 3, tapeFields) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_find_fields(qtp, quote, names, 3, qtpFields) == DXFG_EXECUTE_FAIL);
    checkSameError(tape, qtp, DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);

    for (int i = 0; i < 3; i++) {
        CHECK(tapeFields[i] == qtpFields[i]);
    }

    int32_t tapeType = -1;
    int32_t qtpType = -1;

    CHECK(dxfg_v4_tape_writer_get_field_serial_type(tape, quote, bidTime, &tapeType) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_get_field_serial_type(qtp, quote, bidTime, &qtpType) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(tapeType == qtpType);
    CHECK(qtpType == 152); // TIME_MILLIS

    // A record of each setter.
    CHECK(dxfg_v4_tape_writer_begin_record(tape, quote, "IBM", 3, 0, 1796040000000) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_begin_record(qtp, quote, "IBM", 3, 0, 1796040000000) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_long(tape, bidTime, 1796040000123) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_set_long(qtp, bidTime, 1796040000123) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_int(tape, bidExchange, 'Q') == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_set_int(qtp, bidExchange, 'Q') == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_string(tape, askExchange, "N", 1) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_set_string(qtp, askExchange, "N", 1) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_double(tape, bidPrice, 150.55) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_set_double(qtp, bidPrice, 150.55) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_wide_decimal(tape, bidSize, (15055 << 8) | 130) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_set_wide_decimal(qtp, bidSize, (15055 << 8) | 130) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_record(tape) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_end_record(qtp) == DXFG_EXECUTE_SUCCESSFULLY);

    const unsigned char bytes[] = {0xAC, 0xED, 0x00, 0x05};

    CHECK(dxfg_v4_tape_writer_begin_record(tape, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_begin_record(qtp, message, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_bytes(tape, object, bytes, static_cast<int32_t>(sizeof(bytes))) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_set_bytes(qtp, object, bytes, static_cast<int32_t>(sizeof(bytes))) ==
          DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_record(tape) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_end_record(qtp) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_end_batch(tape) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_end_batch(qtp) == DXFG_EXECUTE_SUCCESSFULLY);

    // A record that fails at its end.
    CHECK(dxfg_v4_tape_writer_begin_record(tape, textMessage, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_begin_record(qtp, textMessage, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_set_double(tape, text, 1.5) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_set_double(qtp, text, 1.5) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_tape_writer_end_record(tape) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_end_record(qtp) == DXFG_EXECUTE_FAIL);
    checkSameError(tape, qtp, DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);

    // The same batch through write_batch, in the types of each group: the second record fails.
    std::vector<dxfg_v4_tape_value_t> tapeValues(static_cast<std::size_t>(bidExchange) + 1);
    std::vector<dxfg_v4_qtp_value_t> qtpValues(static_cast<std::size_t>(bidExchange) + 1);
    dxfg_v4_tape_record_t tapeRecords[2] = {};
    dxfg_v4_qtp_record_t qtpRecords[2] = {};
    const char *symbols[2] = {"AAPL", "MSFT"};

    tapeValues[static_cast<std::size_t>(bidExchange)].value = 'A';
    qtpValues[static_cast<std::size_t>(bidExchange)].value = 'A';

    for (int i = 0; i < 2; i++) {
        tapeRecords[i].struct_size = sizeof(dxfg_v4_tape_record_t);
        tapeRecords[i].record = i == 0 ? quote : -1;
        tapeRecords[i].symbol = symbols[i];
        tapeRecords[i].symbol_length = static_cast<int32_t>(std::strlen(symbols[i]));
        tapeRecords[i].value_count = static_cast<int32_t>(tapeValues.size());
        tapeRecords[i].values = tapeValues.data();
        qtpRecords[i].struct_size = sizeof(dxfg_v4_qtp_record_t);
        qtpRecords[i].record = tapeRecords[i].record;
        qtpRecords[i].symbol = symbols[i];
        qtpRecords[i].symbol_length = tapeRecords[i].symbol_length;
        qtpRecords[i].value_count = static_cast<int32_t>(qtpValues.size());
        qtpRecords[i].values = qtpValues.data();
    }

    int32_t tapeErrors[2] = {-1, -1};
    int32_t qtpErrors[2] = {-1, -1};
    int32_t tapeFailed = -1;
    int32_t qtpFailed = -1;

    CHECK(dxfg_v4_tape_writer_write_batch(tape, tapeRecords, 2, tapeErrors, &tapeFailed) == DXFG_EXECUTE_FAIL);
    CHECK(dxfg_v4_qtp_writer_write_batch(qtp, qtpRecords, 2, qtpErrors, &qtpFailed) == DXFG_EXECUTE_FAIL);
    CHECK(tapeFailed == 1);
    CHECK(qtpFailed == 1);
    CHECK(tapeErrors[0] == qtpErrors[0]);
    CHECK(tapeErrors[1] == qtpErrors[1]);
    checkSameError(tape, qtp, DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);

    // close discards an open record; release.
    CHECK(dxfg_v4_tape_writer_begin_record(tape, quote, "SPY", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_begin_record(qtp, quote, "SPY", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_tape_writer_close(tape) == DXFG_V4_TAPE_RECORD_DISCARDED);
    CHECK(dxfg_v4_qtp_writer_close(qtp) == DXFG_V4_QTP_RECORD_DISCARDED);
    CHECK(dxfg_v4_tape_writer_release(tape) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_qtp_writer_release(qtp) == DXFG_EXECUTE_SUCCESSFULLY);

    const std::string written = tapeBytes(tapeFile);

    CHECK_FALSE(written.empty());
    CHECK(written == tapeBytes(qtpFile));
}

} // namespace test
} // namespace dxfg
