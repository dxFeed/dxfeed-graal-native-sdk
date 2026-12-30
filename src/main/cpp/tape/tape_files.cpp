// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "tape_files.hpp"

#include "dxfg_v4_qtp_writer.h"
#include "platform.hpp"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

constexpr char TIME_EXTENSION[] = ".time";
constexpr std::size_t TIME_EXTENSION_SIZE = sizeof(TIME_EXTENSION) - 1;

// The text of a time in the name of a file of a split tape: yyyyMMdd-HHmmss+hhmm.
constexpr std::size_t STAMP_SIZE = 20;

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

char toUpperAscii(char c) {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

char toLowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool equalsIgnoringCase(const char *text, std::size_t size, const char *expected) {
    if (std::strlen(expected) != size) {
        return false;
    }

    for (std::size_t i = 0; i < size; i++) {
        if (toLowerAscii(text[i]) != toLowerAscii(expected[i])) {
            return false;
        }
    }

    return true;
}

// FileUtils.retrieveExtension of a path: from its last '.', none when that has a directory separator or '~'.
std::size_t extensionOf(const char *path, std::size_t size) {
    std::size_t dot = size;

    while (dot > 0 && path[dot - 1] != '.') {
        dot--;
    }

    if (dot == 0) {
        return 0; // no '.'
    }

    for (std::size_t i = dot; i < size; i++) {
        if (isDirectorySeparator(path[i]) || path[i] == '~') {
            return 0;
        }
    }

    return size - (dot - 1);
}

// Long arithmetic of Java: wraps around.
std::int64_t addWrapping(std::int64_t left, std::int64_t right) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(left) + static_cast<std::uint64_t>(right));
}

// Integer.parseInt of ASCII digits: false when there are none or the number is over Integer.MAX_VALUE.
bool parseIntDigits(const char *text, std::size_t size, std::int64_t &value) {
    if (size == 0) {
        return false;
    }

    std::int64_t result = 0;

    for (std::size_t i = 0; i < size; i++) {
        result = result * 10 + (text[i] - '0');

        if (result > INT32_MAX) {
            return false;
        }
    }

    value = result;
    return true;
}

// Math.round of a double that is not negative: the closest long, a tie up, Long.MAX_VALUE at and above 2^63.
std::int64_t roundJava(double value) {
    if (!(value < 9223372036854775808.0)) {
        return INT64_MAX;
    }

    // The conversion truncates, which is the floor of a value that is not negative (<cmath> would name msvcprt).
    const auto result = static_cast<std::int64_t>(value);
    return value - static_cast<double>(result) >= 0.5 ? result + 1 : result;
}

// Math.round(Double.parseDouble(text) * 1000) for the seconds of a TimePeriod: ASCII digits with an optional '.'.
// Double.parseDouble rounds to the nearest double; with at most 2^53 as the digits and at most 22 digits after the
// point that double is their quotient by a power of ten, both exact, so the double and the product are those of Java.
// Longer texts (more digits than a double holds) round the exact decimal instead, which differs from Java only at a
// tie that the double hides.
bool roundSecondsToMillis(const char *text, std::size_t size, std::int64_t &millis) {
    const void *dot = std::memchr(text, '.', size);
    const std::size_t integerSize = dot != nullptr ? static_cast<std::size_t>(static_cast<const char *>(dot) - text) : size;
    const char *fraction = dot != nullptr ? text + integerSize + 1 : text + size;
    std::size_t fractionSize = dot != nullptr ? size - integerSize - 1 : 0;

    if (integerSize == 0 && fractionSize == 0) {
        return false; // "." alone
    }

    while (fractionSize > 0 && fraction[fractionSize - 1] == '0') {
        fractionSize--;
    }

    constexpr std::uint64_t MAX_EXACT = std::uint64_t{1} << 53;
    std::uint64_t mantissa = 0;
    bool exact = fractionSize <= 22;

    for (std::size_t i = 0; exact && i < integerSize + fractionSize; i++) {
        const char c = i < integerSize ? text[i] : fraction[i - integerSize];
        mantissa = mantissa * 10 + static_cast<std::uint64_t>(c - '0');
        exact = mantissa <= MAX_EXACT;
    }

    if (exact) {
        static constexpr double POWERS[] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                            1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
        const double seconds = static_cast<double>(mantissa) / POWERS[fractionSize];
        millis = roundJava(seconds * 1000);
        return true;
    }

    // The exact decimal: the integer part and three digits of the fraction, rounded half up by the fourth, saturated.
    std::uint64_t result = 0;
    bool saturated = false;

    for (std::size_t i = 0; i < integerSize + 3; i++) {
        const char c = i < integerSize ? text[i] : i - integerSize < fractionSize ? fraction[i - integerSize] : '0';
        const auto digit = static_cast<std::uint64_t>(c - '0');
        saturated = saturated || result > (static_cast<std::uint64_t>(INT64_MAX) - digit) / 10;
        result = saturated ? 0 : result * 10 + digit;
    }

    if (!saturated && fractionSize > 3 && fraction[3] >= '5') {
        saturated = result == static_cast<std::uint64_t>(INT64_MAX);
        result++;
    }

    millis = saturated ? INT64_MAX : static_cast<std::int64_t>(result);
    return true;
}

// The multipliers of ConfigUtil in the order that it tries them.
struct Multiplier {
    const char *suffix;
    int powersOf1024;
    int powersOf1000;
};

constexpr Multiplier MULTIPLIERS[] = {{"ki", 1, 0}, {"mi", 2, 0}, {"gi", 3, 0}, {"ti", 4, 0},
                                      {"k", 0, 1},  {"m", 0, 2},  {"g", 0, 3},  {"t", 0, 4}};

// Character.isWhitespace of an ASCII char.
bool isJavaWhitespace(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1C && c <= 0x1F);
}

// new BigDecimal(text) times 1024^powersOf1024 times 1000^powersOf1000 as a long when it is whole and in range.
bool parseDecimalLong(const char *text, std::size_t size, int powersOf1024, int powersOf1000, std::int64_t &value) {
    std::size_t i = 0;
    const bool negative = size > 0 && text[0] == '-';

    if (size > 0 && (text[0] == '-' || text[0] == '+')) {
        i++;
    }

    // The digits of the significand without the point, and the number of them after the point.
    const std::size_t digitsStart = i;
    std::size_t fractionSize = 0;
    std::size_t digitCount = 0;
    bool point = false;

    for (; i < size && (isDigit(text[i]) || (text[i] == '.' && !point)); i++) {
        if (text[i] == '.') {
            point = true;
        } else {
            digitCount++;
            fractionSize += point ? 1 : 0;
        }
    }

    if (digitCount == 0) {
        return false;
    }

    const std::size_t digitsEnd = i;
    std::int64_t exponent = 0;

    if (i < size && (text[i] == 'e' || text[i] == 'E')) {
        i++;
        const bool negativeExponent = i < size && text[i] == '-';

        if (i < size && (text[i] == '-' || text[i] == '+')) {
            i++;
        }

        if (i == size) {
            return false;
        }

        for (; i < size; i++) {
            if (!isDigit(text[i])) {
                return false;
            }

            exponent = exponent * 10 + (text[i] - '0');

            if (exponent > INT32_MAX) {
                return false; // BigDecimal: the exponent overflows an int
            }
        }

        exponent = negativeExponent ? -exponent : exponent;
    }

    if (i != size) {
        return false;
    }

    // The value is digits * 10^-scale; room for the digits and those of the product by 1024^4 (13 more).
    auto *digits = static_cast<unsigned char *>(std::malloc(digitCount + 16));

    if (digits == nullptr) {
        return false;
    }

    std::size_t count = 0;

    for (std::size_t k = digitsStart; k < digitsEnd; k++) {
        if (text[k] != '.' && (count != 0 || text[k] != '0')) {
            digits[count++] = static_cast<unsigned char>(text[k] - '0');
        }
    }

    std::int64_t scale = static_cast<std::int64_t>(fractionSize) - exponent - 3 * powersOf1000;

    // Times 1024 by the digits, from the last one.
    for (int power = 0; power < powersOf1024 && count != 0; power++) {
        unsigned carry = 0;

        for (std::size_t k = count; k > 0; k--) {
            const unsigned product = digits[k - 1] * 1024u + carry;
            digits[k - 1] = static_cast<unsigned char>(product % 10);
            carry = product / 10;
        }

        unsigned char head[8];
        std::size_t headSize = 0;

        while (carry != 0) {
            head[headSize++] = static_cast<unsigned char>(carry % 10);
            carry /= 10;
        }

        std::memmove(digits + headSize, digits, count);

        for (std::size_t k = 0; k < headSize; k++) {
            digits[k] = head[headSize - 1 - k];
        }

        count += headSize;
    }

    // The trailing zeros lower the scale; a whole number has no digits after the point left.
    while (count > 0 && digits[count - 1] == 0) {
        count--;
        scale--;
    }

    bool whole = count == 0 || scale <= 0;
    std::uint64_t magnitude = 0;
    bool inRange = true;

    if (count != 0 && whole) {
        // Out of range when it has more than 19 digits.
        inRange = static_cast<std::int64_t>(count) - scale <= 19;

        for (std::int64_t k = 0; inRange && k < static_cast<std::int64_t>(count) - scale; k++) {
            const std::uint64_t digit = k < static_cast<std::int64_t>(count) ? digits[k] : 0;

            if (magnitude > (UINT64_MAX - digit) / 10) {
                inRange = false;
            } else {
                magnitude = magnitude * 10 + digit;
            }
        }

        const std::uint64_t limit = negative ? std::uint64_t{1} << 63 : static_cast<std::uint64_t>(INT64_MAX);
        inRange = inRange && magnitude <= limit;
    }

    std::free(digits);

    if (!whole || !inRange) {
        return false;
    }

    value = negative ? static_cast<std::int64_t>(std::uint64_t{0} - magnitude) : static_cast<std::int64_t>(magnitude);
    return true;
}

} // namespace

bool isDirectorySeparator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

bool isPathSeparator(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\' || c == ':';
#else
    return c == '/';
#endif
}

const char *compressionExtensionOf(Compression kind) {
    return kind == Compression::GZIP ? ".gz" : kind == Compression::ZIP ? ".zip" : "";
}

TimeFileEnds timeFileEndsOf(const char *path, std::size_t size, Compression kind) {
    const char *container = compressionExtensionOf(kind);
    const std::size_t containerSize = std::strlen(container);
    TimeFileEnds ends;

    if (size >= containerSize && std::memcmp(path + size - containerSize, container, containerSize) == 0) {
        ends.container = containerSize;
    }

    ends.extension = extensionOf(path, size - ends.container);
    return ends;
}

char *timeFilePathOf(const char *path, Compression kind) {
    const std::size_t size = std::strlen(path);
    const TimeFileEnds ends = timeFileEndsOf(path, size, kind);
    const std::size_t base = size - ends.container - ends.extension;
    auto *timePath = static_cast<char *>(std::malloc(base + TIME_EXTENSION_SIZE + ends.container + 1));

    if (timePath != nullptr) {
        std::memcpy(timePath, path, base);
        std::memcpy(timePath + base, TIME_EXTENSION, TIME_EXTENSION_SIZE);
        std::memcpy(timePath + base + TIME_EXTENSION_SIZE, path + size - ends.container, ends.container + 1);
    }

    return timePath;
}

void zipEntryNameOf(const char *path, const char *&name, std::size_t &size) {
    static constexpr char ZIP_EXTENSION[] = ".zip";
    constexpr std::size_t EXTENSION_SIZE = sizeof(ZIP_EXTENSION) - 1;
    const std::size_t pathSize = std::strlen(path);
    std::size_t start = pathSize;

    while (start > 0 && !isPathSeparator(path[start - 1])) {
        start--;
    }

    size = pathSize - start;

    if (size >= EXTENSION_SIZE && std::memcmp(path + pathSize - EXTENSION_SIZE, ZIP_EXTENSION, EXTENSION_SIZE) == 0) {
        size -= EXTENSION_SIZE;
    }

    name = path + start;
}

bool parseTimePeriod(const char *text, std::size_t size, std::int64_t &millis) {
    if (equalsIgnoringCase(text, size, "inf")) {
        millis = UNLIMITED;
        return true;
    }

    for (std::size_t k = 0; k < size; k++) {
        if (static_cast<unsigned char>(text[k]) >= 0x80) {
            return false; // the writer takes only ASCII
        }
    }

    // TimePeriod.parse over value.toUpperCase() + '#'.
    const auto at = [text, size](std::size_t j) { return j < size ? toUpperAscii(text[j]) : '#'; };
    const auto skipDigits = [&at](std::size_t j) {
        while (isDigit(at(j))) {
            j++;
        }

        return j;
    };

    bool metAnyPart = false;
    std::int64_t result = 0;
    std::int64_t part = 0;
    std::size_t i = at(0) == 'P' ? 1 : 0;
    std::size_t j = skipDigits(i);

    if (at(j) == 'D') {
        if (!parseIntDigits(text + i, j - i, part)) {
            return false;
        }

        result += part;
        metAnyPart = true;
        i = ++j;
        j = skipDigits(j);
    }

    result *= 24;

    if (at(j) == 'T') {
        if (i != j) {
            return false;
        }

        i = ++j;
        j = skipDigits(j);
    }

    if (at(j) == 'H') {
        if (!parseIntDigits(text + i, j - i, part)) {
            return false;
        }

        result += part;
        metAnyPart = true;
        i = ++j;
        j = skipDigits(j);
    }

    result *= 60;

    if (at(j) == 'M') {
        if (!parseIntDigits(text + i, j - i, part)) {
            return false;
        }

        result += part;
        metAnyPart = true;
        i = ++j;
        j = skipDigits(j);
    }

    // At most (2^31 * 24 + 2^31) * 60 + 2^31 minutes so far: no overflow.
    result *= 60 * 1000;

    if (at(j) == '.') {
        j = skipDigits(j + 1);
    }

    if (i != j) {
        if (!roundSecondsToMillis(text + i, j - i, part)) {
            return false;
        }

        result = addWrapping(result, part);
        metAnyPart = true;
    }

    const bool good = ((at(j) == 'S' && j == size - 1 && i != j) || (at(j) == '#' && j == size)) && metAnyPart;

    // TimePeriod.valueOf(long) rejects a negative value (a sum that wrapped around).
    if (!good || result < 0) {
        return false;
    }

    millis = result;
    return true;
}

bool parseConfigLong(const char *text, std::size_t size, std::int64_t &value) {
    if (equalsIgnoringCase(text, size, "max")) {
        value = INT64_MAX;
        return true;
    }

    if (size == 0) {
        return false;
    }

    for (std::size_t k = 0; k < size; k++) {
        if (isJavaWhitespace(text[k]) || static_cast<unsigned char>(text[k]) >= 0x80) {
            return false; // whitespace, or not ASCII (the writer takes only ASCII)
        }
    }

    // BigDecimal rejects the hexadecimal notation and a sign alone that ConfigUtil rejects first.
    for (const Multiplier &multiplier : MULTIPLIERS) {
        const std::size_t suffixSize = std::strlen(multiplier.suffix);

        if (size >= suffixSize && equalsIgnoringCase(text + size - suffixSize, suffixSize, multiplier.suffix)) {
            return size > suffixSize && parseDecimalLong(text, size - suffixSize, multiplier.powersOf1024,
                                                         multiplier.powersOf1000, value);
        }
    }

    return parseDecimalLong(text, size, 0, 0, value);
}

SplitFiles::~SplitFiles() {
    std::free(directory_);
    std::free(path_);
    std::free(timePath_);
    std::free(scratch_);
    std::free(scratchTime_);
    std::free(found_);
    std::free(names_);
}

bool SplitFiles::init(const char *path, Compression kind, bool timeFile, Error &error) {
    const std::size_t size = std::strlen(path);
    const TimeFileEnds ends = timeFileEndsOf(path, size, kind);
    std::size_t nameStart = size;

    while (nameStart > 0 && !isDirectorySeparator(path[nameStart - 1])) {
        nameStart--;
    }

    // TimestampedFilenameFilter.create: the name without the container extension, split at its '~'.
    const std::size_t nameEnd = size - ends.container;
    const void *marker = std::memchr(path + nameStart, '~', nameEnd - nameStart);
    const std::size_t tilde = marker != nullptr ? static_cast<std::size_t>(static_cast<const char *>(marker) - path)
                                                : nameEnd;

    // One block: the directory, the prefix and the suffix with the container extension, each ended by '\0'.
    directorySize_ = nameStart;
    prefixSize_ = tilde - nameStart;
    suffixSize_ = tilde < nameEnd ? size - tilde - 1 : ends.container;
    containerSize_ = ends.container;
    extensionSize_ = ends.extension;
    timeFile_ = timeFile;
    directory_ = static_cast<char *>(std::malloc(directorySize_ + prefixSize_ + suffixSize_ + 3));
    pathCapacity_ = directorySize_ + prefixSize_ + text::MAX_FIELD_TEXT + suffixSize_ + TIME_EXTENSION_SIZE + 1;
    path_ = static_cast<char *>(std::malloc(pathCapacity_));
    timePath_ = static_cast<char *>(std::malloc(pathCapacity_));

    if (directory_ == nullptr || path_ == nullptr || timePath_ == nullptr) {
        error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for the names of the split tape");
        return false;
    }

    prefix_ = directory_ + directorySize_ + 1;
    suffix_ = prefix_ + prefixSize_ + 1;
    std::memcpy(directory_, path, directorySize_);
    directory_[directorySize_] = '\0';
    std::memcpy(prefix_, path + nameStart, prefixSize_);
    prefix_[prefixSize_] = '\0';
    std::memcpy(suffix_, path + size - suffixSize_, suffixSize_);
    suffix_[suffixSize_] = '\0';
    path_[0] = '\0';
    timePath_[0] = '\0';
    loadTimeZone();
    nameFormat_ = text::TimeFormat();
    lastTimeForPath_ = 0;
    return true;
}

const char *SplitFiles::pathForTime(std::int64_t timeMillis) {
    const std::int64_t next = addWrapping(lastTimeForPath_, 1000);
    lastTimeForPath_ = next > timeMillis ? next : timeMillis;
    char *p = path_;
    std::memcpy(p, directory_, directorySize_);
    p += directorySize_;
    std::memcpy(p, prefix_, prefixSize_);
    p += prefixSize_;
    p = nameFormat_.format(p, lastTimeForPath_, false);
    std::memcpy(p, suffix_, suffixSize_ + 1);
    const std::size_t size = static_cast<std::size_t>(p - path_) + suffixSize_;

    // FileWriterImpl.getTimeFilePath: the extension of the data file of the tape, not of this name.
    const std::size_t base = size - containerSize_ - extensionSize_;
    std::memcpy(timePath_, path_, base);
    std::memcpy(timePath_ + base, TIME_EXTENSION, TIME_EXTENSION_SIZE);
    std::memcpy(timePath_ + base + TIME_EXTENSION_SIZE, path_ + size - containerSize_, containerSize_ + 1);
    return path_;
}

bool SplitFiles::accept(const char *name, std::int64_t &time) {
    // TimestampedFilenameFilter.accept: the prefix, a time as TimeFormat writes it, the suffix.
    const std::size_t size = std::strlen(name);

    if (size != prefixSize_ + STAMP_SIZE + suffixSize_ || std::memcmp(name, prefix_, prefixSize_) != 0 ||
        std::memcmp(name + size - suffixSize_, suffix_, suffixSize_) != 0) {
        return false;
    }

    // \d{8}-\d{6}[+-]\d{4}
    const char *stamp = name + prefixSize_;
    static constexpr char SHAPE[] = "dddddddd-dddddd+dddd";

    for (std::size_t k = 0; k < STAMP_SIZE; k++) {
        const bool matches = SHAPE[k] == 'd' ? isDigit(stamp[k])
                             : SHAPE[k] == '+' ? stamp[k] == '+' || stamp[k] == '-'
                                               : stamp[k] == SHAPE[k];

        if (!matches) {
            return false;
        }
    }

    // TimeFormat.parse of that text (its fast path): the parts as they are, only the month checked
    // (DayUtil.getDayIdByYearMonthDay); QD fails the listing on a month out of 1..12, the writer skips that file.
    const auto number = [stamp](std::size_t at, std::size_t digits) {
        std::int64_t value = 0;

        for (std::size_t k = 0; k < digits; k++) {
            value = value * 10 + (stamp[at + k] - '0');
        }

        return value;
    };

    const std::int64_t year = number(0, 4);
    const std::int64_t month = number(4, 2);

    if (month < 1 || month > 12) {
        return false;
    }

    static constexpr std::int64_t DAY_OF_YEAR[] = {0, 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
    const auto floorDiv = [](std::int64_t a, std::int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
    std::int64_t dayOfYear = DAY_OF_YEAR[month] + number(6, 2) - 1;

    if (month > 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) {
        dayOfYear++;
    }

    const std::int64_t dayId = year * 365 + floorDiv(year - 1, 4) - floorDiv(year - 1, 100) +
                               floorDiv(year - 1, 400) + dayOfYear - 719527;
    const std::int64_t offset = (number(16, 2) * 60 + number(18, 2)) * 60000;
    time = ((dayId * 24 + number(9, 2)) * 60 + number(11, 2)) * 60000 + number(13, 2) * 1000;
    time = stamp[15] == '+' ? time - offset : time + offset;

    if (!timeFile_) {
        return true;
    }

    // With time files only a file whose time file exists, by the extension of this name (FileUtils.getTimeFilePath
    // of the name with FileUtils.retrieveExtension of it).
    const std::size_t extension = extensionOf(name, size - containerSize_);
    return fileExists(timePathOf(pathOf(name), extension));
}

const char *SplitFiles::pathOf(const char *name) {
    const std::size_t size = std::strlen(name);
    const std::size_t needed = directorySize_ + size + TIME_EXTENSION_SIZE + 1;

    if (needed > pathCapacity_ || scratch_ == nullptr) {
        const std::size_t capacity = needed > pathCapacity_ ? needed : pathCapacity_;
        char *scratch = static_cast<char *>(std::realloc(scratch_, capacity));

        if (scratch == nullptr) {
            return nullptr;
        }

        scratch_ = scratch;
        char *scratchTime = static_cast<char *>(std::realloc(scratchTime_, capacity));

        if (scratchTime == nullptr) {
            return nullptr;
        }

        scratchTime_ = scratchTime;
        pathCapacity_ = capacity;
    }

    std::memcpy(scratch_, directory_, directorySize_);
    std::memcpy(scratch_ + directorySize_, name, size + 1);
    return scratch_;
}

const char *SplitFiles::timePathOf(const char *path, std::size_t extension) {
    if (path == nullptr) {
        return nullptr;
    }

    const std::size_t size = std::strlen(path);
    const std::size_t base = size - containerSize_ - extension;
    std::memcpy(scratchTime_, path, base);
    std::memcpy(scratchTime_ + base, TIME_EXTENSION, TIME_EXTENSION_SIZE);
    std::memcpy(scratchTime_ + base + TIME_EXTENSION_SIZE, path + size - containerSize_, containerSize_ + 1);
    return scratchTime_;
}

void SplitFiles::visit(void *self, const char *name) {
    auto *files = static_cast<SplitFiles *>(self);
    std::int64_t time = 0;

    if (files->listFailed_ || !files->accept(name, time)) {
        return;
    }

    const std::size_t size = std::strlen(name) + 1;

    if (files->foundCount_ == files->foundCapacity_) {
        const std::size_t capacity = files->foundCapacity_ != 0 ? files->foundCapacity_ * 2 : 16;
        auto *found = static_cast<Found *>(std::realloc(files->found_, capacity * sizeof(Found)));

        if (found == nullptr) {
            files->listFailed_ = true;
            return;
        }

        files->found_ = found;
        files->foundCapacity_ = capacity;
    }

    if (files->namesCapacity_ - files->namesSize_ < size) {
        std::size_t capacity = files->namesCapacity_ != 0 ? files->namesCapacity_ * 2 : 1024;
        capacity = capacity - files->namesSize_ >= size ? capacity : files->namesSize_ + size;
        auto *names = static_cast<char *>(std::realloc(files->names_, capacity));

        if (names == nullptr) {
            files->listFailed_ = true;
            return;
        }

        files->names_ = names;
        files->namesCapacity_ = capacity;
    }

    std::memcpy(files->names_ + files->namesSize_, name, size);
    files->found_[files->foundCount_] = Found{time, files->foundCount_, files->namesSize_};
    files->foundCount_++;
    files->namesSize_ += size;
}

int SplitFiles::compareFound(const void *left, const void *right) {
    // Collections.sort is stable: equal times keep the order of the listing.
    const auto *a = static_cast<const Found *>(left);
    const auto *b = static_cast<const Found *>(right);

    if (a->time != b->time) {
        return a->time < b->time ? -1 : 1;
    }

    return a->index < b->index ? -1 : a->index > b->index ? 1 : 0;
}

void SplitFiles::deleteOldFiles(std::int64_t now, std::int64_t storageTime, std::int64_t storageSize) {
    foundCount_ = 0;
    namesSize_ = 0;
    listFailed_ = false;
    Error ignored;

    if (pathOf("") == nullptr ||
        !listDirectory(directorySize_ != 0 ? directory_ : ".", &SplitFiles::visit, this, ignored) || listFailed_) {
        return;
    }

    std::qsort(found_, foundCount_, sizeof(Found), &SplitFiles::compareFound);
    const std::int64_t allowedTime = storageTime == UNLIMITED ? INT64_MIN : addWrapping(now, -storageTime);
    std::int64_t totalSize = 0;
    std::size_t k = foundCount_ != 0 ? foundCount_ - 1 : 0;

    while (k > 0) {
        if (found_[k].time < allowedTime) {
            break;
        }

        const char *path = pathOf(names_ + found_[k].nameOffset);

        if (path == nullptr) {
            return;
        }

        totalSize = addWrapping(totalSize, fileSize(path));

        if (timeFile_) {
            totalSize = addWrapping(totalSize, fileSize(timePathOf(path, extensionSize_)));
        }

        if (totalSize > storageSize) {
            break;
        }

        k--;
    }

    // The older ones, each time file first (so that no time file stays without its data file).
    for (std::size_t i = 0; i < k; i++) {
        const char *path = pathOf(names_ + found_[i].nameOffset);

        if (path == nullptr) {
            return;
        }

        if (timeFile_) {
            const char *timePath = timePathOf(path, extensionSize_);

            if (fileExists(timePath)) {
                deleteFile(timePath);
            }
        }

        if (fileExists(path)) {
            deleteFile(path);
        }
    }
}

} // namespace dxfg::tape
