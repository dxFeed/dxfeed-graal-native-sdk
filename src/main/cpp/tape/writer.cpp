// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "writer.hpp"

#include "dxfg_v4_tape.h"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {
namespace {
// The tag of the placement form of operator new below.
struct InPlace {};
} // namespace
} // namespace dxfg::tape

// Constructs an object in memory from malloc. <new> has the standard placement form, but with MSVC it names the C++
// standard library (msvcprt) as a default library of the object, and the writer must not need that library.
inline void *operator new(std::size_t, void *memory, dxfg::tape::InPlace) noexcept {
    return memory;
}

// The pair of the operator new above; never called, since the writer has no exceptions. MSVC wants it (C4291), and
// clang reports it as unused, since InPlace has internal linkage.
[[maybe_unused]] inline void operator delete(void *, void *, dxfg::tape::InPlace) noexcept {
}

namespace dxfg::tape {

namespace {

constexpr char PREFIX[] = "tape:";

struct Span {
    const char *begin;
    std::size_t size;

    bool is(const char *text) const {
        return std::strlen(text) == size && std::memcmp(begin, text, size) == 0;
    }
};

// Applies one key=value option; strict: an unknown key or value is an error.
bool applyOption(Span item, Options &options, unsigned &seen, Error &error) {
    const void *equals = std::memchr(item.begin, '=', item.size);

    if (item.size == 0 || equals == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The option \"%.*s\" of the address has no value",
                  static_cast<int>(item.size), item.begin);
        return false;
    }

    const Span key{item.begin, static_cast<std::size_t>(static_cast<const char *>(equals) - item.begin)};
    const Span value{key.begin + key.size + 1, item.size - key.size - 1};
    unsigned bit;

    if (key.is("format")) {
        bit = 1;

        if (value.is("binary")) {
            options.format = Format::BINARY;
        } else if (value.is("text")) {
            options.format = Format::TEXT;
        } else {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported format=%.*s: binary or text",
                      static_cast<int>(value.size), value.begin);
            return false;
        }
    } else if (key.is("time")) {
        bit = 2;

        if (value.is("message")) {
            options.time = TimeMode::MESSAGE;
        } else if (value.is("none")) {
            options.time = TimeMode::NONE;
        } else if (value.is("field")) {
            options.time = TimeMode::FIELD;
        } else {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported time=%.*s: message, none or field",
                      static_cast<int>(value.size), value.begin);
            return false;
        }
    } else if (key.is("saveAs")) {
        bit = 4;

        if (!value.is("raw_data")) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported saveAs=%.*s: raw_data",
                      static_cast<int>(value.size), value.begin);
            return false;
        }
    } else if (key.is("opt")) {
        bit = 8;

        if (value.size >= sizeof(options.opt)) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The value of opt is too long: %.*s",
                      static_cast<int>(value.size), value.begin);
            return false;
        }

        for (std::size_t i = 0; i < value.size; i++) {
            const char c = value.begin[i];

            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) {
                error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported opt=%.*s: letters only",
                          static_cast<int>(value.size), value.begin);
                return false;
            }
        }

        std::memcpy(options.opt, value.begin, value.size);
        options.opt[value.size] = '\0';
    } else {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "Unsupported option \"%.*s\" of the address: format, time, saveAs or opt",
                  static_cast<int>(key.size), key.begin);
        return false;
    }

    if ((seen & bit) != 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The option %.*s is given twice", static_cast<int>(key.size),
                  key.begin);
        return false;
    }

    seen |= bit;
    return true;
}

} // namespace

bool parseAddress(const char *address, char *&path, Options &options, Error &error) {
    const char *begin = address;

    if (std::strncmp(begin, PREFIX, sizeof(PREFIX) - 1) == 0) {
        begin += sizeof(PREFIX) - 1;
    }

    std::size_t end = std::strlen(begin);
    unsigned seen = 0;

    // The options are the bracket groups at the end, e.g. file.qds[format=text,time=none][opt=hs].
    while (end > 0 && begin[end - 1] == ']') {
        std::size_t open = end - 1;

        while (open > 0 && begin[open - 1] != '[') {
            open--;
        }

        if (open == 0) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has ']' without '[': %s", address);
            return false;
        }

        // The group is begin[open .. end - 2], without the brackets; its items are separated by commas.
        std::size_t item = open;

        for (std::size_t i = open; i <= end - 1; i++) {
            if (i == end - 1 || begin[i] == ',') {
                if (!applyOption(Span{begin + item, i - item}, options, seen, error)) {
                    return false;
                }

                item = i + 1;
            }
        }

        end = open - 1;
    }

    if (end == 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has no file name: %s", address);
        return false;
    }

    if (std::memchr(begin, '[', end) != nullptr || std::memchr(begin, ']', end) != nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The options of the address must be at its end: %s", address);
        return false;
    }

    path = static_cast<char *>(std::malloc(end + 1));

    if (path == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the address %s", address);
        return false;
    }

    std::memcpy(path, begin, end);
    path[end] = '\0';
    return true;
}

Writer *Writer::open(const char *address, Error &error) {
    Options options;
    char *path = nullptr;

    if (!parseAddress(address, path, options, error)) {
        return nullptr;
    }

    void *memory = std::malloc(sizeof(Writer));

    if (memory == nullptr) {
        std::free(path);
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a writer");
        return nullptr;
    }

    auto *writer = new (memory, InPlace{}) Writer();
    writer->options_ = options;
    const bool created = writer->file_.create(path, error);
    std::free(path);

    if (!created) {
        release(writer);
        return nullptr;
    }

    return writer;
}

void Writer::release(Writer *writer) {
    if (writer == nullptr) {
        return;
    }

    writer->close();
    // The qualified call: with "writer->~Writer()" MSVC emits the deleting destructor, which needs operator delete.
    writer->Writer::~Writer();
    std::free(writer);
}

int32_t Writer::close() {
    if (closed_) {
        return closeResult_;
    }

    closed_ = true;
    closeResult_ = file_.close(error_) ? DXFG_EXECUTE_SUCCESSFULLY : DXFG_EXECUTE_FAIL;
    return closeResult_;
}

} // namespace dxfg::tape
