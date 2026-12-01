// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The tapes of the spec written through the dxfg_v4_tape_ functions are byte for byte the golden tapes that QD's own
// writer wrote from the same spec in the Maven build (src/build/GenerateTapeGolden.java). It needs no isolate.

#include "GoldenSpec.hpp"

#include <doctest.h>
#include <dxfg_v4_tape.h>

#include <cstdio>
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

// The offset of the first byte that differs, or the size of the shorter one.
size_t firstDifference(const std::string &a, const std::string &b) {
    size_t i = 0;

    while (i < a.size() && i < b.size() && a[i] == b[i]) {
        i++;
    }

    return i;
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

    std::set<std::string> written{};

    for (const auto &tape : spec.tapes) {
        CAPTURE(tape.name);

        const std::string file = "TapeWriterGoldenTest-" + tape.name + ".qds";
        const auto result = writeSpecTape(spec, tape, file);

        CHECK_MESSAGE(result.ok, result.error);

        if (!result.ok) {
            continue;
        }

        for (const auto &[name, count] : result.counts) {
            written.insert(name);
        }

        std::string actual;
        std::string golden;

        REQUIRE(readFile(file, actual));
        REQUIRE_MESSAGE(readFile(goldenDir + "/" + tape.name + ".qds", golden), "No golden tape ", tape.name);

        const size_t offset = firstDifference(actual, golden);
        const bool same = actual == golden;

        CHECK_MESSAGE(same, "The tape differs from the golden one at the byte ", offset, " (", actual.size(),
                      " bytes, the golden one ", golden.size(), ")");

        if (same) {
            std::remove(file.c_str());
        }
    }

    // Each record that the writer supports is in a tape.
    int32_t recordCount = 0;

    REQUIRE(dxfg_v4_tape_get_record_count(&recordCount) == 0);

    for (int32_t record = 0; record < recordCount; record++) {
        const char *name = nullptr;

        REQUIRE(dxfg_v4_tape_get_record_name(record, &name) == 0);
        CHECK_MESSAGE(written.count(name) == 1, "No tape has the record ", name);
    }
}
