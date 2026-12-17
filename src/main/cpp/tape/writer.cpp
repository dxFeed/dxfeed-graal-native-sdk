// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "writer.hpp"

#include "dxfg_v4_tape.h"
#include "encoding.hpp"
#include "qd_constants.hpp"
#include "scheme.hpp"
#include "tape_files.hpp"
#include "text_frames.hpp"

#include <cstdarg>
#include <cstdint>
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

// The most bytes of an unknown value of saveAs that its error shows, so that the list of the names fits.
constexpr std::size_t MAX_SHOWN_VALUE = 32;

char toLowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// The size of the start of a UTF-8 text of the given size that has at most `limit` bytes and ends between characters.
std::size_t utf8Prefix(const char *text, std::size_t size, std::size_t limit) {
    if (size <= limit) {
        return size;
    }

    std::size_t prefix = limit;

    while (prefix > 0 && (static_cast<unsigned char>(text[prefix]) & 0xC0) == 0x80) {
        prefix--; // a continuation byte starts the rest
    }

    return prefix;
}

// The names of qd::MESSAGE_TYPES in lower case, "a, b or c", for the error of an unknown saveAs.
void putMessageTypeNames(char *text, std::size_t size) {
    std::size_t position = 0;
    const std::size_t count = sizeof(qd::MESSAGE_TYPES) / sizeof(qd::MESSAGE_TYPES[0]);

    for (std::size_t i = 0; i < count; i++) {
        const char *separator = i == 0 ? "" : i + 1 == count ? " or " : ", ";

        for (const char *p = separator; *p != '\0' && position + 1 < size; p++) {
            text[position++] = *p;
        }

        for (const char *p = qd::MESSAGE_TYPES[i].name; *p != '\0' && position + 1 < size; p++) {
            text[position++] = toLowerAscii(*p);
        }
    }

    text[position] = '\0';
}

struct Span {
    const char *begin;
    std::size_t size;

    bool is(const char *text) const {
        return std::strlen(text) == size && std::memcmp(begin, text, size) == 0;
    }

    // Whether it is the text in any case of ASCII letters.
    bool isIgnoringCase(const char *text) const {
        if (std::strlen(text) != size) {
            return false;
        }

        for (std::size_t i = 0; i < size; i++) {
            if (toLowerAscii(begin[i]) != toLowerAscii(text[i])) {
                return false;
            }
        }

        return true;
    }
};

// The value of "format" as FileFormat.valueOf of QD takes it: binary, text, csv or blob:<record>:<symbol>, the type in
// any case (of ASCII letters), the parts split at the colons with the trailing empty ones dropped (String.split). The
// record and the symbol of a blob stay in the address: the tape resolves them when it opens.
bool parseFormat(Span value, Options &options, Error &error) {
    std::size_t size = value.size;

    while (size != 0 && value.begin[size - 1] == ':') {
        size--;
    }

    const char *const colon = static_cast<const char *>(std::memchr(value.begin, ':', size));
    const Span type{value.begin, colon != nullptr ? static_cast<std::size_t>(colon - value.begin) : size};
    const char *const rest = type.begin + type.size + (colon != nullptr ? 1 : 0);
    const std::size_t restSize = size - static_cast<std::size_t>(rest - value.begin);

    if (type.isIgnoringCase("blob")) {
        // Exactly three parts: the type, the record (empty is no record) and the symbol (never empty).
        const char *const end = rest + restSize;
        const auto *second = colon != nullptr ? static_cast<const char *>(std::memchr(rest, ':', restSize)) : nullptr;

        if (second == nullptr || std::memchr(second + 1, ':', static_cast<std::size_t>(end - second - 1)) != nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "Wrong format specification for BLOB. Must be \"blob:<record>:<symbol>\": format=%.*s",
                      static_cast<int>(value.size), value.begin);
            return false;
        }

        options.format = Format::BLOB;
        options.blobRecord = rest;
        options.blobRecordSize = static_cast<std::size_t>(second - rest);
        options.blobSymbol = second + 1;
        options.blobSymbolSize = static_cast<std::size_t>(end - second - 1);
        return true;
    }

    Format format = Format::BINARY;

    if (type.isIgnoringCase("text")) {
        format = Format::TEXT;
    } else if (type.isIgnoringCase("csv")) {
        format = Format::CSV;
    } else if (!type.isIgnoringCase("binary")) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "Unsupported format=%.*s: binary, text, csv or blob:<record>:<symbol>", static_cast<int>(value.size),
                  value.begin);
        return false;
    }

    if (colon != nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "Wrong format specification for %.*s. Cannot have additional options: format=%.*s",
                  static_cast<int>(type.size), type.begin, static_cast<int>(value.size), value.begin);
        return false;
    }

    options.format = format;
    options.blobRecord = nullptr;
    options.blobRecordSize = 0;
    options.blobSymbol = nullptr;
    options.blobSymbolSize = 0;
    return true;
}

// The value of "compression" as StreamCompression.valueOf of QD takes it: none, gzip or zip in any case, the last two
// optionally followed by "[level=N]" (level= in any case, N an int of 0 to 9, e.g. +5 or 05). Integer.parseInt also
// takes digits of other scripts and equalsIgnoreCase a few letters out of ASCII; the writer takes only ASCII.
bool parseCompression(Span value, Options &options) {
    static constexpr char LEVEL[] = "level=";
    constexpr std::size_t LEVEL_SIZE = sizeof(LEVEL) - 1;
    Span name = value;
    int level = -1;
    const void *bracket = std::memchr(value.begin, '[', value.size);

    if (bracket != nullptr && value.begin[value.size - 1] == ']') {
        const auto open = static_cast<std::size_t>(static_cast<const char *>(bracket) - value.begin);
        const std::size_t number = open + 1 + LEVEL_SIZE;

        if (number <= value.size && Span{value.begin + open + 1, LEVEL_SIZE}.isIgnoringCase(LEVEL)) {
            const Span digits{value.begin + number, value.size - 1 - number};
            std::size_t i = digits.size != 0 && (digits.begin[0] == '+' || digits.begin[0] == '-') ? 1 : 0;
            const bool negative = i == 1 && digits.begin[0] == '-';
            unsigned parsed = 0;

            if (i == digits.size) {
                return false; // no digits
            }

            for (; i < digits.size; i++) {
                if (digits.begin[i] < '0' || digits.begin[i] > '9') {
                    return false;
                }

                // Any value above 9 is invalid, so stop growing it there (no overflow).
                parsed = parsed > 9 ? parsed : parsed * 10 + static_cast<unsigned>(digits.begin[i] - '0');
            }

            if (parsed > 9 || (negative && parsed != 0)) {
                return false;
            }

            level = static_cast<int>(parsed);
            name = Span{value.begin, open};
        }
    }

    if (name.isIgnoringCase("none") && level == -1) {
        options.compression = Compression::NONE;
    } else if (name.isIgnoringCase("gzip")) {
        options.compression = Compression::GZIP;
    } else if (name.isIgnoringCase("zip")) {
        options.compression = Compression::ZIP;
    } else {
        return false;
    }

    options.compressionGiven = true;
    options.compressionLevel = level;
    return true;
}

// The options of a tape, which a network part does not take.
bool isTapeOption(Span key) {
    return key.is("format") || key.is("time") || key.is("saveAs") || key.is("opt") || key.is("compression") ||
           key.is("split") || key.is("tmpDir") || key.is("storageTime") || key.is("storageSize");
}

// The size of the ring of a network part: 64 KiB to 1 GiB.
constexpr std::int64_t MIN_BUFFER_SIZE = std::int64_t{1} << 16;
constexpr std::int64_t MAX_BUFFER_SIZE = std::int64_t{1} << 30;

// Applies one key=value option of a tape, or of a network part with network; strict: an unknown key or value is an
// error.
bool applyOption(Span item, Options &options, unsigned &seen, Error &error, bool network) {
    const void *equals = std::memchr(item.begin, '=', item.size);

    if (item.size == 0 || equals == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The option \"%.*s\" of the address has no value",
                  static_cast<int>(item.size), item.begin);
        return false;
    }

    const Span key{item.begin, static_cast<std::size_t>(static_cast<const char *>(equals) - item.begin)};
    const Span value{key.begin + key.size + 1, item.size - key.size - 1};
    unsigned bit;

    // The other dxscheme. properties of QD change the records or their types: a scheme built at run time has them.
    if (!key.is("dxscheme.bat") && key.size > 9 && std::memcmp(key.begin, "dxscheme.", 9) == 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "The option \"%.*s\" is a property of the scheme, not of the address: build the scheme with it "
                  "(dxfg_v4_qtp_scheme_new) and open the writer with dxfg_v4_qtp_writer_open_with_scheme",
                  static_cast<int>(key.size), key.begin);
        return false;
    }

    if (network && !key.is("dxscheme.bat")) {
        if (!key.is("bufferSize")) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      isTapeOption(key) ? "The option \"%.*s\" is an option of a tape, not of a network part: "
                                          "bufferSize or dxscheme.bat"
                                        : "Unsupported option \"%.*s\" of a network part: bufferSize or dxscheme.bat",
                      static_cast<int>(key.size), key.begin);
            return false;
        }

        bit = 1024;
        std::int64_t size = 0;

        if (!parseConfigLong(value.begin, value.size, size) || size < MIN_BUFFER_SIZE || size > MAX_BUFFER_SIZE) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "Unsupported bufferSize=%.*s: a number of bytes from 64Ki to 1Gi, with an optional k, M, G or "
                      "Ki, Mi, Gi",
                      static_cast<int>(utf8Prefix(value.begin, value.size, MAX_SHOWN_VALUE)), value.begin);
            return false;
        }

        options.bufferSize = static_cast<std::size_t>(size);
    } else if (key.is("format")) {
        bit = 1;

        if (!parseFormat(value, options, error)) {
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
        } else if (value.is("long")) {
            options.time = TimeMode::LONG;
        } else if (value.is("text")) {
            options.time = TimeMode::TEXT;
        } else {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported time=%.*s: message, none, field, long or text",
                      static_cast<int>(value.size), value.begin);
            return false;
        }
    } else if (key.is("saveAs")) {
        bit = 4;

        // A message type of QD in any case (ConfigUtil upper-cases the name of an enum).
        const qd::MessageType *found = nullptr;

        for (const qd::MessageType &type : qd::MESSAGE_TYPES) {
            if (value.isIgnoringCase(type.name)) {
                found = &type;
                break;
            }
        }

        if (found == nullptr) {
            char names[Error::MESSAGE_SIZE];
            putMessageTypeNames(names, sizeof(names));
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported saveAs=%.*s: %s",
                      static_cast<int>(utf8Prefix(value.begin, value.size, MAX_SHOWN_VALUE)), value.begin, names);
            return false;
        }

        options.saveAs = found;
    } else if (key.is("opt")) {
        bit = 8;

        // The protocol options of QD (ProtocolOption): "hs" (HISTORY_SNAPSHOT) is the only one; QD ignores an
        // unknown one, the writer rejects it.
        if (!value.is("hs") && value.size != 0) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported opt=%.*s: hs or empty",
                      static_cast<int>(value.size), value.begin);
            return false;
        }

        std::memcpy(options.opt, value.begin, value.size);
        options.opt[value.size] = '\0';
        options.optGiven = true;
    } else if (key.is("dxscheme.bat")) {
        bit = 16;

        // The property of the scheme of QD (SchemeProperties.selectTime), whose values it takes in any case; QD
        // ignores another value, the writer rejects it.
        options.bidAskTimeGiven = true;

        if (value.isIgnoringCase("seconds")) {
            options.bidAskTime = scheme::BidAskTime::SECONDS;
        } else if (value.isIgnoringCase("millis")) {
            options.bidAskTime = scheme::BidAskTime::MILLIS;
        } else {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Unsupported dxscheme.bat=%.*s: seconds or millis",
                      static_cast<int>(value.size), value.begin);
            return false;
        }
    } else if (key.is("compression")) {
        bit = 32;

        if (value.size == 0 || !parseCompression(value, options)) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "Unsupported compression=%.*s: none, gzip or zip, the last two with an optional [level=N] of 0 "
                      "to 9",
                      static_cast<int>(utf8Prefix(value.begin, value.size, MAX_SHOWN_VALUE)), value.begin);
            return false;
        }
    } else if (key.is("split") || key.is("storageTime")) {
        // TimePeriod.valueOf of QD; a split of 0 would divide by zero in QD at the first record.
        const bool split = key.is("split");
        bit = split ? 64 : 256;
        std::int64_t millis = 0;

        if (!parseTimePeriod(value.begin, value.size, millis) || (split && millis == 0)) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "Unsupported %.*s=%.*s: a time period of QD (e.g. 1h, 15m, 30s, 1.5s, 1d, P1DT12H) or inf%s",
                      static_cast<int>(key.size), key.begin,
                      static_cast<int>(utf8Prefix(value.begin, value.size, MAX_SHOWN_VALUE)), value.begin,
                      split ? ", not 0" : "");
            return false;
        }

        (split ? options.split : options.storageTime) = millis;
    } else if (key.is("storageSize")) {
        bit = 512;

        // A long of ConfigUtil of QD: bytes, with an optional multiplier.
        if (!parseConfigLong(value.begin, value.size, options.storageSize)) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "Unsupported storageSize=%.*s: a whole number of bytes with an optional k, M, G, T or Ki, Mi, "
                      "Gi, Ti, or max",
                      static_cast<int>(utf8Prefix(value.begin, value.size, MAX_SHOWN_VALUE)), value.begin);
            return false;
        }
    } else if (key.is("tmpDir")) {
        bit = 128;

        // Trimmed as String.trim() (the chars up to ' '); an empty one is none.
        std::size_t first = 0;
        std::size_t last = value.size;

        while (first < last && static_cast<unsigned char>(value.begin[first]) <= ' ') {
            first++;
        }

        while (last > first && static_cast<unsigned char>(value.begin[last - 1]) <= ' ') {
            last--;
        }

        options.tmpDir = value.begin + first;
        options.tmpDirSize = last - first;
    } else {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "Unsupported option \"%.*s\" of the address: format, time, saveAs, opt, dxscheme.bat, compression, "
                  "split, tmpDir, storageTime or storageSize",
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

bool endsWithIgnoringCase(Span text, const char *suffix) {
    const std::size_t size = std::strlen(suffix);

    if (text.size < size) {
        return false;
    }

    for (std::size_t i = 0; i < size; i++) {
        char c = text.begin[text.size - size + i];
        c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;

        if (c != suffix[i]) {
            return false;
        }
    }

    return true;
}

// The kind of compression of the tape as FileWriterImpl takes it: the option, else the extension of the file in any
// case (StreamCompression.detectCompressionByExtension).
Compression compressionKindOf(Span file, const Options &options) {
    if (options.compressionGiven) {
        return options.compression;
    }

    if (endsWithIgnoringCase(file, ".gz")) {
        return Compression::GZIP;
    }

    return endsWithIgnoringCase(file, ".zip") ? Compression::ZIP : Compression::NONE;
}

// The checks of the names of FileWriterImpl, in the order of its constructor: the retention needs a split tape, a time
// file must not take the place of the tape, and a split tape needs one timestamp marker '~' in its file name, which
// only a split tape may have.
bool checkNames(Span path, const Options &options, const char *address, Error &error) {
    const bool split = options.split != 0;

    if (!split && (options.storageTime != UNLIMITED || options.storageSize != UNLIMITED)) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Storage time or size can be limited only in split mode: %s",
                  address);
        return false;
    }

    static constexpr char TIME_EXTENSION[] = ".time";
    constexpr std::size_t TIME_EXTENSION_SIZE = sizeof(TIME_EXTENSION) - 1;
    const TimeFileEnds ends = timeFileEndsOf(path.begin, path.size, compressionKindOf(path, options));

    if ((options.time == TimeMode::LONG || options.time == TimeMode::TEXT) && ends.extension == TIME_EXTENSION_SIZE &&
        std::memcmp(path.begin + path.size - ends.container - ends.extension, TIME_EXTENSION, TIME_EXTENSION_SIZE) == 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "File extension must differ from \".time\" when timestamps are written: %s", address);
        return false;
    }

    // The file name (File.getName()); a split tape looks for '~' in it without the container extension.
    std::size_t name = path.size;

    while (name > 0 && !isDirectorySeparator(path.begin[name - 1])) {
        name--;
    }

    const std::size_t end = split ? path.size - ends.container : path.size;
    const void *marker = std::memchr(path.begin + name, '~', end - name);

    if (split && marker == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "There must be timestamp marker '~' in file name when using \"split\" option: %s", address);
        return false;
    }

    if (split) {
        const char *next = static_cast<const char *>(marker) + 1;

        if (std::memchr(next, '~', static_cast<std::size_t>(path.begin + end - next)) != nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There can be only one timestamp label in file name: %s",
                      address);
            return false;
        }
    } else if (marker != nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "\"split\" option must be used when file named contains timestamp marker '~': %s", address);
        return false;
    }

    return true;
}

} // namespace

bool parseAddress(const char *address, char *&path, Options &options, Error &error, bool network) {
    const char *begin = address;

    if (!network && std::strncmp(begin, PREFIX, sizeof(PREFIX) - 1) == 0) {
        begin += sizeof(PREFIX) - 1;
    }

    std::size_t end = std::strlen(begin);
    unsigned seen = 0;

    // The options are the bracket groups at the end, e.g. file.qds[format=text,time=none][opt=hs]. A value may have
    // brackets of its own, e.g. [compression=zip[level=1],format=text], as QDConfig parses the address.
    while (end > 0 && begin[end - 1] == ']') {
        // The '[' that opens the group: begin[open].
        std::size_t open = end - 1;
        std::size_t depth = 1;

        while (open > 0 && depth > 0) {
            open--;

            if (begin[open] == ']') {
                depth++;
            } else if (begin[open] == '[') {
                depth--;
            }
        }

        if (depth != 0) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has ']' without '[': %s", address);
            return false;
        }

        // The group is begin[open + 1 .. end - 2], without the brackets; its items are separated by the commas outside
        // the brackets of the values.
        std::size_t item = open + 1;
        std::size_t nested = 0;

        for (std::size_t i = open + 1; i <= end - 1; i++) {
            if (i == end - 1 || (begin[i] == ',' && nested == 0)) {
                if (!applyOption(Span{begin + item, i - item}, options, seen, error, network)) {
                    return false;
                }

                item = i + 1;
            } else if (begin[i] == '[') {
                nested++;
            } else if (begin[i] == ']') {
                nested--;
            }
        }

        end = open;
    }

    if (end == 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has no file name: %s", address);
        return false;
    }

    // A network part: host:port, which the part checks (an IPv6 host is in brackets).
    if (!network) {
        if (std::memchr(begin, '[', end) != nullptr || std::memchr(begin, ']', end) != nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The options of the address must be at its end: %s",
                      address);
            return false;
        }

        if (!checkNames(Span{begin, end}, options, address, error)) {
            return false;
        }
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


namespace {

// The bytes of the frames of a text tape after which the writer takes a new sample of the wall clock within a batch:
// the encoder reads the clock again when a message ends at 8000 bytes of text (AbstractQTPComposer). The sample that
// it reads is always one of the batch; this keeps it about as fresh as the clock that QD reads there.
constexpr std::size_t CLOCK_SAMPLE_BYTES = 8000;

const char *serialTypeName(int32_t serialType) {
    switch (serialType) {
    case qd::UTF_CHAR:
        return "UTF_CHAR";
    case qd::COMPACT_INT:
        return "COMPACT_INT";
    case qd::UTF_CHAR_ARRAY:
        return "UTF_CHAR_ARRAY";
    case qd::DECIMAL:
        return "DECIMAL";
    case qd::SHORT_STRING:
        return "SHORT_STRING";
    case qd::TIME_SECONDS:
        return "TIME_SECONDS";
    case qd::SEQUENCE:
        return "SEQUENCE";
    case qd::DATE:
        return "DATE";
    case qd::LONG:
        return "LONG";
    case qd::WIDE_DECIMAL:
        return "WIDE_DECIMAL";
    case qd::TIME_MILLIS:
        return "TIME_MILLIS";
    case qd::SERIAL_OBJECT:
        return "SERIAL_OBJECT";
    default:
        return "unknown";
    }
}

void writeToSink(void *sink, const unsigned char *data, std::size_t size) {
    static_cast<FileSink *>(sink)->write(data, size);
}

// A zip entry is named after the file (zipEntryNameOf()).
void nameZipEntry(CompressionSettings &settings, const char *path) {
    zipEntryNameOf(path, settings.entryName, settings.entryNameSize);
}

// The compression of the tape as FileWriterImpl takes it (compressionKindOf()), at the level of the option. A zip entry
// is dated by the clock of the writer at the open, as ZipOutputStream dates it by the clock of the system at
// putNextEntry.
CompressionSettings compressionOf(const char *path, const Options &options, std::int64_t (*clock)()) {
    CompressionSettings settings;
    settings.kind = compressionKindOf(Span{path, std::strlen(path)}, options);
    settings.level = options.compressionGiven ? options.compressionLevel : -1;

    if (settings.kind == Compression::ZIP) {
        nameZipEntry(settings, path);
        loadTimeZone();
        settings.dosDateTime = dosDateTime(clock());
    }

    return settings;
}


} // namespace

namespace {

// Frees memory from malloc at the end of a scope.
struct FreeOnExit {
    void *memory;

    ~FreeOnExit() {
        std::free(memory);
    }
};

// How the times of the records go into a tape: FileFormat.getTimestampsType, heartbeats in a binary tape and the time
// fields in a text one, unless given.
TapeTime tapeTimeOf(const Options &options) {
    switch (options.time) {
    case TimeMode::MESSAGE:
        return TapeTime::MESSAGE;
    case TimeMode::NONE:
        return TapeTime::NONE;
    case TimeMode::FIELD:
        return TapeTime::FIELD;
    case TimeMode::LONG:
        return TapeTime::LONG;
    case TimeMode::TEXT:
        return TapeTime::TEXT;
    case TimeMode::DEFAULT:
        break;
    }

    // FileFormat.getDefaultTimestampsType.
    return options.format == Format::BINARY ? TapeTime::MESSAGE
           : options.format == Format::BLOB ? TapeTime::NONE
                                            : TapeTime::FIELD;
}

// The idle close of a split binary tape, on the file thread, while the caller waits in FileSink::enterBatch() (or has
// not left the batch).
void idleCloseEncoder(void *encoder) {
    static_cast<BinaryEncoder *>(encoder)->idleClose();
}

// The settings of the files of a tape. The names that they point to live in tmpDir and timePath until the sink is open
// (the sink copies them); the address of tmpDir in options is cleared.
bool sinkConfigOf(const char *path, Options &options, TapeTime time, const WriterConfig &config,
                  std::int64_t (*clock)(), SinkConfig &sinkConfig, FreeOnExit &tmpDir, FreeOnExit &timePath,
                  Error &error) {
    sinkConfig.bufferSize = config.bufferSize;
    sinkConfig.hook = config.hook;
    sinkConfig.fileHook = config.fileHook;
    sinkConfig.allocator = config.reallocate;
    sinkConfig.compression = compressionOf(path, options, clock);
    sinkConfig.syncFlushMillis = config.syncFlushMillis;
    sinkConfig.split = options.split;
    sinkConfig.storageTime = options.storageTime;
    sinkConfig.storageSize = options.storageSize;
    sinkConfig.wallClock = clock;
    sinkConfig.idleClock = config.idleClock;
    sinkConfig.idleCheckMillis = config.idleCheckMillis;
    sinkConfig.moveByCopy = config.moveByCopy;

    // tmpDir points into the address. An empty one is none (FileWriterImpl trims it).
    if (options.tmpDirSize != 0) {
        tmpDir.memory = std::malloc(options.tmpDirSize + 1);

        if (tmpDir.memory == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the name of tmpDir");
            return false;
        }

        std::memcpy(tmpDir.memory, options.tmpDir, options.tmpDirSize);
        static_cast<char *>(tmpDir.memory)[options.tmpDirSize] = '\0';
        sinkConfig.tmpDir = static_cast<const char *>(tmpDir.memory);
    }

    options.tmpDir = nullptr;
    options.tmpDirSize = 0;

    // The time file of time=long and time=text: compressed as the tape, a zip entry named after it and dated as the one
    // of the tape. A split tape names its time files by those of the tape: the path only says that they exist.
    if (usesTimeFile(time)) {
        char *timeFile = timeFilePathOf(path, sinkConfig.compression.kind);
        timePath.memory = timeFile;

        if (timeFile == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the name of the time file");
            return false;
        }

        sinkConfig.timePath = timeFile;
        sinkConfig.timeText = time == TapeTime::TEXT;
        sinkConfig.timeCompression = sinkConfig.compression;
        sinkConfig.timeFileHook = config.timeFileHook;

        if (sinkConfig.timeCompression.kind == Compression::ZIP) {
            nameZipEntry(sinkConfig.timeCompression, timeFile);
        }
    }

    return true;
}

// The blob of format=blob:<record>:<symbol> in the config of the encoder: the record found by its name (BlobQTPComposer
// fails on a record that the scheme does not have), the symbol (UTF-8) and the data type, which BlobQTPComposer takes
// only as RAW_DATA or HISTORY_DATA (it fails every batch of another one).
bool blobConfigOf(const Options &options, const scheme::Record *records, std::int32_t recordCount,
                  BinaryEncoder::Config &encoderConfig, Error &error) {
    const Span name{options.blobRecord, options.blobRecordSize};
    encoderConfig.blobRecord = -1;

    for (std::int32_t i = 0; i < recordCount; i++) {
        if (name.is(records[i].name)) {
            encoderConfig.blobRecord = i;
            break;
        }
    }

    if (encoderConfig.blobRecord < 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The scheme has no record \"%.*s\" of format=blob:%.*s:%.*s",
                  static_cast<int>(utf8Prefix(name.begin, name.size, MAX_SHOWN_VALUE)), name.begin,
                  static_cast<int>(utf8Prefix(name.begin, name.size, MAX_SHOWN_VALUE)), name.begin,
                  static_cast<int>(utf8Prefix(options.blobSymbol, options.blobSymbolSize, MAX_SHOWN_VALUE)),
                  options.blobSymbol);
        return false;
    }

    encoding::Utf16Measure measure;

    if (!encoding::measureUtf8(options.blobSymbol, options.blobSymbolSize, measure)) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The symbol of format=blob is not valid UTF-8");
        return false;
    }

    if (options.saveAs->data && options.saveAs->id != qd::RAW_DATA.id && options.saveAs->id != qd::HISTORY_DATA.id) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "A blob tape takes the data as RAW_DATA or HISTORY_DATA, not saveAs=%s", options.saveAs->name);
        return false;
    }

    // FileWriterImpl.updateCurTime resets the session of the composer for each new file of a split tape, from the
    // first one on, and BlobQTPComposer has no session to reset: QD fails a split blob tape at its first record.
    if (options.split != 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "A blob tape cannot be split: QD fails it at its first record (BlobQTPComposer.resetSession)");
        return false;
    }

    encoderConfig.blobSymbol = options.blobSymbol;
    encoderConfig.blobSymbolSize = options.blobSymbolSize;
    return true;
}

// Opens a binary tape: its encoder and its sink. The options must live as long as the encoder (it keeps opt).
bool openBinaryTape(const char *path, Options &options, TapeTime time, const scheme::Record *records,
                    std::int32_t recordCount, const WriterConfig &config, std::int64_t (*clock)(), FileSink &sink,
                    BinaryEncoder &encoder, Error &error) {
    SinkConfig sinkConfig;
    FreeOnExit tmpDir{nullptr};
    FreeOnExit timePath{nullptr};

    if (!sinkConfigOf(path, options, time, config, clock, sinkConfig, tmpDir, timePath, error)) {
        return false;
    }

    // TapeConnector: opt is the supported set of QD ("hs") unless given.
    BinaryEncoder::Config encoderConfig;
    encoderConfig.time = time;
    encoderConfig.opt = options.optGiven ? options.opt : "hs";
    encoderConfig.saveAs = options.saveAs;
    encoderConfig.records = records;
    encoderConfig.recordCount = recordCount;
    encoderConfig.output = Output{&sink, &writeToSink};
    encoderConfig.clock = clock;
    encoderConfig.timeMarks = sink.timeMarks();

    if (options.split != 0) {
        encoderConfig.split = options.split;
        encoderConfig.files = sink.splitCalls();
        sinkConfig.idleCloseContext = &encoder;
        sinkConfig.idleClose = &idleCloseEncoder;
    }

    // The record and the symbol of a blob point into the address: the encoder keeps the record by its number and the
    // symbol encoded, in memory of its own.
    if (options.format == Format::BLOB && !blobConfigOf(options, records, recordCount, encoderConfig, error)) {
        return false;
    }

    options.blobRecord = nullptr;
    options.blobRecordSize = 0;
    options.blobSymbol = nullptr;
    options.blobSymbolSize = 0;

    if (!encoder.init(encoderConfig, error)) {
        return false;
    }

    return sink.open(path, sinkConfig, error);
}

// Opens a text tape: its encoder and its sink, whose file thread formats the frames of the records with the encoder (it
// owns the encoder once the sink is open). The options must live as long as the encoder (it keeps opt).
bool openTextTape(const char *path, Options &options, TapeTime time, const scheme::Record *records,
                  std::int32_t recordCount, const WriterConfig &config, std::int64_t (*clock)(), FileSink &sink,
                  TextEncoder &encoder, Error &error) {
    SinkConfig sinkConfig;
    FreeOnExit tmpDir{nullptr};
    FreeOnExit timePath{nullptr};

    if (!sinkConfigOf(path, options, time, config, clock, sinkConfig, tmpDir, timePath, error)) {
        return false;
    }

    // TapeConnector: opt is the supported set of QD ("hs") unless given.
    TextEncoder::Config encoderConfig;
    encoderConfig.csv = options.format == Format::CSV;
    encoderConfig.time = time;
    encoderConfig.opt = options.optGiven ? options.opt : "hs";
    encoderConfig.saveAs = options.saveAs;
    encoderConfig.records = records;
    encoderConfig.recordCount = recordCount;
    encoderConfig.output = sink.formattedOutput();
    encoderConfig.reallocate = config.reallocate;
    encoderConfig.timeMarks = sink.formattedTimeMarks();

    if (options.split != 0) {
        encoderConfig.split = options.split;
        encoderConfig.files = sink.textSplitCalls();
    }

    if (!encoder.init(encoderConfig, error)) {
        return false;
    }

    sinkConfig.encoder = &encoder;
    return sink.open(path, sinkConfig, error);
}

// A part of an address as openParts() parses it: its text (NUL-terminated, with its options), the file name or
// host:port, and its options.
struct ParsedPart {
    char *text = nullptr;
    char *path = nullptr;
    Options options;
};

struct ParsedParts {
    ParsedPart *parts = nullptr;
    std::size_t count = 0;

    ~ParsedParts() {
        for (std::size_t i = 0; i < count; i++) {
            std::free(parts[i].text);
            std::free(parts[i].path);
        }

        std::free(parts);
    }
};

} // namespace

/// A tape of a writer of several parts other than its own one (that one is in the writer): a binary tape with its
/// encoder, or a text tape whose file thread formats the frames of the writer with its text encoder.
struct TapePart {
    Options options;
    TapeTime time = TapeTime::MESSAGE;
    bool text = false;
    FileSink sink;
    BinaryEncoder encoder;
    TextEncoder textEncoder;
};

Writer *Writer::open(const char *address, Error &error, const WriterConfig *config, const SchemeBuilder *scheme) {
    RawArray<AddressPart> list;

    if (!splitAddress(address, list, error)) {
        return nullptr;
    }

    void *memory = std::malloc(sizeof(Writer));

    if (memory == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a writer");
        return nullptr;
    }

    const WriterConfig defaults;
    auto *writer = new (memory, InPlace{}) Writer();

    // The writer keeps its own copy of a scheme built at run time: the scheme may change or go after the open.
    if (scheme != nullptr && !scheme->freeze(writer->ownedScheme_, error)) {
        release(writer);
        return nullptr;
    }

    if (!writer->openParts(list, config != nullptr ? *config : defaults, scheme != nullptr, error)) {
        writer->abandonOpen();
        release(writer);
        return nullptr;
    }

    return writer;
}

bool Writer::openParts(const RawArray<AddressPart> &list, const WriterConfig &config, bool runtimeScheme,
                       Error &error) {
    // All the parts are parsed and checked before any of them opens a file or a port.
    const std::size_t count = list.size();
    ParsedParts parsed;
    void *memory = std::malloc(count * sizeof(ParsedPart));
    parts_ = static_cast<Part *>(std::calloc(count, sizeof(Part)));

    if (memory == nullptr || parts_ == nullptr) {
        std::free(memory);
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a writer");
        return false;
    }

    parsed.parts = static_cast<ParsedPart *>(memory);
    partCount_ = static_cast<int32_t>(count);
    std::size_t firstTape = count;
    std::size_t firstText = count;
    const ParsedPart *bidAskTimeGiven = nullptr;

    for (std::size_t i = 0; i < count; i++) {
        ParsedPart &part = *new (&parsed.parts[i], InPlace{}) ParsedPart();
        parsed.count = i + 1;
        part.text = static_cast<char *>(std::malloc(list[i].size + 1));

        if (part.text == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the address");
            return false;
        }

        std::memcpy(part.text, list[i].begin, list[i].size);
        part.text[list[i].size] = '\0';
        const bool network = kindOf(list[i]) == AddressPartKind::NETWORK;

        if (!parseAddress(part.text, part.path, part.options, error, network)) {
            return false;
        }

        if (network) {
            parts_[i].kind = part.path[0] == ':' ? DXFG_V4_QTP_PART_LISTEN : DXFG_V4_QTP_PART_CONNECT;
        } else {
            parts_[i].kind = DXFG_V4_QTP_PART_TAPE;

            if (firstText == count && isTextFormat(part.options.format)) {
                firstText = i;
            }

            if (firstTape == count) {
                firstTape = i;
            } else if ((tapeTimeOf(part.options) == TapeTime::FIELD) !=
                       (tapeTimeOf(parsed.parts[firstTape].options) == TapeTime::FIELD)) {
                // time=field adds the time fields to the fields of a writer: its tapes agree on them.
                error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                          "time=field must be given to all the tapes of the address or to none: %s", part.text);
                return false;
            }
        }

        if (part.options.bidAskTimeGiven) {
            if (runtimeScheme) {
                // The scheme of the caller has its own types; dxscheme.bat picks a variant of the default one.
                error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                          "The option dxscheme.bat selects a variant of the default scheme: a writer opened with a "
                          "scheme writes the serial types of that scheme: %s",
                          part.text);
                return false;
            }

            if (bidAskTimeGiven != nullptr && bidAskTimeGiven->options.bidAskTime != part.options.bidAskTime) {
                error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                          "The parts of the address give different dxscheme.bat: %s and %s", bidAskTimeGiven->text,
                          part.text);
                return false;
            }

            bidAskTimeGiven = &part;
        }
    }

    // dxscheme.bat belongs to the writer: the scheme of all its parts.
    const scheme::BidAskTime bidAskTime =
        bidAskTimeGiven != nullptr ? bidAskTimeGiven->options.bidAskTime : scheme::BidAskTime::SECONDS;

    for (std::size_t i = 0; i < count; i++) {
        parsed.parts[i].options.bidAskTime = bidAskTime;
    }

    // The binary form of Profile.Shares, which the writer stages once for all its binary consumers: divided by 1000 for
    // binary tapes and network parts (BinaryRecordDesc), as it is for blob tapes (BlobQTPComposer), so a blob tape of
    // Profile cannot share a writer with them.
    const ParsedPart *profileBlob = nullptr;
    bool sharesDivided = false;
    bool anyBlob = false;

    for (std::size_t i = 0; i < count; i++) {
        const Options &options = parsed.parts[i].options;

        if (parts_[i].kind != DXFG_V4_QTP_PART_TAPE || options.format == Format::BINARY) {
            sharesDivided = true;
        } else if (options.format == Format::BLOB) {
            anyBlob = true;

            if (Span{options.blobRecord, options.blobRecordSize}.is("Profile")) {
                profileBlob = &parsed.parts[i];
            }
        }
    }

    if (profileBlob != nullptr && sharesDivided) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "A blob tape of Profile writes the field Shares as it is, and a binary tape or a network part divides "
                  "it by 1000: write them with different writers: %s",
                  profileBlob->text);
        return false;
    }

    rawShares_ = anyBlob && !sharesDivided;

    // The scheme of the writer: the one built at run time (frozen by open()), else the default one.
    if (runtimeScheme) {
        scheme_ = ownedScheme_.records;
        schemeCount_ = ownedScheme_.recordCount;
    } else {
        scheme_ = scheme::recordsOf(bidAskTime);
        schemeCount_ = scheme::RECORD_COUNT;
    }

    // The network parts open first: a port in use fails the open before any tape creates its file.
    bool anyNet = false;

    for (std::size_t i = 0; i < count; i++) {
        if (parts_[i].kind == DXFG_V4_QTP_PART_TAPE) {
            continue;
        }

        void *netMemory = std::malloc(sizeof(NetPart));

        if (netMemory == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a network part of the writer");
            return false;
        }

        NetPart *net = new (netMemory, InPlace{}) NetPart();
        parts_[i].net = net;
        NetPartConfig netConfig;
        netConfig.address = parsed.parts[i].path;
        netConfig.records = scheme_;
        netConfig.recordCount = schemeCount_;

        if (parsed.parts[i].options.bufferSize != 0) {
            netConfig.bufferSize = parsed.parts[i].options.bufferSize;
        }

        if (config.netTiming != nullptr) {
            netConfig.timing = *config.netTiming;
        }

        if (!net->open(netConfig, error)) {
            return false;
        }

        anyNet = true;
    }

    // The writer's own tape: the first text tape, so that the writer takes the calls as for text when it has one, else
    // the first tape; a writer of network parts only has none.
    const std::size_t ownTape = firstText != count ? firstText : firstTape;
    hasTape_ = ownTape != count;
    fanOut_ = count > 1 || !hasTape_;
    binaryParts_ = anyNet;

    if (!init(hasTape_ ? parsed.parts[ownTape].path : nullptr, parsed.parts[hasTape_ ? ownTape : 0].options, config,
              error)) {
        return false;
    }

    // A peer may keep REMOVE_EVENT (opt=hs): such records go to it in the form of the flag.
    removeEvent_ = anyNet ? qd::REMOVE_EVENT : hasTape_ && binary_ ? encoder_.recordFlags(qd::REMOVE_EVENT) : 0;
    anySplit_ = hasTape_ && options_.split != 0;

    for (std::size_t i = 0; i < count; i++) {
        if (i == ownTape || parts_[i].kind != DXFG_V4_QTP_PART_TAPE) {
            continue;
        }

        void *tapeMemory = std::malloc(sizeof(TapePart));

        if (tapeMemory == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a tape of the writer");
            return false;
        }

        TapePart *tape = new (tapeMemory, InPlace{}) TapePart();
        parts_[i].tape = tape;
        tape->options = parsed.parts[i].options;
        tape->time = tapeTimeOf(tape->options);
        tape->text = isTextFormat(tape->options.format);

        if (tape->text) {
            if (!openTextTape(parsed.parts[i].path, tape->options, tape->time, scheme_, schemeCount_, config, clock_,
                              tape->sink, tape->textEncoder, error)) {
                return false;
            }

            textClock_ = textClock_ || tape->time != TapeTime::NONE;
        } else {
            if (!openBinaryTape(parsed.parts[i].path, tape->options, tape->time, scheme_, schemeCount_, config, clock_,
                                tape->sink, tape->encoder, error)) {
                return false;
            }

            removeEvent_ |= tape->encoder.recordFlags(qd::REMOVE_EVENT);
            binaryParts_ = true;
        }

        anySplit_ = anySplit_ || tape->options.split != 0;
    }

    // A split tape starts between batches: its first record enters the batch.
    if (anySplit_) {
        state_ = State::OUTSIDE_BATCH;
    }

    return true;
}

void Writer::abandonOpen() {
    // The tapes that opened before the failure are not finished: their files stay as a failed open of one tape leaves
    // its file (a temporary one is deleted). The network parts close as usual: none has a peer yet to linger for.
    anySplit_ = false;
    sink_.abandon();

    for (int32_t i = 0; parts_ != nullptr && i < partCount_; i++) {
        if (TapePart *tape = parts_[i].tape; tape != nullptr) {
            tape->sink.abandon();
        }
    }
}

bool Writer::init(const char *path, const Options &options, const WriterConfig &config, Error &error) {
    options_ = options;
    binary_ = !isTextFormat(options.format);
    // A writer without a tape has no time fields.
    time_ = path != nullptr ? tapeTimeOf(options) : TapeTime::NONE;

    // The fields of each record for the writer: the virtual ones, the fields of the record and the end.
    const auto virtualCount = static_cast<std::size_t>(virtualFieldCount());
    const auto recordCount = static_cast<std::size_t>(schemeCount_);
    std::size_t fieldCount = 0;
    std::size_t maxFieldCount = 0;

    for (std::size_t record = 0; record < recordCount; record++) {
        const auto count = static_cast<std::size_t>(scheme_[record].fieldCount);
        fieldCount += virtualCount + count + 1;
        maxFieldCount = count > maxFieldCount ? count : maxFieldCount;
    }

    recordCount_ = static_cast<std::uint32_t>(recordCount);
    maxFieldEnd_ = virtualCount + maxFieldCount;
    tables_ = std::malloc(recordCount * sizeof(RecordInfo) + fieldCount * sizeof(FieldInfo));
    values_ = static_cast<int64_t *>(std::calloc(maxFieldEnd_ + 1, sizeof(int64_t)));
    stringOffsets_ = static_cast<std::size_t *>(std::calloc(maxFieldEnd_ + 1, sizeof(std::size_t)));
    stringSizes_ = static_cast<std::size_t *>(std::calloc(maxFieldEnd_ + 1, sizeof(std::size_t)));
    stageCapacity_ = 1 + encoding::MAX_COMPACT_INT + FAST_SYMBOL_SIZE +
                     encoding::MAX_COMPACT_LONG * (maxFieldEnd_ + 1) + STAGE_TAIL;
    stage_ = static_cast<unsigned char *>(std::malloc(stageCapacity_));

    if (tables_ == nullptr || values_ == nullptr || stringOffsets_ == nullptr || stringSizes_ == nullptr ||
        stage_ == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a writer");
        return false;
    }

    auto *records = static_cast<RecordInfo *>(tables_);
    auto *fields = reinterpret_cast<FieldInfo *>(records + recordCount);
    std::size_t next = 0;

    for (std::size_t record = 0; record < recordCount; record++) {
        const scheme::Record &found = scheme_[record];
        records[record].fieldStart = static_cast<std::uint32_t>(next);
        records[record].fieldEnd = static_cast<std::uint16_t>(virtualCount + static_cast<std::size_t>(found.fieldCount));
        records[record].eventFieldEnd =
            static_cast<std::uint16_t>(virtualCount + static_cast<std::size_t>(found.eventFieldCount));

        for (std::size_t i = 0; i < virtualCount; i++) {
            fields[next++] = FieldInfo{Kind::VIRTUAL, SET_INT};
        }

        for (int32_t i = 0; i < found.fieldCount; i++) {
            switch (found.fields[i].serialType) {
            case qd::UTF_CHAR:
                fields[next++] = FieldInfo{Kind::UTF_CHAR, SET_INT | SET_STRING};
                break;
            case qd::UTF_CHAR_ARRAY:
                fields[next++] = FieldInfo{Kind::CHAR_ARRAY, SET_STRING};
                break;
            case qd::SERIAL_OBJECT:
                fields[next++] = FieldInfo{Kind::BYTE_ARRAY, SET_BYTES};
                break;
            case qd::SHORT_STRING:
                fields[next++] = FieldInfo{Kind::SHORT_STRING, SET_INT | SET_STRING};
                break;
            case qd::WIDE_DECIMAL:
                fields[next++] = FieldInfo{Kind::NUMBER, SET_LONG | SET_WIDE_DECIMAL};
                break;
            case qd::LONG:
            case qd::TIME_MILLIS:
                fields[next++] = FieldInfo{Kind::NUMBER, SET_LONG};
                break;
            case qd::DECIMAL:
                // BinaryRecordDesc of QD: the field Shares of the record Profile, by these names, goes into the
                // binary form divided by 1000 (that of a binary tape, also of the binary parts of a writer with a
                // text tape); a text tape and a blob tape take the value as it is.
                fields[next++] = FieldInfo{!rawShares_ && std::strcmp(found.name, "Profile") == 0 &&
                                                   std::strcmp(found.fields[i].name, "Shares") == 0
                                               ? Kind::SHARES
                                               : Kind::NUMBER,
                                           SET_INT | SET_DECIMAL};
                break;
            default:
                fields[next++] = FieldInfo{Kind::NUMBER, SET_INT};
                break;
            }
        }

        fields[next++] = FieldInfo{Kind::NUMBER, 0};
    }

    records_ = records;
    fieldInfo_ = fields;
    clock_ = config.clock != nullptr ? config.clock : &wallClockMillis;
    reallocate_ = config.reallocate;

    if (path == nullptr) {
        return true;
    }

    if (binary_) {
        return openBinaryTape(path, options_, time_, scheme_, schemeCount_, config, clock_, sink_, encoder_, error);
    }

    // The text format: the records go to the file thread as frames, and it formats them with the encoder.
    textClock_ = time_ != TapeTime::NONE;
    textRecords_ = static_cast<unsigned char *>(std::calloc(recordCount, 1));
    frameSlots_ = static_cast<int64_t *>(std::malloc((maxFieldCount + 1) * sizeof(int64_t)));

    if (textRecords_ == nullptr || frameSlots_ == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a writer");
        return false;
    }

    for (std::size_t record = 0; record < recordCount; record++) {
        const scheme::Record &found = scheme_[record];

        for (int32_t i = 0; i < found.fieldCount; i++) {
            if (found.fields[i].serialType == qd::UTF_CHAR_ARRAY) {
                textRecords_[record] |= TEXT_HAS_STRINGS;
            } else if (found.fields[i].serialType == qd::SERIAL_OBJECT) {
                textRecords_[record] |= TEXT_HAS_BYTES;
            }
        }
    }

    return openTextTape(path, options_, time_, scheme_, schemeCount_, config, clock_, sink_, textEncoder_, error);
}

Writer::~Writer() {
    // The file thread uses the text encoder, a member destroyed before the sink: it stops first. So do the threads of
    // the other parts.
    Error ignored;
    sink_.close(ignored);

    for (int32_t i = 0; i < partCount_; i++) {
        if (TapePart *tape = parts_[i].tape; tape != nullptr) {
            tape->sink.close(ignored);
            tape->TapePart::~TapePart();
            std::free(tape);
        }

        if (NetPart *net = parts_[i].net; net != nullptr) {
            net->NetPart::~NetPart();
            std::free(net);
        }
    }

    std::free(parts_);
    std::free(stage_);
    std::free(values_);
    std::free(stringOffsets_);
    std::free(stringSizes_);
    std::free(tables_);
    std::free(textRecords_);
    std::free(frameSlots_);
    std::free(binaryStage_);
    // Last: the parts and encoders above point into the scheme.
    std::free(ownedScheme_.block);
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

int32_t Writer::fail(int32_t code, const char *format, ...) {
    // An error of the file or of the file thread stays: it is the reason why the writer cannot write anymore.
    if (!fileFailed_) {
        va_list arguments;
        va_start(arguments, format);
        error_.setV(code, format, arguments);
        va_end(arguments);
    }

    return DXFG_EXECUTE_FAIL;
}

void Writer::leaveRecord(State state) {
    state_ = state;
    next_ = NO_FIELD;
    direct_ = false;
}

bool Writer::checkIo() {
    if (state_ == State::FAILED) {
        return false;
    }

    if (sink_.failed()) {
        sink_.copyError(error_);
        fileFailed_ = true;
        leaveRecord(State::FAILED);
        return false;
    }

    return !fanOut_ || !extraTapeFailed();
}

bool Writer::extraTapeFailed() {
    for (int32_t i = 0; i < partCount_; i++) {
        TapePart *tape = parts_[i].tape;

        if (tape != nullptr && tape->sink.failed()) {
            tape->sink.copyError(error_);
            fileFailed_ = true;
            leaveRecord(State::FAILED);
            return true;
        }
    }

    return false;
}

int32_t Writer::writeParts(const EncodedRecord &record) {
    return writeOtherParts(record, !hasTape_ || encoder_.writeRecord(record));
}

int32_t Writer::writeOtherParts(const EncodedRecord &record, bool encoded) {
    // Each part takes the record, also after another one has no memory for it; the text tapes have its frame.
    for (int32_t i = 0; i < partCount_; i++) {
        const Part &part = parts_[i];

        if (part.net != nullptr) {
            part.net->push(record);
        } else if (part.tape != nullptr && !part.tape->text) {
            encoded = part.tape->encoder.writeRecord(record) && encoded;
        }
    }

    if (extraTapeFailed()) {
        return DXFG_EXECUTE_FAIL;
    }

    return encoded ? DXFG_TAPE_SUCCESS : failEncode();
}

void Writer::enterBatches() {
    // A split tape: the batch takes the side of the caller from the idle close of the file thread.
    if (hasTape_ && options_.split != 0 && sink_.isOpen()) {
        sink_.enterBatch();
    }

    for (int32_t i = 0; i < partCount_; i++) {
        TapePart *tape = parts_[i].tape;

        if (tape != nullptr && tape->options.split != 0 && tape->sink.isOpen()) {
            tape->sink.enterBatch();
        }
    }
}

bool Writer::partStatus(int32_t part, dxfg_v4_qtp_part_status_t &status) const {
    if (part < 0 || part >= partCount_) {
        return false;
    }

    const Part &found = parts_[part];
    status = dxfg_v4_qtp_part_status_t{};
    status.kind = found.kind;

    if (found.net == nullptr) {
        status.state = DXFG_V4_QTP_PART_STATE_OPEN;
        return true;
    }

    const NetPartCounters counters = found.net->counters();
    status.state = static_cast<int32_t>(found.net->state());
    status.port = found.kind == DXFG_V4_QTP_PART_LISTEN ? found.net->port() : 0;
    status.sent = static_cast<int64_t>(counters.sent);
    status.conflated = static_cast<int64_t>(counters.conflated);
    status.dropped_no_connection = static_cast<int64_t>(counters.droppedNoConnection);
    status.dropped_pressure = static_cast<int64_t>(counters.droppedPressure);
    status.filtered = static_cast<int64_t>(counters.filtered);
    status.reconnects = static_cast<int64_t>(counters.reconnects);
    status.conflation_table_size = static_cast<int64_t>(counters.conflationTableSize);
    return true;
}

bool Writer::partError(int32_t part, Error &error) const {
    if (part < 0 || part >= partCount_) {
        return false;
    }

    if (parts_[part].net == nullptr || !parts_[part].net->lastError(error)) {
        error.clear();
    }

    return true;
}

int32_t Writer::checkCall(const char *call, bool inRecord) {
    if (state_ == State::CLOSED) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_STATE, "Cannot %s: the writer is closed", call);
    }

    if (!checkIo()) {
        return DXFG_EXECUTE_FAIL;
    }

    if (inRecord && state_ != State::IN_RECORD) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_STATE, "Cannot %s: no record is open", call);
    }

    if (!inRecord && state_ == State::IN_RECORD) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_STATE, "Cannot %s: a record is open, end it first", call);
        return failRecord();
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::failRecord() {
    // The first error inside a record is the one that its end returns; the rest of the record takes the slow path.
    if (!recordFailed_) {
        recordFailed_ = true;
        recordError_ = error_;
    }

    next_ = NO_FIELD;
    direct_ = false;
    return DXFG_EXECUTE_FAIL;
}

int32_t Writer::failEncode() {
    return fail(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory to encode a record of %s", scheme_[record_].name);
}

void Writer::closeParts(bool &failed) {
    // The other tapes, as the own one: each that has not failed is finished; the first error of a close is kept.
    Error ioError;

    for (int32_t i = 0; i < partCount_; i++) {
        TapePart *tape = parts_[i].tape;

        if (tape == nullptr) {
            continue;
        }

        if (tape->sink.isOpen() && !tape->sink.failed()) {
            if (tape->text) {
                tape->sink.putByte(frames::FINISH);
            } else {
                tape->encoder.finish();
            }
        }

        if (!tape->sink.close(ioError) && !failed) {
            error_ = ioError;
            failed = true;
        }
    }

    // The network parts last, with one linger for all: each sends what it holds until the same time.
    std::int64_t deadline = 0;
    bool hasDeadline = false;

    for (int32_t i = 0; i < partCount_; i++) {
        if (NetPart *net = parts_[i].net; net != nullptr) {
            if (!hasDeadline) {
                deadline = monotonicMillis() + net->lingerMillis();
                hasDeadline = true;
            }

            net->close(deadline);
        }
    }
}

int32_t Writer::close() {
    if (state_ == State::CLOSED) {
        return closeResult_;
    }

    const bool discarded = state_ == State::IN_RECORD;

    // A split tape: the close takes the side of the caller from the idle close of the file thread.
    if (anySplit_) {
        enterBatches();
    }

    // The error of a file thread that has failed; a tape whose sink has not failed is finished. A writer whose open
    // failed (release() closes it) has no sink to finish: its buffers do not exist.
    checkIo();

    if (hasTape_ && sink_.isOpen() && !sink_.failed()) {
        if (binary_) {
            encoder_.finish();
        } else {
            sink_.putByte(frames::FINISH);
        }
    }

    Error ioError;
    bool failed = !sink_.close(ioError);

    if (failed) {
        error_ = ioError;
    }

    if (fanOut_) {
        closeParts(failed);
    }

    leaveRecord(State::CLOSED);

    if (failed) {
        fileFailed_ = true;
        closeResult_ = DXFG_EXECUTE_FAIL;
    } else {
        closeResult_ = discarded ? DXFG_V4_TAPE_RECORD_DISCARDED : DXFG_EXECUTE_SUCCESSFULLY;
    }

    return closeResult_;
}

int32_t Writer::getRecordCount(int32_t *count) {
    if (count == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The result must not be NULL");
    }

    *count = schemeCount_;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::getRecordName(int32_t record, const char **name) {
    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (name == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The result must not be NULL");
    }

    *name = scheme_[record].name;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::findRecord(const char *name, int32_t *record) {
    if (name == nullptr || record == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The name of the record and the result must not be NULL");
    }

    for (int32_t i = 0; i < schemeCount_; i++) {
        if (std::strcmp(scheme_[i].name, name) == 0) {
            *record = i;
            return DXFG_EXECUTE_SUCCESSFULLY;
        }
    }

    return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The scheme of the writer has no record %s", name);
}

int32_t Writer::getFieldCount(int32_t record, int32_t *count) {
    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (count == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The result must not be NULL");
    }

    *count = virtualFieldCount() + scheme_[record].fieldCount;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::getFieldName(int32_t record, int32_t field, const char **name) {
    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (name == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The result must not be NULL");
    }

    const scheme::Record &found = scheme_[record];
    const int32_t virtualCount = virtualFieldCount();

    if (field < 0 || field >= virtualCount + found.fieldCount) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The record %s has no field %d", found.name, field);
    }

    // The virtual fields of time=field: EventTime and EventSequence, as findField() takes them.
    if (field < virtualCount) {
        *name = field == 0 ? qd::EVENT_TIME : qd::EVENT_SEQUENCE;
    } else {
        *name = found.fields[field - virtualCount].name;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::findField(int32_t record, const char *name, int32_t *field) {
    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (name == nullptr || field == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The name of the field and the result must not be NULL");
    }

    const int32_t number = fieldNumber(record, name);

    if (number < 0) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The record %s has no field %s", scheme_[record].name,
                    name);
    }

    *field = number;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::findFields(int32_t record, const char *const *names, int32_t count, int32_t *fields) {
    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (count < 0) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Wrong number of the fields: %d", count);
    }

    if (count > 0 && (names == nullptr || fields == nullptr)) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The names of the fields and the results must not be NULL");
    }

    int32_t missing = -1;

    for (int32_t i = 0; i < count; i++) {
        fields[i] = names[i] != nullptr ? fieldNumber(record, names[i]) : -1;

        if (fields[i] < 0 && missing < 0) {
            missing = i;
        }
    }

    if (missing < 0) {
        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    const char *recordName = scheme_[record].name;

    if (names[missing] == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The name %d of the fields of %s is NULL", missing,
                    recordName);
    }

    return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The record %s has no field %s (the name %d)", recordName,
                names[missing], missing);
}

int32_t Writer::fieldSerialType(int32_t record, int32_t field, int32_t *serialType) {
    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (serialType == nullptr) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The result must not be NULL");
    }

    const scheme::Record &found = scheme_[record];
    const int32_t virtualCount = virtualFieldCount();

    if (field < 0 || field >= virtualCount + found.fieldCount) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The record %s has no field %d", found.name, field);
    }

    // The virtual fields of time=field: EventTime (the seconds of the time) and EventSequence.
    if (field < virtualCount) {
        *serialType = field == 0 ? qd::TIME_SECONDS : qd::SEQUENCE;
    } else {
        *serialType = found.fields[field - virtualCount].serialType;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::fieldNumber(int32_t record, const char *name) const {
    const scheme::Record &found = scheme_[record];
    const int32_t virtualCount = virtualFieldCount();

    if (virtualCount != 0 && std::strcmp(name, qd::EVENT_TIME) == 0) {
        return 0;
    }

    if (virtualCount != 0 && std::strcmp(name, qd::EVENT_SEQUENCE) == 0) {
        return 1;
    }

    for (int32_t i = 0; i < found.fieldCount; i++) {
        if (std::strcmp(name, found.fields[i].name) == 0) {
            return virtualCount + i;
        }
    }

    return -1;
}

bool Writer::reserveStage(std::size_t size) {
    // The room for the size asked and for the rest of the fields of a record, so that a set in order never checks.
    const std::size_t reserve = encoding::MAX_COMPACT_LONG * (maxFieldEnd_ + 1) + STAGE_TAIL;

    if (size > SIZE_MAX / 2 - reserve) {
        return false;
    }

    const std::size_t needed = size + reserve;

    if (needed <= stageCapacity_) {
        return true;
    }

    const std::size_t capacity = needed > stageCapacity_ * 2 ? needed : stageCapacity_ * 2;
    auto *grown = static_cast<unsigned char *>(reallocate(reallocate_, stage_, capacity));

    if (grown == nullptr) {
        return false;
    }

    stage_ = grown;
    stageCapacity_ = capacity;
    return true;
}

int32_t Writer::beginRecordSlow(int32_t record, const char *symbol, int32_t symbolLength, int32_t eventFlags,
                                int64_t timeMillis) {
    if (const int32_t result = checkCall("begin a record", false); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    if (state_ == State::OUTSIDE_BATCH) {
        enterBatches();
        state_ = State::IDLE;
    }

    if (record < 0 || record >= schemeCount_) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "There is no record %d", record);
    }

    if (!binary_ && (textRecords_[record] & TEXT_HAS_BYTES) != 0) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                    "The record %s has a SERIAL_OBJECT field, which the text and csv formats cannot write: write it "
                    "with a writer of binary and blob tapes and network parts only",
                    scheme_[record].name);
    }

    if (symbolLength < 0 || (symbol == nullptr && symbolLength > 0)) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Wrong symbol: %s with the length %d",
                    symbol == nullptr ? "NULL" : "a string", symbolLength);
    }

    const auto size = static_cast<std::size_t>(symbolLength);
    encoding::Utf16Measure measure;

    if (!encoding::measureUtf8(symbol, size, measure)) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The symbol is not valid UTF-8");
    }

    if (!binary_) {
        // The text format: the symbol as given (stageTextSymbol() takes only an ASCII one).
        if (!reserveStage(size)) {
            return fail(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a symbol of %zu bytes", size);
        }

        if (size != 0) {
            std::memcpy(stage_, symbol, size);
        }

        cipher_ = 0;
        stageSize_ = size;
        openRecord(record, eventFlags, timeMillis);
        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    // The symbol staged: its cipher, or FD, its length and its CESU-8 bytes.
    const int32_t cipher = encoding::pentaCipher(symbol, size);

    if (!reserveStage(cipher != 0 ? 0 : 1 + encoding::MAX_COMPACT_INT + measure.bytes)) {
        return fail(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a symbol of %zu bytes", size);
    }

    cipher_ = cipher;
    stageSize_ = 0;

    if (cipher == 0) {
        unsigned char *p = stage_;
        *p++ = 0xFD;
        p = encoding::putCompactInt(p, static_cast<int32_t>(measure.units));
        p = encoding::putCesu8(p, symbol, size);
        stageSize_ = static_cast<std::size_t>(p - stage_);
    }

    openRecord(record, eventFlags, timeMillis);
    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::prepareField(int32_t field, Setter setter, Kind &kind) {
    static constexpr const char *SETTERS[] = {"an int", "a long", "a WideDecimal", "a string", "a double", "bytes"};
    static constexpr std::uint8_t BITS[] = {SET_INT, SET_LONG, SET_WIDE_DECIMAL, SET_STRING,
                                            SET_WIDE_DECIMAL | SET_DECIMAL, SET_BYTES};

    if (const int32_t result = checkCall("set a field", true); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    const scheme::Record &record = scheme_[record_];
    const int32_t virtualCount = virtualFieldCount();

    if (field < 0 || static_cast<std::uint32_t>(field) >= fieldEnd_) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The record %s has no field %d", record.name, field);
        return failRecord();
    }

    const FieldInfo info = fields_[field];

    if ((info.setters & BITS[static_cast<int>(setter)]) == 0) {
        const char *name;
        int32_t serialType;

        if (field < virtualCount) {
            name = field == 0 ? qd::EVENT_TIME : qd::EVENT_SEQUENCE;
            serialType = field == 0 ? qd::TIME_SECONDS : qd::SEQUENCE;
        } else {
            name = record.fields[field - virtualCount].name;
            serialType = record.fields[field - virtualCount].serialType;
        }

        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The field %s.%s is %s: it cannot be set from %s", record.name, name,
             serialTypeName(serialType), SETTERS[static_cast<int>(setter)]);
        return failRecord();
    }

    kind = info.kind;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

void Writer::toStored() {
    if (!direct_) {
        return;
    }

    // The fields after the ones set in order are not set yet.
    for (auto i = static_cast<std::uint32_t>(next_); i < fieldEnd_; i++) {
        values_[i] = 0;
        stringOffsets_[i] = NULL_STRING;
    }

    direct_ = false;
    next_ = NO_FIELD;
}

int32_t Writer::storeValue(std::uint32_t field, int64_t value) {
    if (field < static_cast<std::uint32_t>(virtualFieldCount())) {
        (field == 0 ? eventTime_ : eventSequence_) = static_cast<int32_t>(value);
        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    if (field == next_) {
        unsigned char *p = stage_ + stageSize_;
        const Kind kind = fields_[field].kind;
        p = kind == Kind::UTF_CHAR ? encoding::putUtfChar(p, static_cast<std::uint32_t>(value))
            : kind == Kind::SHARES ? encoding::putCompactInt(p, decimal::decimalToShares(static_cast<int32_t>(value)))
                                   : encoding::putCompactLong(p, value);
        stageSize_ = static_cast<std::size_t>(p - stage_);
        next_ = field + 1;
    } else {
        toStored();
    }

    values_[field] = value;
    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::setSlow(int32_t field, int64_t value, Setter setter) {
    Kind kind = Kind::NUMBER;

    if (const int32_t result = prepareField(field, setter, kind); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    // BufferedOutput.writeUTFChar takes a code point.
    if (kind == Kind::UTF_CHAR && static_cast<std::uint64_t>(value) > encoding::MAX_CODE_POINT) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The value %d of a UTF_CHAR field is not a code point",
             static_cast<int32_t>(value));
        return failRecord();
    }

    return storeValue(static_cast<std::uint32_t>(field), value);
}

int32_t Writer::setDoubleSlow(int32_t field, double value) {
    Kind kind = Kind::NUMBER;

    if (const int32_t result = prepareField(field, Setter::DOUBLE, kind); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    // A DECIMAL field keeps its int sign-extended, as setInt() keeps it.
    const int64_t value64 = (fields_[field].setters & SET_WIDE_DECIMAL) != 0 ? decimal::composeWide(value)
                                                                             : decimal::composeDecimal(value);
    return storeValue(static_cast<std::uint32_t>(field), value64);
}

int32_t Writer::setString(int32_t field, const char *value, int32_t length) {
    Kind kind = Kind::NUMBER;

    if (const int32_t result = prepareField(field, Setter::STRING, kind); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    if (length < 0 || (value == nullptr && length > 0)) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Wrong string: %s with the length %d",
             value == nullptr ? "NULL" : "a string", length);
        return failRecord();
    }

    const auto size = static_cast<std::size_t>(length);
    const auto *bytes = reinterpret_cast<const unsigned char *>(value);
    encoding::Utf16Measure measure;

    if (!encoding::measureUtf8(value, size, measure)) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The string is not valid UTF-8");
        return failRecord();
    }

    const auto index = static_cast<std::uint32_t>(field);

    if (kind == Kind::UTF_CHAR) {
        // A char: the empty string is 0.
        uint32_t codePoint = 0;

        if (size != 0 && encoding::decodeUtf8(bytes, size, codePoint) != size) {
            fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "A UTF_CHAR field takes one char, not %zu", measure.units);
            return failRecord();
        }

        return storeValue(index, static_cast<int32_t>(codePoint));
    }

    if (kind == Kind::SHORT_STRING) {
        // ShortString.encode: up to 4 chars of 0..0xFF in an int, the zero chars skipped.
        uint32_t code = 0;
        std::size_t chars = 0;

        for (std::size_t i = 0; i < size; chars++) {
            uint32_t codePoint = 0;
            i += encoding::decodeUtf8(bytes + i, size - i, codePoint);

            if (codePoint > 0xFF || chars == 4) {
                fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                     "A SHORT_STRING field takes up to 4 chars from U+0000 to U+00FF");
                return failRecord();
            }

            if (codePoint != 0) {
                code = code << 8 | codePoint;
            }
        }

        return storeValue(index, static_cast<int32_t>(code));
    }

    // UTF_CHAR_ARRAY (IOUtil.writeCharArray): -1 for the null string of QD (NULL), else the length in UTF-16 units and
    // each unit as a UTF char, encoded now into the stage.
    const bool inOrder = index == next_;

    if (!inOrder) {
        toStored();
    }

    if (value == nullptr) {
        stringOffsets_[index] = NULL_STRING;

        if (inOrder) {
            stage_[stageSize_++] = qd::NULL_STRING_BYTE;
            next_ = index + 1;
        }

        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    if (!binary_) {
        // The text format: the string as given, which the TextEncoder takes by its offset.
        if (size > SIZE_MAX / 2 || !reserveStage(stageSize_ + size)) {
            fail(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a string of %zu bytes", size);
            return failRecord();
        }

        if (size != 0) {
            std::memcpy(stage_ + stageSize_, value, size);
        }

        stringOffsets_[index] = stageSize_;
        stringSizes_[index] = size;
        stageSize_ += size;

        if (inOrder) {
            next_ = index + 1;
        }

        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    if (measure.bytes > SIZE_MAX / 2 || !reserveStage(stageSize_ + encoding::MAX_COMPACT_INT + measure.bytes)) {
        fail(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a string of %zu bytes", size);
        return failRecord();
    }

    unsigned char *start = stage_ + stageSize_;
    unsigned char *p = encoding::putCompactInt(start, static_cast<int32_t>(measure.units));
    p = encoding::putCesu8(p, value, size);
    stringOffsets_[index] = stageSize_;
    stringSizes_[index] = static_cast<std::size_t>(p - start);
    stageSize_ = static_cast<std::size_t>(p - stage_);

    if (inOrder) {
        next_ = index + 1;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::setBytes(int32_t field, const void *data, int32_t size) {
    Kind kind = Kind::NUMBER;

    if (const int32_t result = prepareField(field, Setter::BYTES, kind); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    if (size < 0 || (data == nullptr && size > 0)) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Wrong bytes: %s with the size %d", data == nullptr ? "NULL" : "data",
             size);
        return failRecord();
    }

    // IOUtil.writeByteArray (ObjectSerializer.writeCompact of a Marshalled): -1 for the null object (NULL), else the
    // size and the bytes, encoded now into the stage. Only a binary tape gets here: a text one rejects the record.
    const auto index = static_cast<std::uint32_t>(field);
    const bool inOrder = index == next_;

    if (!inOrder) {
        toStored();
    }

    if (data == nullptr) {
        stringOffsets_[index] = NULL_STRING;

        if (inOrder) {
            stage_[stageSize_++] = qd::NULL_STRING_BYTE;
            next_ = index + 1;
        }

        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    const auto bytes = static_cast<std::size_t>(size);

    if (bytes > SIZE_MAX / 2 || !reserveStage(stageSize_ + encoding::MAX_COMPACT_INT + bytes)) {
        fail(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for %zu bytes of an object", bytes);
        return failRecord();
    }

    unsigned char *start = stage_ + stageSize_;
    unsigned char *p = encoding::putCompactInt(start, size);

    if (bytes != 0) {
        std::memcpy(p, data, bytes);
    }

    p += bytes;
    stringOffsets_[index] = stageSize_;
    stringSizes_[index] = static_cast<std::size_t>(p - start);
    stageSize_ = static_cast<std::size_t>(p - stage_);

    if (inOrder) {
        next_ = index + 1;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::endRecordSlow() {
    if (const int32_t result = checkCall("end a record", true); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    if (recordFailed_) {
        leaveRecord(State::IDLE);

        if (!fileFailed_) {
            error_ = recordError_;
        }

        return DXFG_EXECUTE_FAIL;
    }

    if (!binary_) {
        return writeText();
    }

    // The stored form (REMOVE_EVENT turns a record to it): the fields encoded at the end of the stage, after the
    // strings; BinaryRecordDesc.writeFields with REMOVE_EVENT keeps only the leading "Event..." fields and adds the
    // time of the record. The parts of a writer of several parts may differ in whether they keep REMOVE_EVENT: such a
    // record has both forms, all the fields and then those of REMOVE_EVENT.
    toStored();
    const bool removeEvent = (eventFlags_ & removeEvent_) != 0;
    const bool bothForms = removeEvent && fanOut_;
    const std::uint32_t end = removeEvent && !bothForms ? eventFieldEnd_ : fieldEnd_;
    const auto virtualCount = static_cast<std::uint32_t>(virtualFieldCount());
    std::size_t bound = encoding::MAX_COMPACT_LONG * (end + 1);

    for (std::uint32_t i = virtualCount; i < end; i++) {
        if (isArray(fields_[i].kind) && stringOffsets_[i] != NULL_STRING) {
            bound += stringSizes_[i];
        }
    }

    if (bothForms) {
        bound += encoding::MAX_COMPACT_LONG * (eventFieldEnd_ + 1);

        for (std::uint32_t i = virtualCount; i < eventFieldEnd_; i++) {
            if (isArray(fields_[i].kind) && stringOffsets_[i] != NULL_STRING) {
                bound += stringSizes_[i];
            }
        }
    }

    if (bound > SIZE_MAX / 2 - stageSize_ || !reserveStage(stageSize_ + bound)) {
        leaveRecord(State::IDLE);
        return failEncode();
    }

    const std::size_t fieldsStart = stageSize_;
    unsigned char *p = putStored(stage_ + fieldsStart, virtualCount, end);

    if (removeEvent && !bothForms) {
        p = putRecordTime(p, virtualCount);
    }

    if (!bothForms) {
        stageSize_ = static_cast<std::size_t>(p - stage_);
        return writeStaged(fieldsStart);
    }

    const auto fieldsEnd = static_cast<std::size_t>(p - stage_);
    p = putRecordTime(putStored(p, virtualCount, eventFieldEnd_), virtualCount);
    stageSize_ = static_cast<std::size_t>(p - stage_);
    return writeStaged(fieldsStart, fieldsEnd);
}

unsigned char *Writer::putStored(unsigned char *p, std::uint32_t begin, std::uint32_t end) const {
    for (std::uint32_t i = begin; i < end; i++) {
        switch (fields_[i].kind) {
        case Kind::UTF_CHAR:
            p = encoding::putUtfChar(p, static_cast<std::uint32_t>(values_[i]));
            break;
        case Kind::SHARES:
            p = encoding::putCompactInt(p, decimal::decimalToShares(static_cast<int32_t>(values_[i])));
            break;
        case Kind::CHAR_ARRAY:
        case Kind::BYTE_ARRAY:
            if (stringOffsets_[i] == NULL_STRING) {
                *p++ = qd::NULL_STRING_BYTE;
            } else {
                std::memcpy(p, stage_ + stringOffsets_[i], stringSizes_[i]);
                p += stringSizes_[i];
            }
            break;
        default:
            p = encoding::putCompactLong(p, values_[i]);
            break;
        }
    }

    return p;
}

unsigned char *Writer::putRecordTime(unsigned char *p, std::uint32_t virtualCount) const {
    const int64_t *values = values_ + virtualCount;
    return encoding::putCompactLong(p, recordTime(scheme_[record_], [values](int32_t i) { return values[i]; }));
}

int32_t Writer::writeText() {
    // The fields after the ones set in order: 0 and null strings. The bytes that the setters staged in order are not
    // used: the frame takes the values and the strings by field (text_frames.hpp).
    toStored();
    leaveRecord(State::IDLE);
    const auto virtualCount = static_cast<std::size_t>(virtualFieldCount());
    const std::size_t fieldCount = fieldEnd_ - virtualCount;
    const bool hasStrings = (textRecords_[record_] & TEXT_HAS_STRINGS) != 0;
    std::size_t stringBytes = 0;

    if (hasStrings) {
        for (std::size_t i = virtualCount; i < fieldEnd_; i++) {
            if (fields_[i].kind == Kind::CHAR_ARRAY && stringOffsets_[i] != NULL_STRING) {
                stringBytes += stringSizes_[i];
            }
        }
    }

    const int64_t timeSequence = eventTimeSequence();
    const std::size_t size = frames::recordSize(fieldStart_, fieldCount, stringBytes);

    // The clock as the encoder will read it: the time of the last record with one, else a sample of the wall clock
    // (FileWriterImpl.updateCurTime), taken for each batch and again after some bytes of a long batch.
    if (timeSequence != 0) {
        lastIncomingTime_ = encoding::millisOfTimeSequence(timeSequence);
    }

    if (lastIncomingTime_ == 0 && textClock_ && (needsSample_ || sinceSample_ >= CLOCK_SAMPLE_BYTES)) {
        sampleClock();
    }

    sinceSample_ += size;
    batchHasRecords_ = true;
    unsigned char header[frames::RECORD_HEADER];
    unsigned char *frame = sink_.reserve(size);
    frames::storeRecordHeader(frame != nullptr ? frame : header, size, record_, eventFlags_, timeSequence, fieldStart_);

    if (frame == nullptr) {
        // No room in the buffer for the whole frame (or the file thread has failed): piece by piece.
        writeTextSlow(sink_, header, fieldCount, virtualCount);
        return DXFG_TAPE_LIKELY(!fanOut_) ? DXFG_TAPE_SUCCESS : writeTextParts(nullptr, 0, header);
    }

    std::memcpy(frame + frames::RECORD_HEADER, stage_, fieldStart_);
    unsigned char *slots = frame + frames::slotsAt(fieldStart_);
    std::memcpy(slots, values_ + virtualCount, fieldCount * frames::SLOT_SIZE);

    if (hasStrings) {
        unsigned char *strings = slots + fieldCount * frames::SLOT_SIZE;

        for (std::size_t i = virtualCount; i < fieldEnd_; i++) {
            if (fields_[i].kind != Kind::CHAR_ARRAY) {
                continue;
            }

            unsigned char *slot = slots + (i - virtualCount) * frames::SLOT_SIZE;

            if (stringOffsets_[i] == NULL_STRING) {
                frames::store<std::uint64_t>(slot, frames::NULL_STRING);
            } else {
                frames::store<std::uint64_t>(slot, stringSizes_[i]);
                std::memcpy(strings, stage_ + stringOffsets_[i], stringSizes_[i]);
                strings += stringSizes_[i];
            }
        }
    }

    if (DXFG_TAPE_LIKELY(!fanOut_)) {
        sink_.commit(size);
        return DXFG_TAPE_SUCCESS;
    }

    // The frame goes to the other parts before the commit hands it over with a full buffer.
    const int32_t result = writeTextParts(frame, size, nullptr);
    sink_.commit(size);
    return result;
}

int32_t Writer::writeTextParts(const unsigned char *frame, std::size_t size, const unsigned char *header) {
    // The other text tapes take the frame of the record: whole as the buffer of the own tape has it, else (frame is
    // NULL) piece by piece after the header. The binary tapes and the network parts take its binary form.
    for (int32_t i = 0; i < partCount_; i++) {
        if (TapePart *tape = parts_[i].tape; tape != nullptr && tape->text) {
            if (frame != nullptr) {
                tape->sink.write(frame, size);
            } else {
                const auto virtualCount = static_cast<std::size_t>(virtualFieldCount());
                writeTextSlow(tape->sink, header, fieldEnd_ - virtualCount, virtualCount);
            }
        }
    }

    if (binaryParts_) {
        return writeBinaryParts();
    }

    return extraTapeFailed() ? DXFG_EXECUTE_FAIL : DXFG_TAPE_SUCCESS;
}

void Writer::writeTextSlow(FileSink &sink, const unsigned char *header, std::size_t fieldCount,
                           std::size_t virtualCount) {
    sink.write(header, frames::RECORD_HEADER);
    sink.write(stage_, fieldStart_);
    // The slots as writeText() puts them into the buffer.
    auto *const slots = reinterpret_cast<unsigned char *>(frameSlots_);
    std::memcpy(slots, values_ + virtualCount, fieldCount * frames::SLOT_SIZE);

    for (std::size_t i = virtualCount; i < fieldEnd_; i++) {
        if (fields_[i].kind == Kind::CHAR_ARRAY) {
            const std::uint64_t slot = stringOffsets_[i] == NULL_STRING ? frames::NULL_STRING : stringSizes_[i];
            frames::store<std::uint64_t>(slots + (i - virtualCount) * frames::SLOT_SIZE, slot);
        }
    }

    sink.write(slots, fieldCount * frames::SLOT_SIZE);

    for (std::size_t i = virtualCount; i < fieldEnd_; i++) {
        if (fields_[i].kind == Kind::CHAR_ARRAY && stringOffsets_[i] != NULL_STRING) {
            sink.write(stage_ + stringOffsets_[i], stringSizes_[i]);
        }
    }
}

int32_t Writer::writeBinaryParts() {
    // The binary form of the record from its values, as endRecordSlow() encodes the stored form of a binary tape: the
    // symbol (its cipher, or FD, its length in UTF-16 units and its CESU-8 bytes), then the fields with each string as
    // its length and its CESU-8 bytes. A record of REMOVE_EVENT that a part keeps has both forms.
    const auto virtualCount = static_cast<std::uint32_t>(virtualFieldCount());
    const auto *symbol = reinterpret_cast<const char *>(stage_);
    const int32_t cipher = encoding::pentaCipher(symbol, fieldStart_);
    encoding::Utf16Measure symbolMeasure;

    if (cipher == 0) {
        encoding::measureUtf8(symbol, fieldStart_, symbolMeasure); // checked by the begin of the record
    }

    const bool removeEvent = (eventFlags_ & removeEvent_) != 0;
    const std::size_t forms = removeEvent ? 2 : 1;
    std::size_t bound =
        1 + encoding::MAX_COMPACT_INT + symbolMeasure.bytes + encoding::MAX_COMPACT_LONG * (fieldEnd_ + 1) * forms;

    for (std::uint32_t i = virtualCount; i < fieldEnd_; i++) {
        if (fields_[i].kind == Kind::CHAR_ARRAY && stringOffsets_[i] != NULL_STRING) {
            // CESU-8 takes at most one and a half bytes for each byte of UTF-8: a surrogate pair of 6 bytes for the 4
            // bytes of a supplementary character, the same number of bytes for the others.
            const std::size_t size = stringSizes_[i];

            if (bound > SIZE_MAX / 8 || size > (SIZE_MAX / 8 - bound) / 4) {
                return failEncode();
            }

            bound += (encoding::MAX_COMPACT_INT + size + (size + 1) / 2) * forms;
        }
    }

    if (bound > binaryStageCapacity_) {
        const std::size_t capacity = bound > binaryStageCapacity_ * 2 ? bound : binaryStageCapacity_ * 2;
        auto *grown = static_cast<unsigned char *>(reallocate(reallocate_, binaryStage_, capacity));

        if (grown == nullptr) {
            return failEncode();
        }

        binaryStage_ = grown;
        binaryStageCapacity_ = capacity;
    }

    unsigned char *p = binaryStage_;

    if (cipher == 0) {
        *p++ = 0xFD;
        p = encoding::putCompactInt(p, static_cast<int32_t>(symbolMeasure.units));
        p = encoding::putCesu8(p, symbol, fieldStart_);
    }

    EncodedRecord record;
    record.record = record_;
    record.eventFlags = eventFlags_;
    record.eventTimeSequence = eventTimeSequence();
    record.cipher = cipher;
    record.symbol = binaryStage_;
    record.symbolSize = static_cast<std::size_t>(p - binaryStage_);
    record.fields = p;
    p = putBinaryFields(p, virtualCount, fieldEnd_);
    record.fieldsSize = static_cast<std::size_t>(p - record.fields);

    if (removeEvent) {
        record.removedFields = p;
        p = putRecordTime(putBinaryFields(p, virtualCount, eventFieldEnd_), virtualCount);
        record.removedFieldsSize = static_cast<std::size_t>(p - record.removedFields);
    }

    return writeOtherParts(record, true);
}

unsigned char *Writer::putBinaryFields(unsigned char *p, std::uint32_t begin, std::uint32_t end) const {
    // putStored() of the values of a record of the text format, whose strings are UTF-8 in the stage.
    for (std::uint32_t i = begin; i < end; i++) {
        switch (fields_[i].kind) {
        case Kind::UTF_CHAR:
            p = encoding::putUtfChar(p, static_cast<std::uint32_t>(values_[i]));
            break;
        case Kind::SHARES:
            p = encoding::putCompactInt(p, decimal::decimalToShares(static_cast<int32_t>(values_[i])));
            break;
        case Kind::CHAR_ARRAY:
            if (stringOffsets_[i] == NULL_STRING) {
                *p++ = qd::NULL_STRING_BYTE;
            } else {
                const auto *text = reinterpret_cast<const char *>(stage_ + stringOffsets_[i]);
                encoding::Utf16Measure measure;
                encoding::measureUtf8(text, stringSizes_[i], measure); // checked by the setter
                p = encoding::putCompactInt(p, static_cast<int32_t>(measure.units));
                p = encoding::putCesu8(p, text, stringSizes_[i]);
            }
            break;
        default:
            p = encoding::putCompactLong(p, values_[i]);
            break;
        }
    }

    return p;
}

void Writer::sampleClock() {
    unsigned char frame[frames::CLOCK_SIZE];
    frames::storeClock(frame, clock_());

    // Each text tape that writes times takes the sample, as it would alone.
    if (time_ != TapeTime::NONE) {
        sink_.write(frame, sizeof(frame));
    }

    for (int32_t i = 0; fanOut_ && i < partCount_; i++) {
        if (TapePart *tape = parts_[i].tape; tape != nullptr && tape->text && tape->time != TapeTime::NONE) {
            tape->sink.write(frame, sizeof(frame));
        }
    }

    needsSample_ = false;
    sinceSample_ = 0;
}

int32_t Writer::endBatch() {
    if (const int32_t result = checkCall("end a batch", false); result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    if (state_ == State::OUTSIDE_BATCH) {
        // A split tape between batches: nothing to end.
        return DXFG_EXECUTE_SUCCESSFULLY;
    }

    // A text tape: the encoder ends nothing in a batch without records; the next batch takes a new sample of the clock.
    const bool textBatch = batchHasRecords_;

    if (!hasTape_) {
        // A writer of network parts only: nothing of its own to end.
    } else if (binary_) {
        encoder_.endBatch();
    } else if (textBatch) {
        sink_.putByte(frames::BATCH_END);
        batchHasRecords_ = false;
        needsSample_ = true;
    }

    if (hasTape_) {
        sink_.endBatch();
    }

    if (fanOut_) {
        for (int32_t i = 0; i < partCount_; i++) {
            if (TapePart *tape = parts_[i].tape; tape != nullptr) {
                if (!tape->text) {
                    tape->encoder.endBatch();
                } else if (textBatch) {
                    tape->sink.putByte(frames::BATCH_END);
                }

                tape->sink.endBatch();
            } else if (parts_[i].net != nullptr) {
                parts_[i].net->endBatch();
            }
        }
    }

    if (!checkIo()) {
        return DXFG_EXECUTE_FAIL;
    }

    if (anySplit_) {
        // The file threads may close an idle file until the next batch.
        if (hasTape_ && options_.split != 0) {
            sink_.leaveBatch();
        }

        for (int32_t i = 0; i < partCount_; i++) {
            if (TapePart *tape = parts_[i].tape; tape != nullptr && tape->options.split != 0) {
                tape->sink.leaveBatch();
            }
        }

        state_ = State::OUTSIDE_BATCH;
    }

    return DXFG_EXECUTE_SUCCESSFULLY;
}

int32_t Writer::setValueSlow(int32_t field, const dxfg_v4_qtp_value_t &value) {
    // The field is checked by the setter; its range is not, as value_count is checked before.
    const FieldInfo info = fields_[field];

    if (value.string != nullptr) {
        if (value.value < 0 || value.value > INT32_MAX) {
            fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Wrong %s: the length %lld",
                 info.kind == Kind::BYTE_ARRAY ? "bytes" : "string", static_cast<long long>(value.value));
            return failRecord();
        }

        // A SERIAL_OBJECT field takes the pointer and the length as the bytes of the object.
        if (info.kind == Kind::BYTE_ARRAY) {
            return setBytes(field, value.string, static_cast<int32_t>(value.value));
        }

        return setString(field, value.string, static_cast<int32_t>(value.value));
    }

    if ((info.setters & SET_LONG) != 0) {
        return setLong(field, value.value);
    }

    if (isArray(info.kind)) {
        if (value.value != 0) {
            fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The field %d is %s: it takes no number but 0 (null)", field,
                 info.kind == Kind::BYTE_ARRAY ? "an object" : "a string");
            return failRecord();
        }

        return info.kind == Kind::BYTE_ARRAY ? setBytes(field, nullptr, 0) : setString(field, nullptr, 0);
    }

    if (value.value < INT32_MIN || value.value > INT32_MAX) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The value %lld of the field %d is out of the range of an int",
             static_cast<long long>(value.value), field);
        return failRecord();
    }

    return setInt(field, static_cast<int32_t>(value.value));
}

int32_t Writer::writeBatchRecord(const dxfg_v4_qtp_record_t &record, int32_t stride) {
    if (record.struct_size != stride) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The struct_size %d differs from the %d of the first record",
                    record.struct_size, stride);
    }

    if (record.instrument_id != 0 || record.flags != 0) {
        return fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The reserved members instrument_id and flags must be 0");
    }

    if (const int32_t result =
            beginRecord(record.record, record.symbol, record.symbol_length, record.event_flags, record.time_millis);
        result != DXFG_EXECUTE_SUCCESSFULLY) {
        return result;
    }

    const int32_t valueCount = record.value_count;

    if (valueCount < 0 || static_cast<std::uint32_t>(valueCount) > fieldEnd_ ||
        (record.values == nullptr && valueCount != 0)) {
        fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Wrong values: %s with value_count %d for %u fields",
             record.values == nullptr ? "NULL" : "an array", valueCount, fieldEnd_);
        failRecord();
        return endRecord();
    }

    // time=field: EventTime and EventSequence both 0 (or not given) are not set, so they keep the time of the record
    // that the begin set; else both are set from their values.
    const int32_t virtualCount = virtualFieldCount();
    int32_t first = 0;

    if (virtualCount != 0) {
        const auto isZero = [&record, valueCount](int32_t i) {
            return i >= valueCount || (record.values[i].value == 0 && record.values[i].string == nullptr);
        };

        if (isZero(0) && isZero(1)) {
            first = valueCount < virtualCount ? valueCount : virtualCount;
        } else {
            static constexpr dxfg_v4_qtp_value_t ZERO = {0, nullptr};

            for (int32_t i = valueCount; i < virtualCount; i++) {
                setValue(i, ZERO);
            }
        }
    }

    for (int32_t i = first; i < valueCount; i++) {
        if (setValue(i, record.values[i]) != DXFG_EXECUTE_SUCCESSFULLY) {
            break; // the record has failed: its end returns the error
        }
    }

    return endRecord();
}

int32_t Writer::writeBatch(const dxfg_v4_qtp_record_t *records, int32_t count, int32_t *errors,
                           int32_t *failedCount) {
    int32_t result = checkCall("write a batch", false);

    if (result == DXFG_EXECUTE_SUCCESSFULLY && count < 0) {
        result = fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The count %d of the records is negative", count);
    } else if (result == DXFG_EXECUTE_SUCCESSFULLY && records == nullptr && count != 0) {
        result = fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The records are NULL with the count %d", count);
    }

    // The stride of the array: the struct_size of the first record, at least its own member.
    const int32_t stride = result == DXFG_EXECUTE_SUCCESSFULLY && count > 0 ? records[0].struct_size : 0;

    if (result == DXFG_EXECUTE_SUCCESSFULLY && count > 0 && (stride < 8 || stride % 8 != 0)) {
        result = fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "The struct_size %d of the first record is less than 8 or not a multiple of 8", stride);
    }

    if (result != DXFG_EXECUTE_SUCCESSFULLY) {
        for (int32_t i = 0; errors != nullptr && i < count; i++) {
            errors[i] = error_.code;
        }

        if (failedCount != nullptr) {
            *failedCount = count > 0 ? count : 0;
        }

        return DXFG_EXECUTE_FAIL;
    }

    const auto *bytes = reinterpret_cast<const unsigned char *>(records);
    const auto size = static_cast<std::size_t>(stride);
    int32_t failed = 0;
    Error firstError;

    for (int32_t i = 0; i < count; i++) {
        const unsigned char *at = bytes + static_cast<std::size_t>(i) * size;
        int32_t code = DXFG_V4_TAPE_ERROR_NONE;

        if (state_ == State::FAILED) {
            // An error of the file or of the file thread: no record is written from here on.
            code = error_.code;
        } else if (size == sizeof(dxfg_v4_qtp_record_t)) {
            code = writeBatchRecord(*reinterpret_cast<const dxfg_v4_qtp_record_t *>(at), stride) ==
                           DXFG_EXECUTE_SUCCESSFULLY
                       ? DXFG_V4_TAPE_ERROR_NONE
                       : error_.code;
        } else {
            // Another size: the members that it covers, the rest 0; the bytes after the members must be 0.
            dxfg_v4_qtp_record_t record{};
            bool tailZero = true;

            std::memcpy(&record, at, size < sizeof(record) ? size : sizeof(record));

            for (std::size_t k = sizeof(record); k < size && tailZero; k++) {
                tailZero = at[k] == 0;
            }

            if (!tailZero) {
                fail(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                     "The bytes after the members of the record that this library knows must be 0");
                code = error_.code;
            } else {
                code = writeBatchRecord(record, stride) == DXFG_EXECUTE_SUCCESSFULLY ? DXFG_V4_TAPE_ERROR_NONE
                                                                                      : error_.code;
            }
        }

        if (code != DXFG_V4_TAPE_ERROR_NONE) {
            if (failed == 0) {
                firstError.set(code, "The record %d of the batch failed: %s", i, error_.message);
            }

            failed++;
        }

        if (errors != nullptr) {
            errors[i] = code;
        }
    }

    // The batch is ended after the records, those that failed or not; an error of the file fails the call.
    const bool ended = state_ != State::FAILED && endBatch() == DXFG_EXECUTE_SUCCESSFULLY;

    if (failedCount != nullptr) {
        *failedCount = failed;
    }

    // The error of the first record that failed, unless an error of the file or of the file thread came: it stays.
    if (failed != 0 && !fileFailed_) {
        error_ = firstError;
    }

    return failed == 0 && ended ? DXFG_EXECUTE_SUCCESSFULLY : DXFG_EXECUTE_FAIL;
}

} // namespace dxfg::tape
