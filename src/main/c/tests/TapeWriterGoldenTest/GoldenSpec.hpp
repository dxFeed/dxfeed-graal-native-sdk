// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The spec of the golden tapes (golden-spec.txt, its format is at its top) and the writing of its tapes through the
// dxfg_v4_qtp_writer_ functions, as src/build/GenerateTapeGolden.java writes them with QD. It needs no isolate.

#ifndef DXFG_TEST_TAPE_GOLDEN_SPEC_HPP
#define DXFG_TEST_TAPE_GOLDEN_SPEC_HPP

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dxfg {
namespace test {

struct SpecTape {
    std::string name;
    std::string options;
    // The name of its file: <name>.qds, or the file= token after it.
    std::string file;
    // The lines of its block: [from, to) of Spec::lines.
    size_t from = 0;
    size_t to = 0;
};

struct Spec {
    std::vector<std::string> lines{};
    std::vector<SpecTape> tapes{};
};

// Whether the tape has a scheme of its own (a dxscheme. option other than dxscheme.bat alone, or scheme=): the writer
// is opened with the scheme that the generator wrote for it into <name>.scheme.txt of the golden directory.
bool hasOwnScheme(const SpecTape &tape);

// The bytes of a file; false when it cannot be read.
bool readFile(const std::string &path, std::string &content);

// Parses the spec; false with the error when it is malformed.
bool parseSpec(const std::string &text, Spec &spec, std::string &error);

struct WriteResult {
    bool ok = false;
    std::string error{};
    // The number of the records written, by the name of the record.
    std::map<std::string, int64_t> counts{};
};

// Writes a tape of the spec into the file (a path that the tape: address takes) with the options of the tape: with the
// calls of a record, or with batch calls (dxfg_v4_qtp_writer_write_batch()), a call for each batch of the spec.
WriteResult writeSpecTape(const Spec &spec, const SpecTape &tape, const std::string &file, bool batch = false);

} // namespace test
} // namespace dxfg

#endif // DXFG_TEST_TAPE_GOLDEN_SPEC_HPP
