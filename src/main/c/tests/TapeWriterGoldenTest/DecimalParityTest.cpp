// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The double conversion of the tape writer (src/main/cpp/tape/decimal.cpp, dxfg_v4_tape_writer_set_double()) is bit
// for bit that of QD: WideDecimal.composeWide(double) and Decimal.compose(double) of QD 3.359, on the table that the
// Maven build writes with the QD of the build next to the golden tapes (src/build/GenerateTapeGolden.java): edge values
// and a few hundred thousand random doubles and prices, each as its raw bits. The conversion is checked twice: compiled
// into this test, and in the library as it ships, through dxfg_v4_tape_writer_set_double(), since the flags of the two
// builds differ and a fused multiply-add in one of them would change the bits. The test also recomputes the hashes of
// the conversions by QD of 13 million prices (decimal-sweeps.txt: every cent to $100000.00 and sub-cent steps).

#include "GoldenSpec.hpp"

#include <decimal.hpp>
#include <doctest.h>
#include <dxfg_api.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifndef TAPE_GOLDEN_DIR
#    define TAPE_GOLDEN_DIR ""
#endif

using namespace dxfg::test;

namespace {

// The fewest rows that a table of the generator has (its random doubles and prices alone are 450000): fewer means a
// broken table, not a pass.
constexpr std::size_t MIN_ROWS = 460000;

// The doubles that the hashes of decimal-sweeps.txt cover: every cent to $100000.00 and three sweeps of a million
// sub-cent steps.
constexpr int64_t SWEPT_DOUBLES = 13000000;

constexpr uint64_t FNV_OFFSET = 0xcbf29ce484222325;
constexpr uint64_t FNV_PRIME = 0x100000001b3;

// The bits of edge values that the table must have: +0.0, -0.0, NaN, the infinities, the smallest subnormal and the
// largest double.
constexpr uint64_t REQUIRED_BITS[] = {0x0000000000000000, 0x8000000000000000, 0x7ff8000000000000, 0x7ff0000000000000,
                                      0xfff0000000000000, 0x0000000000000001, 0x7fefffffffffffff};

// The doubles of a pair of tapes in the check of the library.
constexpr std::size_t CHUNK = 8192;

struct Row {
    uint64_t bits;
    int64_t wide;
    int32_t decimal;
};

double fromBits(uint64_t bits) {
    double value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// The rows of the table; fails the test case when there is no table or a line is malformed.
std::vector<Row> readTable() {
    const std::string goldenDir = TAPE_GOLDEN_DIR;

    REQUIRE_MESSAGE(!goldenDir.empty(), "TAPE_GOLDEN_DIR is not set");

    std::string table;

    // No table is a failure, not a skip: the comparison is the proof that the conversion is that of QD.
    REQUIRE_MESSAGE(readFile(goldenDir + "/decimal-parity.txt", table), "No decimal-parity.txt in ", goldenDir,
                    ": run the Maven build first (it writes it with QD)");

    std::istringstream lines(table);
    std::string line;
    std::vector<Row> rows;
    int64_t lineNumber = 0;

    while (std::getline(lines, line)) {
        lineNumber++;

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (line.empty() || line[0] == '#') {
            continue;
        }

        // <the bits of the double> <WideDecimal.composeWide> <Decimal.compose>, in hex.
        char *end = nullptr;
        const uint64_t bits = std::strtoull(line.c_str(), &end, 16);
        const char *next = end;
        const auto wide = static_cast<int64_t>(std::strtoull(next, &end, 16));
        const bool wideRead = end != next;
        next = end;
        const auto decimal = static_cast<int32_t>(static_cast<uint32_t>(std::strtoul(next, &end, 16)));

        REQUIRE_MESSAGE((wideRead && end != next && *end == '\0'), "Malformed line ", lineNumber, ": ", line);
        rows.push_back({bits, wide, decimal});
    }

    REQUIRE_MESSAGE(rows.size() >= MIN_ROWS, "The table has ", rows.size(), " rows, fewer than ", MIN_ROWS);

    std::set<uint64_t> bits;

    for (const Row &row : rows) {
        bits.insert(row.bits);
    }

    for (const uint64_t required : REQUIRED_BITS) {
        char text[64];
        std::snprintf(text, sizeof(text), "%016" PRIx64, required);
        CHECK_MESSAGE(bits.count(required) == 1, "The table has no double with the bits ", text);
    }

    return rows;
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

// Writes a binary tape of Quote records, one for each of the rows from `begin` to `end`, whose AskPrice and then
// BidPrice (out of the order of the record: both paths of the writer) are the double of the row, set as a double or as
// the raw WideDecimal of QD from the table, and returns the bytes of the tape.
std::string writeRows(const std::vector<Row> &rows, std::size_t begin, std::size_t end, bool asDouble) {
    const char *file = asDouble ? "decimal-parity-double.qds" : "decimal-parity-raw.qds";
    const std::string address = std::string(file) + "[time=none]";
    const int32_t quote = findRecord("Quote");
    char error[512] = "";
    dxfg_v4_tape_writer_t *writer = nullptr;

    REQUIRE_MESSAGE(dxfg_v4_tape_writer_open(address.c_str(), error, sizeof(error), &writer) ==
                        DXFG_EXECUTE_SUCCESSFULLY,
                    error);

    int32_t bidPrice = -1;
    int32_t askPrice = -1;

    REQUIRE(dxfg_v4_tape_writer_find_field(writer, quote, "BidPrice", &bidPrice) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_tape_writer_find_field(writer, quote, "AskPrice", &askPrice) == DXFG_EXECUTE_SUCCESSFULLY);

    bool ok = true;

    for (std::size_t i = begin; i < end && ok; i++) {
        const Row &row = rows[i];

        ok = dxfg_v4_tape_writer_begin_record(writer, quote, "A", 1, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY;

        for (const int32_t field : {askPrice, bidPrice}) {
            ok = ok && (asDouble ? dxfg_v4_tape_writer_set_double(writer, field, fromBits(row.bits))
                                 : dxfg_v4_tape_writer_set_wide_decimal(writer, field, row.wide)) ==
                           DXFG_EXECUTE_SUCCESSFULLY;
        }

        ok = ok && dxfg_v4_tape_writer_end_record(writer) == DXFG_EXECUTE_SUCCESSFULLY;
    }

    CHECK(ok);
    CHECK(dxfg_v4_tape_writer_close(writer) == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_tape_writer_release(writer);

    std::string bytes;

    REQUIRE(readFile(file, bytes));

    return bytes;
}

bool sameTapes(const std::vector<Row> &rows, std::size_t begin, std::size_t end) {
    return writeRows(rows, begin, end, true) == writeRows(rows, begin, end, false);
}

} // namespace

TEST_CASE("The doubles convert to WideDecimal and Decimal bit for bit as QD converts them") {
    const std::vector<Row> rows = readTable();
    int64_t wideMismatches = 0;
    int64_t decimalMismatches = 0;

    for (const Row &row : rows) {
        const double value = fromBits(row.bits);
        const int64_t actualWide = dxfg::tape::decimal::composeWide(value);
        const int32_t actualDecimal = dxfg::tape::decimal::composeDecimal(value);

        if (actualWide != row.wide && wideMismatches++ < 10) {
            char text[200];
            std::snprintf(text, sizeof(text), "composeWide(%.17g, bits %016" PRIx64 "): %016" PRIx64 ", QD %016" PRIx64,
                          value, row.bits, static_cast<uint64_t>(actualWide), static_cast<uint64_t>(row.wide));
            FAIL_CHECK(text);
        }

        if (actualDecimal != row.decimal && decimalMismatches++ < 10) {
            char text[200];
            std::snprintf(text, sizeof(text), "compose(%.17g, bits %016" PRIx64 "): %08" PRIx32 ", QD %08" PRIx32,
                          value, row.bits, static_cast<uint32_t>(actualDecimal), static_cast<uint32_t>(row.decimal));
            FAIL_CHECK(text);
        }
    }

    MESSAGE("Compared with QD: ", rows.size(), " doubles, ", wideMismatches, " WideDecimal and ", decimalMismatches,
            " Decimal mismatches");
    CHECK(wideMismatches == 0);
    CHECK(decimalMismatches == 0);
}

// decimal-sweeps.txt: a line per block of the doubles n / divisor, with the hashes of their conversions by QD.
TEST_CASE("Every cent to $100000.00 and the sub-cent sweeps convert bit for bit as QD converts them") {
    const std::string goldenDir = TAPE_GOLDEN_DIR;

    REQUIRE_MESSAGE(!goldenDir.empty(), "TAPE_GOLDEN_DIR is not set");

    std::string table;

    REQUIRE_MESSAGE(readFile(goldenDir + "/decimal-sweeps.txt", table), "No decimal-sweeps.txt in ", goldenDir,
                    ": run the Maven build first (it writes it with QD)");

    std::istringstream lines(table);
    std::string line;
    int64_t lineNumber = 0;
    int64_t swept = 0;
    int64_t mismatches = 0;

    while (std::getline(lines, line)) {
        lineNumber++;

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (line.empty() || line[0] == '#') {
            continue;
        }

        // <divisor> <first n> <last n> <hash of WideDecimal.composeWide> <hash of Decimal.compose>: decimal, then hex.
        std::istringstream fields(line);
        int64_t divisor = 0;
        int64_t first = 0;
        int64_t last = 0;
        std::string wideText;
        std::string decimalText;

        fields >> divisor >> first >> last >> wideText >> decimalText;
        REQUIRE_MESSAGE((fields && divisor > 0 && first > 0 && last >= first && wideText.size() == 16 &&
                         decimalText.size() == 16),
                        "Malformed line ", lineNumber, ": ", line);

        const uint64_t wideExpected = std::strtoull(wideText.c_str(), nullptr, 16);
        const uint64_t decimalExpected = std::strtoull(decimalText.c_str(), nullptr, 16);
        uint64_t wideHash = FNV_OFFSET;
        uint64_t decimalHash = FNV_OFFSET;

        for (int64_t n = first; n <= last; n++) {
            // (double) n / divisor of Java: both are exact doubles, and the division rounds once.
            const double value = static_cast<double>(n) / static_cast<double>(divisor);

            wideHash = (wideHash ^ static_cast<uint64_t>(dxfg::tape::decimal::composeWide(value))) * FNV_PRIME;
            decimalHash =
                (decimalHash ^ static_cast<uint32_t>(dxfg::tape::decimal::composeDecimal(value))) * FNV_PRIME;
        }

        swept += last - first + 1;

        if ((wideHash != wideExpected || decimalHash != decimalExpected) && mismatches++ < 10) {
            std::ostringstream text;

            text << "The conversions of n / " << divisor << " for n from " << first << " to " << last
                 << " differ from QD:" << (wideHash != wideExpected ? " WideDecimal" : "")
                 << (decimalHash != decimalExpected ? " Decimal" : "");
            FAIL_CHECK(text.str());
        }
    }

    MESSAGE("Compared with the hashes of QD: ", swept, " doubles, ", mismatches, " blocks differ");
    CHECK(swept == SWEPT_DOUBLES);
    CHECK(mismatches == 0);
}

// The scheme of the SDK has no DECIMAL field (every decimal is WIDE_DECIMAL), so only the WideDecimal conversion is
// reachable through the library; TapeWriterTest checks that the scheme has none.
TEST_CASE("The library sets a double as the WideDecimal of QD bit for bit") {
    const std::vector<Row> rows = readTable();
    int64_t mismatches = 0;

    for (std::size_t begin = 0; begin < rows.size(); begin += CHUNK) {
        const std::size_t end = begin + CHUNK < rows.size() ? begin + CHUNK : rows.size();

        if (sameTapes(rows, begin, end)) {
            continue;
        }

        // A tape of each double of the chunk finds the ones that differ.
        const int64_t before = mismatches;

        for (std::size_t i = begin; i < end && mismatches < 10; i++) {
            if (!sameTapes(rows, i, i + 1)) {
                mismatches++;

                char text[200];
                std::snprintf(text, sizeof(text), "dxfg_v4_tape_writer_set_double(%.17g, bits %016" PRIx64
                              ") differs from the WideDecimal of QD %016" PRIx64,
                              fromBits(rows[i].bits), rows[i].bits, static_cast<uint64_t>(rows[i].wide));
                FAIL_CHECK(text);
            }
        }

        if (mismatches == before) {
            mismatches++;

            char text[200];
            std::snprintf(text, sizeof(text),
                          "The tapes of the doubles %zu to %zu differ, but the tape of each does not", begin, end);
            FAIL_CHECK(text);
        }

        if (mismatches >= 10) {
            break;
        }
    }

    MESSAGE("Compared the library with QD: ", rows.size(), " doubles, ", mismatches, " WideDecimal mismatches");
    CHECK(mismatches == 0);
}
