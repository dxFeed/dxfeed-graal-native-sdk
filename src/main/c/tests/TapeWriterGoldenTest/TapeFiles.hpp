// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The comparison of the files of a tape of the spec with the golden ones of QD: the same file names, each with the
// same bytes, or for a compressed tape the same container (TapeContainers.hpp) and the same decompressed bytes. The
// deflate streams are not compared: QD flushes them on a timer, so their bytes depend on when it wrote the tape.

#ifndef DXFG_TEST_TAPE_FILES_HPP
#define DXFG_TEST_TAPE_FILES_HPP

#include "GoldenSpec.hpp"

#include <string>

namespace dxfg {
namespace test {

enum class TapeCompression { NONE, GZIP, ZIP };

// The compression of a tape, as QD's FileWriterImpl takes it: its option compression (the name before a level, in any
// case), else the extension of its file (.gz or .zip, in any case).
TapeCompression tapeCompression(const SpecTape &tape);

// Compares two files of a tape; empty when they are the same, else how they differ.
std::string compareTapeFile(const std::string &actual, const std::string &golden, TapeCompression compression);

// Compares the files of a tape written into the directory with the golden ones of the tape; empty when they are the
// same, else how they differ.
std::string compareTapeFiles(const std::string &directory, const std::string &goldenDirectory,
                             TapeCompression compression);

// Recreates an empty directory for the files of a tape; false when it cannot.
bool recreateDirectory(const std::string &directory);

// Removes the directory with its files.
void removeDirectory(const std::string &directory);

} // namespace test
} // namespace dxfg

#endif // DXFG_TEST_TAPE_FILES_HPP
