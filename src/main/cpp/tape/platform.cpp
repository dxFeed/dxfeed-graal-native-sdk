// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "platform.hpp"

#include "dxfg_v4_tape.h"

#include <cstdlib>

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#else
#    include <cerrno>
#    include <cstring>
#    include <fcntl.h>
#    include <unistd.h>
#endif

namespace dxfg::tape {

#ifdef _WIN32

namespace {

HANDLE toHandle(std::intptr_t handle) {
    return reinterpret_cast<HANDLE>(handle);
}

// The message of a Win32 error as UTF-8, or its number when the system has no text for it.
void setSystemError(Error &error, const char *what, const char *path, DWORD code) {
    wchar_t *text = nullptr;
    const DWORD length =
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, code, 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    char utf8[256] = {};

    if (length > 0 && text != nullptr) {
        int end = WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length), utf8, sizeof(utf8) - 1, nullptr,
                                      nullptr);

        // FormatMessage ends the text with a period and a line break.
        while (end > 0 && (utf8[end - 1] == '\n' || utf8[end - 1] == '\r' || utf8[end - 1] == '.')) {
            end--;
        }

        utf8[end < 0 ? 0 : end] = '\0';
    }

    if (text != nullptr) {
        LocalFree(text);
    }

    if (utf8[0] != '\0') {
        error.set(DXFG_V4_TAPE_ERROR_IO, "%s %s: %s (error %lu)", what, path, utf8, static_cast<unsigned long>(code));
    } else {
        error.set(DXFG_V4_TAPE_ERROR_IO, "%s %s: error %lu", what, path, static_cast<unsigned long>(code));
    }
}

} // namespace

File::~File() {
    if (isOpen()) {
        CloseHandle(toHandle(handle_));
    }
}

bool File::create(const char *path, Error &error) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);

    if (length <= 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The file name is not valid UTF-8: %s", path);
        return false;
    }

    auto *widePath = static_cast<wchar_t *>(std::malloc(sizeof(wchar_t) * static_cast<std::size_t>(length)));

    if (widePath == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the file name %s", path);
        return false;
    }

    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, widePath, length);
    const HANDLE handle = CreateFileW(widePath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    const DWORD code = GetLastError();
    std::free(widePath);

    if (handle == INVALID_HANDLE_VALUE) {
        setSystemError(error, "Cannot create the file", path, code);
        return false;
    }

    handle_ = reinterpret_cast<std::intptr_t>(handle);
    return true;
}

bool File::write(const void *data, std::size_t size, Error &error) {
    const auto *bytes = static_cast<const unsigned char *>(data);

    while (size > 0) {
        const DWORD chunk = size > 0x40000000 ? 0x40000000 : static_cast<DWORD>(size);
        DWORD written = 0;

        if (!WriteFile(toHandle(handle_), bytes, chunk, &written, nullptr)) {
            setSystemError(error, "Cannot write", "the file", GetLastError());
            return false;
        }

        bytes += written;
        size -= written;
    }

    return true;
}

bool File::close(Error &error) {
    if (!isOpen()) {
        return true;
    }

    const HANDLE handle = toHandle(handle_);
    handle_ = INVALID;

    if (!CloseHandle(handle)) {
        setSystemError(error, "Cannot close", "the file", GetLastError());
        return false;
    }

    return true;
}

#else

namespace {

// strerror_r is the XSI one (int) or the GNU one (char *), depending on the C library.
[[maybe_unused]] const char *errorText(int result, const char *buffer) {
    return result == 0 ? buffer : "unknown error";
}

[[maybe_unused]] const char *errorText(const char *result, const char *) {
    return result;
}

void setSystemError(Error &error, const char *what, const char *path, int code) {
    char buffer[256] = {};
    error.set(DXFG_V4_TAPE_ERROR_IO, "%s %s: %s (errno %d)", what, path,
              errorText(strerror_r(code, buffer, sizeof(buffer)), buffer), code);
}

} // namespace

File::~File() {
    if (isOpen()) {
        ::close(static_cast<int>(handle_));
    }
}

bool File::create(const char *path, Error &error) {
    int fd;

    do {
        fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    } while (fd < 0 && errno == EINTR);

    if (fd < 0) {
        setSystemError(error, "Cannot create the file", path, errno);
        return false;
    }

    handle_ = fd;
    return true;
}

bool File::write(const void *data, std::size_t size, Error &error) {
    const auto *bytes = static_cast<const unsigned char *>(data);

    while (size > 0) {
        const ssize_t written = ::write(static_cast<int>(handle_), bytes, size);

        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }

            setSystemError(error, "Cannot write", "the file", errno);
            return false;
        }

        bytes += written;
        size -= static_cast<std::size_t>(written);
    }

    return true;
}

bool File::close(Error &error) {
    if (!isOpen()) {
        return true;
    }

    const int fd = static_cast<int>(handle_);
    handle_ = INVALID;

    // The descriptor is released even when close fails (Linux, macOS): it is not retried.
    if (::close(fd) != 0 && errno != EINTR) {
        setSystemError(error, "Cannot close", "the file", errno);
        return false;
    }

    return true;
}

#endif

} // namespace dxfg::tape
