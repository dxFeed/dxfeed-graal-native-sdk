// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// A batch call (dxfg_v4_qtp_writer_write_batch()) writes the same bytes as the calls of each record followed by
// dxfg_v4_qtp_writer_end_batch(): the tapes of the spec written by batches are the golden tapes of QD, and the
// option records of TapeBench give the same file written record by record, by batches and by both mixed, for the
// batches of 1, 7 and 8000 records, binary and text, in each time mode, and csv. It needs no isolate.

#include "GoldenSpec.hpp"
#include "TapeFiles.hpp"

#include <TapeBench/OptionsGenerator.hpp>
#include <doctest.h>
#include <dxfg_v4_qtp_writer.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#ifndef TAPE_GOLDEN_DIR
#    define TAPE_GOLDEN_DIR ""
#endif

using namespace dxfg::test;
using namespace dxfg::tape_bench;

namespace {

constexpr int32_t RECORDS = 24000;
constexpr int32_t SYMBOLS = 5000;
constexpr uint64_t SEED = 21;
constexpr int32_t TICK_MILLIS = 1;
constexpr int32_t PER_TICK = 7;

// The options of a tape: binary and text, in each time mode (text has time=field by default), and csv.
const char *const OPTIONS[] = {"time=message",
                               "time=none",
                               "time=field",
                               "time=long",
                               "time=text",
                               "format=text,time=message",
                               "format=text,time=none",
                               "format=text",
                               "format=text,time=long",
                               "format=text,time=text",
                               "format=csv"};

const int32_t BATCHES[] = {1, 7, 8000};

struct WriterDeleter {
    void operator()(dxfg_v4_qtp_writer_t *writer) const {
        dxfg_v4_qtp_writer_release(writer);
    }
};

using Writer = std::unique_ptr<dxfg_v4_qtp_writer_t, WriterDeleter>;

Writer openWriter(const std::string &file, const std::string &options) {
    dxfg_v4_qtp_writer_t *raw = nullptr;
    char error[512] = {};
    const std::string address = "tape:" + file + "[" + options + "]";

    std::remove(file.c_str());

    const int32_t rc = dxfg_v4_qtp_writer_open(address.c_str(), error, sizeof(error), &raw);

    CHECK_MESSAGE(rc == 0, address, ": ", error);

    return Writer(raw);
}

std::string errorOf(dxfg_v4_qtp_writer_t *writer) {
    char message[512] = {};
    int32_t code = 0;

    dxfg_v4_qtp_writer_get_error(writer, message, sizeof(message), &code);

    return std::to_string(code) + ": " + message;
}

// The option record that gen made last, by the calls of a record.
bool writeRecord(dxfg_v4_qtp_writer_t *writer, const OptionsGenerator &gen, int32_t shift) {
    const auto &kind = gen.kinds[static_cast<size_t>(gen.kind)];
    const std::string &symbol = gen.symbols[static_cast<size_t>(gen.symbol)];

    if (dxfg_v4_qtp_writer_begin_record(writer, kind.record, symbol.data(), static_cast<int32_t>(symbol.size()),
                                         gen.flags, gen.timeMillis) != 0) {
        return false;
    }

    for (int32_t f = 0; f < kind.fieldCount; f++) {
        const int32_t type = kind.types[static_cast<size_t>(f)];
        const int64_t value = gen.values[static_cast<size_t>(f)];
        const int32_t field = f + shift;
        int32_t rc = 0;

        if (type == UTF_CHAR_ARRAY) {
            if (value >= 0) {
                const char *string = OptionsGenerator::string(value);

                rc = dxfg_v4_qtp_writer_set_string(writer, field, string, static_cast<int32_t>(std::strlen(string)));
            }
        } else if (isLong(type)) {
            rc = dxfg_v4_qtp_writer_set_long(writer, field, value);
        } else {
            rc = dxfg_v4_qtp_writer_set_int(writer, field, static_cast<int32_t>(value));
        }

        if (rc != 0) {
            return false;
        }
    }

    return dxfg_v4_qtp_writer_end_record(writer) == 0;
}

// The records of a batch call: the values of each are kept until the call.
class Batch {
    std::vector<dxfg_v4_qtp_record_t> records_{};
    std::vector<std::vector<dxfg_v4_qtp_value_t>> values_{};

  public:
    // The option record that gen made last; EventTime and EventSequence (shift 2) stay 0, so they take its time.
    void add(const OptionsGenerator &gen, int32_t shift) {
        const auto &kind = gen.kinds[static_cast<size_t>(gen.kind)];
        const std::string &symbol = gen.symbols[static_cast<size_t>(gen.symbol)];
        std::vector<dxfg_v4_qtp_value_t> values(static_cast<size_t>(kind.fieldCount + shift),
                                                 dxfg_v4_qtp_value_t{0, nullptr});

        for (int32_t f = 0; f < kind.fieldCount; f++) {
            const int32_t type = kind.types[static_cast<size_t>(f)];
            const int64_t value = gen.values[static_cast<size_t>(f)];
            auto &slot = values[static_cast<size_t>(f + shift)];

            if (type != UTF_CHAR_ARRAY) {
                slot.value = isLong(type) ? value : static_cast<int32_t>(value);
            } else if (value >= 0) {
                slot.string = OptionsGenerator::string(value);
                slot.value = static_cast<int64_t>(std::strlen(slot.string));
            }
        }

        dxfg_v4_qtp_record_t record{};

        record.struct_size = sizeof(dxfg_v4_qtp_record_t);
        record.record = kind.record;
        record.symbol = symbol.data();
        record.symbol_length = static_cast<int32_t>(symbol.size());
        record.event_flags = gen.flags;
        record.time_millis = gen.timeMillis;
        record.value_count = static_cast<int32_t>(values.size());
        records_.push_back(record);
        values_.push_back(std::move(values));
    }

    bool write(dxfg_v4_qtp_writer_t *writer) {
        for (size_t i = 0; i < records_.size(); i++) {
            records_[i].values = values_[i].data();
        }

        std::vector<int32_t> errors(records_.size(), -1);
        int32_t failed = -1;
        const int32_t rc =
            dxfg_v4_qtp_writer_write_batch(writer, records_.empty() ? nullptr : records_.data(),
                                            static_cast<int32_t>(records_.size()), errors.data(), &failed);


        records_.clear();
        values_.clear();

        return rc == 0 && failed == 0;
    }
};

enum class Mode { RECORD, BATCH, MIXED };

// Writes the option records into the file, a batch ended after each batchSize records and after the last one:
// - RECORD: by the calls of a record and dxfg_v4_qtp_writer_end_batch();
// - BATCH: by a batch call for each batch;
// - MIXED: the even batches as RECORD, the odd ones by the calls of their first record and a batch call with the
//   others (the record ended before the call belongs to its batch).
bool writeOptions(const std::string &file, const std::string &options, int32_t batchSize, Mode mode) {
    Writer writer = openWriter(file, options);

    if (!writer) {
        return false;
    }

    // time=field (the default of text and csv) has the virtual fields EventTime and EventSequence before those of the
    // scheme.
    const bool text =
        options.find("format=text") != std::string::npos || options.find("format=csv") != std::string::npos;
    const int32_t shift =
        options.find("time=field") != std::string::npos || (text && options.find("time=") == std::string::npos) ? 2
                                                                                                                 : 0;
    auto gen = std::make_unique<OptionsGenerator>(SEED, SYMBOLS);
    Batch batch{};

    REQUIRE_MESSAGE(gen->error.empty(), gen->error);

    for (int32_t i = 0; i < RECORDS; i++) {
        gen->next(i, TICK_MILLIS, PER_TICK);

        const int32_t number = i / batchSize;
        const bool first = i % batchSize == 0;
        const bool last = (i + 1) % batchSize == 0 || i + 1 == RECORDS;
        const bool byBatch = mode == Mode::BATCH || (mode == Mode::MIXED && number % 2 == 1 && !first);

        if (byBatch) {
            batch.add(*gen, shift);
        } else if (!writeRecord(writer.get(), *gen, shift)) {
            FAIL_CHECK("record ", i, ": ", errorOf(writer.get()));
            return false;
        }

        if (!last) {
            continue;
        }

        const bool ended = mode == Mode::RECORD || (mode == Mode::MIXED && number % 2 == 0)
                               ? dxfg_v4_qtp_writer_end_batch(writer.get()) == 0
                               : batch.write(writer.get());

        if (!ended) {
            FAIL_CHECK("batch ", number, ": ", errorOf(writer.get()));
            return false;
        }
    }

    const int32_t closed = dxfg_v4_qtp_writer_close(writer.get());

    CHECK_MESSAGE(closed == 0, "close: ", errorOf(writer.get()));

    return closed == 0;
}

// The offset of the first byte that differs, or the size of the shorter one.
size_t firstDifference(const std::string &a, const std::string &b) {
    size_t i = 0;

    while (i < a.size() && i < b.size() && a[i] == b[i]) {
        i++;
    }

    return i;
}

} // namespace

TEST_CASE("Option records give the same file written by records, by batches and mixed") {
    for (const char *options : OPTIONS) {
        for (const int32_t batchSize : BATCHES) {
            CAPTURE(options);
            CAPTURE(batchSize);

            const std::string base = "TapeWriterBatchTest-" + std::to_string(batchSize);
            const std::string byRecords = base + "-record.qds";
            std::string expected;

            REQUIRE(writeOptions(byRecords, options, batchSize, Mode::RECORD));
            REQUIRE(readFile(byRecords, expected));
            CHECK(expected.size() > static_cast<size_t>(RECORDS));

            const bool timeFile = std::string(options).find("time=long") != std::string::npos ||
                                  std::string(options).find("time=text") != std::string::npos;
            const std::string recordsTime = base + "-record.time";
            std::string expectedTime;

            if (timeFile) {
                REQUIRE(readFile(recordsTime, expectedTime));
                CHECK(!expectedTime.empty());
            }

            for (const Mode mode : {Mode::BATCH, Mode::MIXED}) {
                const std::string file = base + (mode == Mode::BATCH ? "-batch.qds" : "-mixed.qds");
                std::string actual;

                CAPTURE(file);
                REQUIRE(writeOptions(file, options, batchSize, mode));
                REQUIRE(readFile(file, actual));
                CHECK_MESSAGE(actual == expected, "The tape differs at the byte ", firstDifference(actual, expected),
                              " (", actual.size(), " bytes, written by records ", expected.size(), ")");
                std::remove(file.c_str());

                // time=long and time=text: the time files are the same too.
                if (timeFile) {
                    const std::string timePath = file.substr(0, file.size() - 4) + ".time";
                    std::string actualTime;

                    REQUIRE(readFile(timePath, actualTime));
                    CHECK(actualTime == expectedTime);
                    std::remove(timePath.c_str());
                }
            }

            std::remove(byRecords.c_str());
            std::remove(recordsTime.c_str());
        }
    }
}

TEST_CASE("The tapes of the spec written by batch calls are the golden tapes of QD") {
    const std::string goldenDir = TAPE_GOLDEN_DIR;

    REQUIRE_MESSAGE(!goldenDir.empty(), "TAPE_GOLDEN_DIR is not set");

    std::string specText;

    REQUIRE_MESSAGE(readFile(TAPE_GOLDEN_SPEC, specText), "Cannot read ", TAPE_GOLDEN_SPEC);

    // The golden tapes and the time zone are checked by the test of the calls of a record.
    const char *zone = std::getenv("TZ");

    REQUIRE_MESSAGE((zone != nullptr && std::string(zone) == "XXX3:30"), "TZ must be XXX3:30 (CTest sets it)");

    Spec spec{};
    std::string error;

    REQUIRE_MESSAGE(parseSpec(specText, spec, error), error);
    REQUIRE(!spec.tapes.empty());

    int same = 0;

    for (const auto &tape : spec.tapes) {
        CAPTURE(tape.name);

        const std::string directory = "TapeWriterBatchTest-" + tape.name;

        REQUIRE(recreateDirectory(directory));

        const auto result = writeSpecTape(spec, tape, directory + "/" + tape.file, true);

        CHECK_MESSAGE(result.ok, result.error);

        if (!result.ok) {
            continue;
        }

        const std::string difference = compareTapeFiles(directory, goldenDir + "/" + tape.name, tapeCompression(tape));

        CHECK_MESSAGE(difference.empty(), difference);

        if (difference.empty()) {
            removeDirectory(directory);
            same++;
        }
    }

    MESSAGE("Written by batch calls and equal to the golden tapes: ", same, " of ", spec.tapes.size(), " tapes");
}
