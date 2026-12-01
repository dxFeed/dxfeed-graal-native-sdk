// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_PLATFORM_HPP
#define DXFG_TAPE_PLATFORM_HPP

#include "error.hpp"

#include <cstddef>
#include <cstdint>

namespace dxfg::tape {

/// The file of a tape over the API of the system (Win32 or POSIX). The writer uses no part of the C++ runtime library
/// (on Windows nothing of msvcp, see BuildTapeWriter.java): the platform parts live here.
class File {
  public:
    File() = default;
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File();

    /// Creates the file or truncates an existing one; the path is UTF-8.
    bool create(const char *path, Error &error);

    /// Writes all the bytes, retrying short writes and interrupted calls.
    bool write(const void *data, std::size_t size, Error &error);

    /// Closes the file; a closed file stays closed.
    bool close(Error &error);

    bool isOpen() const {
        return handle_ != INVALID;
    }

  private:
    static constexpr std::intptr_t INVALID = -1;

    std::intptr_t handle_ = INVALID;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_PLATFORM_HPP
