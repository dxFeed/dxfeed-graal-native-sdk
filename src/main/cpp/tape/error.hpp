// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_ERROR_HPP
#define DXFG_TAPE_ERROR_HPP

#include <cstdarg>
#include <cstdint>
#include <cstdio>

namespace dxfg::tape {

/// The error of a call: a DXFG_V4_TAPE_ERROR_ code and a message in a fixed buffer, so that reporting an error
/// allocates nothing.
struct Error {
    static constexpr int MESSAGE_SIZE = 512;

    int32_t code = 0;
    char message[MESSAGE_SIZE] = {};

    void clear() {
        code = 0;
        message[0] = '\0';
    }

#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    void set(int32_t errorCode, const char *format, ...) {
        va_list arguments;
        va_start(arguments, format);
        setV(errorCode, format, arguments);
        va_end(arguments);
    }

    void setV(int32_t errorCode, const char *format, va_list arguments) {
        code = errorCode;
        std::vsnprintf(message, sizeof(message), format, arguments);
    }

    /// Copies the message into a caller buffer, truncated and NUL-terminated; does nothing without a buffer.
    void copyMessage(char *buffer, int32_t size) const {
        if (buffer == nullptr || size <= 0) {
            return;
        }

        std::snprintf(buffer, static_cast<std::size_t>(size), "%s", message);
    }
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_ERROR_HPP
