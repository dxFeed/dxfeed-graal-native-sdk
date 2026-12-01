// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_WRITER_HPP
#define DXFG_TAPE_WRITER_HPP

#include "error.hpp"
#include "platform.hpp"

#include <cstdint>

namespace dxfg::tape {

enum class Format : std::uint8_t { BINARY, TEXT };

enum class TimeMode : std::uint8_t { DEFAULT, MESSAGE, NONE, FIELD };

/// The options of a tape address.
struct Options {
    static constexpr int OPT_SIZE = 32;

    Format format = Format::BINARY;
    TimeMode time = TimeMode::DEFAULT;
    /// The value of "opt", empty when it is not given.
    char opt[OPT_SIZE] = {};
};

/// Parses a tape address: an optional "tape:" prefix, the file name and the options in square brackets at its end.
/// On success path gets the file name allocated with malloc (the caller frees it).
bool parseAddress(const char *address, char *&path, Options &options, Error &error);

/// A writer of a tape. It is allocated with malloc and constructed in place, so the writer needs no C++ runtime
/// library (operator new lives there).
class Writer {
  public:
    static Writer *open(const char *address, Error &error);
    static void release(Writer *writer);

    int32_t close();

    const Error &error() const {
        return error_;
    }

    Error &error() {
        return error_;
    }

  private:
    Writer() = default;

    File file_;
    Options options_;
    Error error_;
    bool closed_ = false;
    int32_t closeResult_ = 0;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_WRITER_HPP
