// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tapes of the spec written through the dxfg_v4_qtp_ functions are byte for byte the golden tapes that QD's own
// writer wrote from the same spec in the Maven build (src/build/GenerateTapeGolden.java), and a compressed tape has
// their container and decompressed bytes (TapeFiles.hpp). It needs no isolate.

#include "GoldenSpec.hpp"
#include "TapeFiles.hpp"

#include <doctest.h>
#include <dxfg_v4_qtp_writer.h>

#include <cstdlib>
#include <set>
#include <string>

#ifndef TAPE_GOLDEN_DIR
#    define TAPE_GOLDEN_DIR ""
#endif

using namespace dxfg::test;

namespace {

std::string normalized(std::string text) {
    std::string result;

    for (const char c : text) {
        if (c != '\r') {
            result += c;
        }
    }

    return result;
}

} // namespace

TEST_CASE("The tapes of the spec are the golden tapes of QD") {
    const std::string goldenDir = TAPE_GOLDEN_DIR;

    REQUIRE_MESSAGE(!goldenDir.empty(), "TAPE_GOLDEN_DIR is not set");

    std::string specText;
    std::string goldenSpecText;

    REQUIRE_MESSAGE(readFile(TAPE_GOLDEN_SPEC, specText), "Cannot read ", TAPE_GOLDEN_SPEC);
    // No golden tapes is a failure, not a skip: the comparison is the proof that the tapes are those of QD.
    REQUIRE_MESSAGE(readFile(goldenDir + "/spec.txt", goldenSpecText), "No golden tapes in ", goldenDir,
                    ": run the Maven build first (it writes them with QD)");
    const bool current = normalized(specText) == normalized(goldenSpecText);

    REQUIRE_MESSAGE(current, "The golden tapes are older than the spec: run the Maven build");

    Spec spec{};
    std::string error;

    REQUIRE_MESSAGE(parseSpec(specText, spec, error), error);
    REQUIRE(!spec.tapes.empty());

    // The text tapes have their times in the local time zone: the golden ones in GMT-03:30 (see the spec).
    const char *zone = std::getenv("TZ");

    REQUIRE_MESSAGE((zone != nullptr && std::string(zone) == "XXX3:30"), "TZ must be XXX3:30 (CTest sets it)");

    std::set<std::string> written{};
    int same = 0;
    int sameText = 0;

    for (const auto &tape : spec.tapes) {
        CAPTURE(tape.name);

        // The directory of the tape: the files that the writer writes for it, as the golden directory of QD.
        const std::string directory = "TapeWriterGoldenTest-" + tape.name;

        REQUIRE(recreateDirectory(directory));

        const auto result = writeSpecTape(spec, tape, directory + "/" + tape.file);

        CHECK_MESSAGE(result.ok, result.error);

        if (!result.ok) {
            continue;
        }

        for (const auto &[name, count] : result.counts) {
            written.insert(name);
        }

        const std::string difference = compareTapeFiles(directory, goldenDir + "/" + tape.name, tapeCompression(tape));

        CHECK_MESSAGE(difference.empty(), difference);

        if (difference.empty()) {
            removeDirectory(directory);
            same++;
            sameText += tape.options.find("format=text") != std::string::npos ||
                                tape.options.find("format=csv") != std::string::npos
                            ? 1
                            : 0;
        }
    }

    MESSAGE("Equal to the golden tapes: ", same, " of ", spec.tapes.size(), " tapes, ", sameText,
            " of them text or csv");

    // Each record that the writer supports is in a tape.
    int32_t recordCount = 0;

    REQUIRE(dxfg_v4_qtp_get_record_count(&recordCount) == 0);

    for (int32_t record = 0; record < recordCount; record++) {
        const char *name = nullptr;

        REQUIRE(dxfg_v4_qtp_get_record_name(record, &name) == 0);
        CHECK_MESSAGE(written.count(name) == 1, "No tape has the record ", name);
    }
}
