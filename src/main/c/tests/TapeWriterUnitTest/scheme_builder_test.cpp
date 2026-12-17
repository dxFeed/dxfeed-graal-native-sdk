// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The scheme built at run time (scheme_builder.hpp): the default scheme rebuilt from its names and serial types gives
// the generated tables field by field and a writer of it writes the same bytes; the derivation of the QD indices and of
// the event fields; the checks of QD; and the copy that a writer keeps. The C functions are tested on the library by
// TapeWriterTest.

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "qd_constants.hpp"
#include "scheme.hpp"
#include "scheme_builder.hpp"
#include "writer.hpp"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace dxfg::tape::test {

namespace {

using Bytes = std::vector<unsigned char>;

// A scheme released at the end of the scope.
struct Built {
    SchemeBuilder *builder = SchemeBuilder::create();

    Built() {
        REQUIRE(builder != nullptr);
    }

    Built(const Built &) = delete;
    Built &operator=(const Built &) = delete;

    ~Built() {
        SchemeBuilder::release(builder);
    }

    SchemeBuilder *operator->() const {
        return builder;
    }

    // Adds a record with the id given or, by default, with its number.
    int32_t record(const char *name, bool hasTime, int32_t qdId = -1) {
        Error error;
        int32_t number = -1;
        REQUIRE_MESSAGE(builder->addRecord(name, qdId < 0 ? builder->recordCount() : qdId, hasTime, number, error),
                        error.message);
        return number;
    }

    void field(int32_t record, const char *name, int32_t serialType) {
        Error error;
        REQUIRE_MESSAGE(builder->addField(record, name, serialType, error), error.message);
    }
};

// A frozen scheme freed at the end of the scope.
struct Frozen {
    FrozenScheme scheme;

    explicit Frozen(const SchemeBuilder &builder) {
        Error error;
        REQUIRE_MESSAGE(builder.freeze(scheme, error), error.message);
    }

    Frozen(const Frozen &) = delete;
    Frozen &operator=(const Frozen &) = delete;

    ~Frozen() {
        std::free(scheme.block);
    }
};

// Adds the records of a table of scheme.hpp as a caller adds them from a DataRecord: the names, the time and the
// serial types only, with the VOID int fields that the table leaves out (where its QD indices skip one, and after each
// 64-bit field).
void addTable(Built &built, const scheme::Record *records) {
    for (int32_t r = 0; r < scheme::RECORD_COUNT; r++) {
        const int32_t number = built.record(records[r].name, records[r].hasTime, records[r].qdId);
        REQUIRE(number == r);
        int32_t intIndex = 0;

        for (int32_t f = 0; f < records[r].fieldCount; f++) {
            const scheme::Field &field = records[r].fields[f];

            if (!field.isObject) {
                for (; intIndex < field.qdIndex; intIndex++) {
                    built.field(number, "$Void", qd::VOID);
                }

                intIndex++;
            }

            built.field(number, field.name, field.serialType);

            if (qd::isLongType(field.serialType)) {
                built.field(number, "$VoidTail", qd::VOID);
                intIndex++;
            }
        }
    }
}

void checkSameTable(const FrozenScheme &frozen, const scheme::Record *records) {
    REQUIRE(frozen.recordCount == scheme::RECORD_COUNT);

    for (int32_t r = 0; r < scheme::RECORD_COUNT; r++) {
        const scheme::Record &built = frozen.records[r];
        const scheme::Record &generated = records[r];
        INFO(std::string(generated.name));
        CHECK(std::strcmp(built.name, generated.name) == 0);
        CHECK(built.qdId == generated.qdId);
        CHECK(built.hasTime == generated.hasTime);
        CHECK(built.eventFieldCount == generated.eventFieldCount);
        // A record built at run time is never conflatable, whatever the generated one is.
        CHECK_FALSE(built.conflatable);
        REQUIRE(built.fieldCount == generated.fieldCount);

        for (int32_t f = 0; f < generated.fieldCount; f++) {
            INFO(std::string(generated.fields[f].name));
            CHECK(std::strcmp(built.fields[f].name, generated.fields[f].name) == 0);
            CHECK(built.fields[f].serialType == generated.fields[f].serialType);
            CHECK(built.fields[f].qdIndex == generated.fields[f].qdIndex);
            CHECK(built.fields[f].isObject == generated.fields[f].isObject);
        }
    }
}

std::string addError(SchemeBuilder &builder, int32_t record, const char *name, int32_t serialType) {
    Error error;
    CHECK_FALSE(builder.addField(record, name, serialType, error));
    CHECK(error.code == DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);
    return error.message;
}

struct TestDirectory {
    std::filesystem::path path;

    TestDirectory() {
        path = std::filesystem::temp_directory_path() /
               ("dxfg-scheme-builder-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
        std::filesystem::create_directories(path);
    }

    ~TestDirectory() {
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

std::int64_t fixedClock() {
    return 1796040000000LL;
}

// Writes a record of each record of the writer with every field set by its type, and closes the writer.
void writeEveryRecord(Writer *writer, bool binary) {
    int32_t recordCount = 0;
    REQUIRE(writer->getRecordCount(&recordCount) == DXFG_EXECUTE_SUCCESSFULLY);
    int64_t time = 1796040000000LL;

    for (int32_t record = 0; record < recordCount; record++) {
        int32_t fieldCount = 0;
        REQUIRE(writer->getFieldCount(record, &fieldCount) == DXFG_EXECUTE_SUCCESSFULLY);
        bool bytes = false;

        for (int32_t field = 0; field < fieldCount; field++) {
            int32_t type = 0;
            REQUIRE(writer->fieldSerialType(record, field, &type) == DXFG_EXECUTE_SUCCESSFULLY);
            bytes = bytes || type == qd::SERIAL_OBJECT;
        }

        if (bytes && !binary) {
            continue; // the text format does not write SERIAL_OBJECT
        }

        REQUIRE(writer->beginRecord(record, "SYM", 3, 0, time += 1000) == DXFG_EXECUTE_SUCCESSFULLY);

        for (int32_t field = 0; field < fieldCount; field++) {
            int32_t type = 0;
            REQUIRE(writer->fieldSerialType(record, field, &type) == DXFG_EXECUTE_SUCCESSFULLY);
            int32_t result;

            if (type == qd::UTF_CHAR_ARRAY) {
                result = writer->setString(field, "text", 4);
            } else if (type == qd::SERIAL_OBJECT) {
                const unsigned char object[] = {0xAC, 0xED, 0x00, 0x05};
                result = writer->setBytes(field, object, 4);
            } else if (qd::isLongType(type)) {
                result = writer->setLong(field, 1000000LL + field);
            } else if (type == qd::UTF_CHAR) {
                result = writer->setInt(field, 'A' + field % 26);
            } else if (field < 2 && (type == qd::TIME_SECONDS || type == qd::SEQUENCE)) {
                continue; // the virtual time fields of time=field come from the time of the record
            } else {
                result = writer->setInt(field, 100 + field);
            }

            REQUIRE(result == DXFG_EXECUTE_SUCCESSFULLY);
        }

        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);

        if (record % 7 == 6) {
            REQUIRE(writer->endBatch() == DXFG_EXECUTE_SUCCESSFULLY);
        }
    }

    REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
}

Bytes writeTape(const std::string &address, const SchemeBuilder *scheme, bool binary) {
    WriterConfig config;
    config.clock = &fixedClock;
    Error error;
    Writer *writer = Writer::open(address.c_str(), error, &config, scheme);
    REQUIRE_MESSAGE(writer != nullptr, error.message);
    writeEveryRecord(writer, binary);
    Writer::release(writer);
    const auto bracket = address.find('[');
    return fileBytes(address.substr(0, bracket));
}

} // namespace

TEST_CASE("The default scheme rebuilt from its names and serial types gives the generated tables") {
    Built seconds;
    addTable(seconds, scheme::RECORDS);
    const Frozen frozenSeconds(*seconds.builder);
    checkSameTable(frozenSeconds.scheme, scheme::RECORDS);

    // dxscheme.bat=millis: the Bid and Ask times as TIME_MILLIS, two int fields each.
    Built millis;
    addTable(millis, scheme::RECORDS_BAT_MILLIS);
    const Frozen frozenMillis(*millis.builder);
    checkSameTable(frozenMillis.scheme, scheme::RECORDS_BAT_MILLIS);
}

TEST_CASE("A writer of the rebuilt default scheme writes the bytes of a writer of the default scheme") {
    const TestDirectory directory;
    Built rebuilt;
    addTable(rebuilt, scheme::RECORDS);

    SUBCASE("binary, time=message") {
        const Bytes expected = writeTape(directory.file("default.qds"), nullptr, true);
        const Bytes actual = writeTape(directory.file("runtime.qds"), rebuilt.builder, true);
        CHECK(expected.size() > 1000);
        CHECK(expected == actual);
    }

    SUBCASE("binary, time=field") {
        const Bytes expected = writeTape(directory.file("default.qds") + "[time=field]", nullptr, true);
        const Bytes actual = writeTape(directory.file("runtime.qds") + "[time=field]", rebuilt.builder, true);
        CHECK(expected == actual);
    }

    SUBCASE("text") {
        const Bytes expected = writeTape(directory.file("default.txt") + "[format=text]", nullptr, false);
        const Bytes actual = writeTape(directory.file("runtime.txt") + "[format=text]", rebuilt.builder, false);
        CHECK(expected.size() > 1000);
        CHECK(expected == actual);
    }
}

TEST_CASE("The builder derives the QD indices, the object fields and the event fields as QD does") {
    Built built;
    const int32_t plain = built.record("Plain", false);
    built.field(plain, "EventA", qd::LONG);
    built.field(plain, "EventA$VoidTail", qd::VOID);
    built.field(plain, "EventB", qd::COMPACT_INT);
    built.field(plain, "Price", qd::WIDE_DECIMAL);
    built.field(plain, "Price$VoidTail", qd::VOID);
    built.field(plain, "EventC", qd::DECIMAL);
    built.field(plain, "Text", qd::UTF_CHAR_ARRAY);
    built.field(plain, "Object", qd::SERIAL_OBJECT);
    // SchemeBuilder of dxFeed: a record with the second time field only has a VOID first one.
    const int32_t timed = built.record("Timed", true, 7);
    built.field(timed, "Timed.$VoidTimeField", qd::VOID);
    built.field(timed, "Sequence", qd::SEQUENCE);
    built.field(timed, "Size", qd::COMPACT_INT);
    const Frozen frozen(*built.builder);

    REQUIRE(frozen.scheme.recordCount == 2);
    const scheme::Record &record = frozen.scheme.records[0];
    CHECK(std::strcmp(record.name, "Plain") == 0);
    CHECK(record.qdId == 0);
    CHECK_FALSE(record.hasTime);
    CHECK(record.eventFieldCount == 2);
    REQUIRE(record.fieldCount == 6);
    const int32_t qdIndices[] = {0, 2, 3, 5, 0, 1};
    const bool objects[] = {false, false, false, false, true, true};

    for (int32_t i = 0; i < 6; i++) {
        INFO(std::string(record.fields[i].name));
        CHECK(record.fields[i].qdIndex == qdIndices[i]);
        CHECK(record.fields[i].isObject == objects[i]);
    }

    const scheme::Record &timedRecord = frozen.scheme.records[1];
    CHECK(timedRecord.qdId == 7); // a part of the records of QD keeps their ids
    CHECK(timedRecord.hasTime);
    CHECK(timedRecord.eventFieldCount == 0);
    REQUIRE(timedRecord.fieldCount == 2);
    CHECK(timedRecord.fields[0].qdIndex == 1);
    CHECK(timedRecord.fields[1].qdIndex == 2);
}

TEST_CASE("The builder checks what QD checks and what the writer cannot write") {
    Built built;
    Error error;
    int32_t number = -1;
    const int32_t record = built.record("Record", false);

    CHECK_FALSE(built->addRecord("Record", 1, false, number, error));
    CHECK(std::string(error.message).find("has the record Record already") != std::string::npos);
    CHECK_FALSE(built->addRecord("Other", 0, false, number, error));
    CHECK(std::string(error.message).find("has the id 0 of the record Record") != std::string::npos);
    CHECK_FALSE(built->addRecord("Other", -1, false, number, error));
    CHECK(std::string(error.message).find("is negative") != std::string::npos);
    CHECK_FALSE(built->addRecord(nullptr, 1, false, number, error));
    CHECK_FALSE(built->addRecord("", 1, false, number, error));
    CHECK_FALSE(built->addRecord("Caf\xC3\xA9", 1, false, number, error));
    CHECK(std::string(error.message).find("printable ASCII") != std::string::npos);
    CHECK_FALSE(built->addRecord(std::string(257, 'R').c_str(), 1, false, number, error));
    CHECK(number == -1);
    CHECK(built->recordCount() == 1);

    built.field(record, "Price", qd::DECIMAL);
    CHECK(addError(*built.builder, record, "Price", qd::COMPACT_INT).find("has the field Price already") !=
          std::string::npos);
    CHECK(addError(*built.builder, record, "EventSymbol", qd::COMPACT_INT).find("name of the symbol") !=
          std::string::npos);
    CHECK(addError(*built.builder, record, "Bool", 0x01).find("is not one that the writer writes: VOID (0)") !=
          std::string::npos);
    CHECK(addError(*built.builder, record, "Byte", 0x09).find("0x9") != std::string::npos);
    CHECK(addError(*built.builder, 1, "Other", qd::COMPACT_INT).find("no record 1") != std::string::npos);
    CHECK(addError(*built.builder, -1, "Other", qd::COMPACT_INT).find("no record -1") != std::string::npos);
    CHECK(addError(*built.builder, record, nullptr, qd::COMPACT_INT).find("must not be NULL") != std::string::npos);
    built.field(record, "Text", qd::UTF_CHAR_ARRAY);
    CHECK(addError(*built.builder, record, "Size", qd::COMPACT_INT).find("follows an object field") !=
          std::string::npos);
    CHECK(addError(*built.builder, record, "Void", qd::VOID).find("follows an object field") != std::string::npos);
    built.field(record, "Object", qd::SERIAL_OBJECT);

    // The failed calls changed nothing.
    const Frozen frozen(*built.builder);
    REQUIRE(frozen.scheme.recordCount == 1);
    CHECK(frozen.scheme.records[0].fieldCount == 3);
}

TEST_CASE("A scheme freezes only with records, each record with time with its time fields") {
    Error error;
    FrozenScheme frozen;

    {
        Built empty;
        CHECK_FALSE(empty->freeze(frozen, error));
        CHECK(std::string(error.message).find("no records") != std::string::npos);
    }

    {
        Built built;
        built.record("NoTime", true);
        CHECK_FALSE(built->freeze(frozen, error));
        CHECK(std::string(error.message).find("NoTime has time but no int field") != std::string::npos);
    }

    {
        Built built;
        const int32_t record = built.record("OneInt", true);
        built.field(record, "Time", qd::TIME_SECONDS);
        built.field(record, "Text", qd::UTF_CHAR_ARRAY);
        CHECK_FALSE(built->freeze(frozen, error));
        CHECK(std::string(error.message).find("OneInt has time but one int field") != std::string::npos);
    }

    {
        // A 64-bit field takes two int fields: the time of the record (TIME_MILLIS of BidTime with dxscheme.bat).
        Built built;
        const int32_t record = built.record("LongTime", true);
        built.field(record, "Time", qd::TIME_MILLIS);
        built.field(record, "Time$VoidTail", qd::VOID);
        const Frozen ok(*built.builder);
        CHECK(ok.scheme.records[0].hasTime);
        REQUIRE(ok.scheme.records[0].fieldCount == 1);
    }

    {
        // A 64-bit field takes the VOID field after it, which a caller gives as QD has it.
        Built built;
        const int32_t record = built.record("NoTail", false);
        built.field(record, "Price", qd::WIDE_DECIMAL);
        CHECK(addError(*built.builder, record, "Size", qd::COMPACT_INT).find("follows the 64-bit field Price") !=
              std::string::npos);
        CHECK(addError(*built.builder, record, "Text", qd::UTF_CHAR_ARRAY).find("without its VOID second half") !=
              std::string::npos);
        CHECK_FALSE(built->freeze(frozen, error));
        CHECK(std::string(error.message).find("The 64-bit field NoTail.Price has no VOID second half") !=
              std::string::npos);
    }

    CHECK(frozen.block == nullptr);
}

TEST_CASE("A writer keeps a copy of its scheme and numbers its records and fields") {
    const TestDirectory directory;
    auto *built = new Built();
    const int32_t timed = built->record("Timed", true);
    built->field(timed, "Time", qd::TIME_SECONDS);
    built->field(timed, "Sequence", qd::SEQUENCE);
    built->field(timed, "Price", qd::DECIMAL);
    const int32_t plain = built->record("Plain", false);
    built->field(plain, "Text", qd::UTF_CHAR_ARRAY);

    WriterConfig config;
    config.clock = &fixedClock;
    Error error;
    Writer *writer =
        Writer::open((directory.file("copy.txt") + "[format=text]").c_str(), error, &config, built->builder);
    REQUIRE_MESSAGE(writer != nullptr, error.message);

    // Changed and released after the open: the writer keeps what it copied.
    built->record("Later", false);
    built->field(plain, "More", qd::UTF_CHAR_ARRAY);
    delete built;

    int32_t count = 0;
    REQUIRE(writer->getRecordCount(&count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 2);
    int32_t record = -1;
    REQUIRE(writer->findRecord("Plain", &record) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(record == 1);
    CHECK(writer->findRecord("Later", &record) == DXFG_EXECUTE_FAIL);
    CHECK(writer->findRecord("Quote", &record) == DXFG_EXECUTE_FAIL);
    CHECK(std::string(writer->error().message).find("no record Quote") != std::string::npos);
    const char *name = nullptr;
    REQUIRE(writer->getRecordName(0, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "Timed");
    CHECK(writer->getRecordName(2, &name) == DXFG_EXECUTE_FAIL);

    // The text format has time=field: EventTime and EventSequence come first.
    REQUIRE(writer->getFieldCount(1, &count) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(count == 3);
    REQUIRE(writer->getFieldName(1, 0, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "EventTime");
    REQUIRE(writer->getFieldName(1, 1, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "EventSequence");
    REQUIRE(writer->getFieldName(1, 2, &name) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(std::string(name) == "Text");
    CHECK(writer->getFieldName(1, 3, &name) == DXFG_EXECUTE_FAIL);
    int32_t field = -1;
    REQUIRE(writer->findField(0, "Price", &field) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(field == 4);
    CHECK(writer->findField(1, "More", &field) == DXFG_EXECUTE_FAIL);
    int32_t type = 0;
    REQUIRE(writer->fieldSerialType(0, 4, &type) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(type == qd::DECIMAL);

    REQUIRE(writer->beginRecord(1, "SYM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->setString(2, "hello", 5) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(writer->beginRecord(2, "SYM", 3, 0, 0) == DXFG_EXECUTE_FAIL);
    REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
    Writer::release(writer);

    const Bytes bytes = fileBytes(directory.file("copy.txt"));
    const std::string text(bytes.begin(), bytes.end());
    CHECK(text.find("=Plain\tEventSymbol\tEventTime\tText") != std::string::npos);
    CHECK(text.find("Plain\tSYM\t") != std::string::npos);
    CHECK(text.find("hello") != std::string::npos);
    CHECK(text.find("Timed") == std::string::npos); // no record of it, no description
}

TEST_CASE("A writer of a scheme rejects dxscheme.bat, and an address rejects the other dxscheme. properties") {
    const TestDirectory directory;
    Built built;
    const int32_t record = built.record("Plain", false);
    built.field(record, "Price", qd::DECIMAL);
    Error error;

    CHECK(Writer::open((directory.file("bat.qds") + "[dxscheme.bat=millis]").c_str(), error, nullptr,
                       built.builder) == nullptr);
    CHECK(std::string(error.message).find("dxscheme.bat selects a variant of the default scheme") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(directory.file("bat.qds")));

    CHECK(Writer::open((directory.file("price.qds") + "[dxscheme.price=int]").c_str(), error) == nullptr);
    CHECK(std::string(error.message).find("dxscheme.price") != std::string::npos);
    CHECK(std::string(error.message).find("dxfg_v4_qtp_writer_open_with_scheme") != std::string::npos);
    CHECK(Writer::open(":0[dxscheme.wide=false]", error) == nullptr);
    CHECK(std::string(error.message).find("property of the scheme") != std::string::npos);

    // An empty scheme fails the open before any file is created.
    Built empty;
    CHECK(Writer::open(directory.file("empty.qds").c_str(), error, nullptr, empty.builder) == nullptr);
    CHECK(std::string(error.message).find("no records") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(directory.file("empty.qds")));
}

namespace {

// A scheme of the record Profile whose field Shares is DECIMAL, with two other fields.
struct ProfileScheme {
    Built built;

    ProfileScheme() {
        const int32_t profile = built.record("Profile", false);
        built.field(profile, "Shares", qd::DECIMAL);
        built.field(profile, "Flags", qd::COMPACT_INT);
        built.field(profile, "Description", qd::UTF_CHAR_ARRAY);
    }

    // Three Profiles of IBM and MSFT, Shares among their fields, to the address.
    void write(const std::string &address) const {
        WriterConfig config;
        config.clock = &fixedClock;
        Error error;
        Writer *writer = Writer::open(address.c_str(), error, &config, built.builder);
        REQUIRE_MESSAGE(writer != nullptr, error.message);
        int32_t shares = -1;
        int32_t flags = -1;
        int32_t description = -1;
        REQUIRE(writer->findField(0, "Shares", &shares) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->findField(0, "Flags", &flags) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->findField(0, "Description", &description) == DXFG_EXECUTE_SUCCESSFULLY);

        // In order (a double goes through setInt() with the raw Decimal), after a later field, and with the other
        // fields left out.
        REQUIRE(writer->beginRecord(0, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->setDouble(shares, 1234567.0) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->setInt(flags, 1) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->setString(description, "IBM Corp", 8) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->beginRecord(0, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->setDouble(shares, 2500.0) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->beginRecord(0, "MSFT", 4, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->setInt(flags, 2) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->setDouble(shares, -1500.5) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
        Writer::release(writer);
    }
};

} // namespace

TEST_CASE("A DECIMAL Profile.Shares goes divided by 1000 into a binary tape next to a text tape, as it is into the "
          "text tape") {
    const TestDirectory directory;
    const ProfileScheme scheme;

    const std::string binary = directory.file("alone.qds");
    const std::string text = directory.file("alone.txt");
    scheme.write(binary + "[time=none]");
    scheme.write(text + "[format=text,time=none]");
    const std::string mixedBinary = directory.file("mixed.qds");
    const std::string mixedText = directory.file("mixed.txt");
    // The text tape is the writer's own: the binary tape takes the binary form that the writer builds from the values.
    scheme.write("(tape:" + mixedText + "[format=text,time=none])(tape:" + mixedBinary + "[time=none])");

    const Bytes binaryBytes = fileBytes(binary);
    CHECK(binaryBytes.size() > 20);
    CHECK(fileBytes(mixedBinary) == binaryBytes);
    const Bytes textBytes = fileBytes(text);
    CHECK(fileBytes(mixedText) == textBytes);
    const std::string written(textBytes.begin(), textBytes.end());
    CHECK(written.find("\t1234567\t") != std::string::npos);
    CHECK(written.find("\t2500\t") != std::string::npos);
    CHECK(written.find("\t-1500.5\t") != std::string::npos);
}

TEST_CASE("A blob tape of Profile takes Shares as it is, as a text and a csv tape do: they share a writer") {
    const TestDirectory directory;
    const ProfileScheme scheme;

    const std::string blob = directory.file("alone-blob.qds");
    const std::string text = directory.file("alone.txt");
    const std::string csv = directory.file("alone.csv");
    scheme.write(blob + "[format=blob:Profile:IBM]");
    scheme.write(text + "[format=text,time=none]");
    scheme.write(csv + "[format=csv,time=none]");
    const std::string mixedBlob = directory.file("mixed-blob.qds");
    const std::string mixedText = directory.file("mixed.txt");
    const std::string mixedCsv = directory.file("mixed.csv");
    // The blob tape is the only binary form of the writer: no part divides Shares.
    scheme.write("(tape:" + mixedText + "[format=text,time=none])(tape:" + mixedBlob +
                 "[format=blob:Profile:IBM])(tape:" + mixedCsv + "[format=csv,time=none])");

    const Bytes blobBytes = fileBytes(blob);
    CHECK_FALSE(blobBytes.empty());
    CHECK(fileBytes(mixedBlob) == blobBytes);
    CHECK(fileBytes(mixedText) == fileBytes(text));
    CHECK(fileBytes(mixedCsv) == fileBytes(csv));
    const Bytes csvBytes = fileBytes(csv);
    const std::string written(csvBytes.begin(), csvBytes.end());
    CHECK(written.find(",1234567,") != std::string::npos);
}

TEST_CASE("A csv tape quotes the names of a record and a field that have commas, up to the longest names") {
    const TestDirectory directory;
    const std::string longest(256, ',');

    for (const auto &[recordName, fieldName] :
         {std::pair<std::string, std::string>{"Odd,Record", "Odd,Field"}, {longest, longest}}) {
        CAPTURE(recordName.size());
        Built built;
        const int32_t record = built.record(recordName.c_str(), false);
        built.field(record, fieldName.c_str(), qd::COMPACT_INT);
        const std::string file = directory.file("names.csv");

        {
            WriterConfig config;
            config.clock = &fixedClock;
            Error error;
            Writer *writer = Writer::open((file + "[format=csv,time=none]").c_str(), error, &config, built.builder);
            REQUIRE_MESSAGE(writer != nullptr, error.message);
            int32_t field = -1;
            REQUIRE(writer->findField(0, fieldName.c_str(), &field) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->beginRecord(0, "IBM", 3, 0, 0) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->setInt(field, 5) == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->endRecord() == DXFG_EXECUTE_SUCCESSFULLY);
            REQUIRE(writer->close() == DXFG_EXECUTE_SUCCESSFULLY);
            Writer::release(writer);
        }

        // TextQTPComposer.write quotes a token with a comma: "#=" goes into the token of the name of the record.
        const Bytes bytes = fileBytes(file);
        const std::string written(bytes.begin(), bytes.end());
        CHECK(written.find("\"#=" + recordName + "\",EventSymbol,\"" + fieldName + "\"") == 0);
        CHECK(written.find("\n\"" + recordName + "\",IBM,5") != std::string::npos);
    }
}

} // namespace dxfg::tape::test
