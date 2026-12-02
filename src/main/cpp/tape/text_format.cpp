// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "text_format.hpp"

#include "encoding.hpp"
#include "platform.hpp"

#include <cstring>

namespace dxfg::tape::text {

namespace {

constexpr char HEX[] = "0123456789ABCDEF";

// The int arithmetic of Java: wraps around instead of overflowing.
std::int32_t add(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

std::int32_t sub(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

std::int32_t mul(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) * static_cast<std::uint32_t>(b));
}

// MathUtil.div: the division rounded down.
std::int32_t floorDiv(std::int32_t a, std::int32_t b) {
    const std::int32_t quotient = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? quotient - 1 : quotient;
}

std::int64_t floorDiv(std::int64_t a, std::int64_t b) {
    const std::int64_t quotient = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? quotient - 1 : quotient;
}

char *putUnsigned(char *p, std::uint64_t value) {
    char digits[20];
    int count = 0;

    do {
        digits[count++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);

    while (count != 0) {
        *p++ = digits[--count];
    }

    return p;
}

char *putText(char *p, const char *text) {
    const std::size_t size = std::strlen(text);
    std::memcpy(p, text, size);
    return p + size;
}

char *put2(char *p, std::int32_t value) {
    *p++ = static_cast<char>('0' + value / 10);
    *p++ = static_cast<char>('0' + value % 10);
    return p;
}

// TextCoding.encode of one UTF-16 unit.
char *putUnit(char *p, std::uint32_t unit) {
    if (unit >= 0x20 && unit <= 0x7E && unit != '\\' && unit != '"') {
        *p++ = static_cast<char>(unit);
        return p;
    }

    *p++ = '\\';

    switch (unit) {
    case 0:
        *p++ = '0';
        break;
    case '\t':
        *p++ = 't';
        break;
    case '\n':
        *p++ = 'n';
        break;
    case '\r':
        *p++ = 'r';
        break;
    case '\f':
        *p++ = 'f';
        break;
    case '\\':
        *p++ = '\\';
        break;
    case '"':
        *p++ = '"';
        break;
    default:
        *p++ = 'u';
        *p++ = HEX[(unit >> 12) & 0xF];
        *p++ = HEX[(unit >> 8) & 0xF];
        *p++ = HEX[(unit >> 4) & 0xF];
        *p++ = HEX[unit & 0xF];
        break;
    }

    return p;
}

// TextCoding.encode of UTF-8 text, each char as its UTF-16 units.
char *putEncoded(char *p, const char *text, std::size_t size) {
    const auto *bytes = reinterpret_cast<const unsigned char *>(text);

    for (std::size_t i = 0; i < size;) {
        if (bytes[i] < 0x80) {
            p = putUnit(p, bytes[i++]);
            continue;
        }

        std::uint32_t codePoint = 0;
        const std::size_t length = encoding::decodeUtf8(bytes + i, size - i, codePoint);

        if (length == 0) {
            // Not UTF-8 (the writer checks the text first): the byte as a char.
            p = putUnit(p, bytes[i++]);
            continue;
        }

        i += length;

        if (codePoint > 0xFFFF) {
            codePoint -= 0x10000;
            p = putUnit(p, 0xD800 + (codePoint >> 10));
            p = putUnit(p, 0xDC00 + (codePoint & 0x3FF));
        } else {
            p = putUnit(p, codePoint);
        }
    }

    return p;
}

bool hasSpace(const char *text, std::size_t size) {
    return size != 0 && std::memchr(text, ' ', size) != nullptr;
}

constexpr std::int64_t POWERS[] = {1,
                                   10,
                                   100,
                                   1000,
                                   10000,
                                   100000,
                                   1000000,
                                   10000000,
                                   100000000,
                                   1000000000,
                                   10000000000,
                                   100000000000,
                                   1000000000000,
                                   10000000000000,
                                   100000000000000,
                                   1000000000000000,
                                   10000000000000000,
                                   100000000000000000,
                                   1000000000000000000};

// The digits of a number with its sign into a buffer; the number of the chars.
int digitsOf(char *buffer, std::int64_t value) {
    return static_cast<int>(putLong(buffer, value) - buffer);
}

// Decimal.toString and WideDecimal: the digits of the significand with a dot inserted at dot (after the sign, first is
// 1 for a negative number), or "0." and zeros in front of the digits when the dot is not after the first digit.
char *putWithDot(char *p, const char *digits, int length, int first, int dot) {
    if (dot > first) {
        std::memcpy(p, digits, static_cast<std::size_t>(dot));
        p += dot;
        *p++ = '.';
        std::memcpy(p, digits + dot, static_cast<std::size_t>(length - dot));
        return p + (length - dot);
    }

    std::memcpy(p, digits, static_cast<std::size_t>(first));
    p += first;
    *p++ = '0';
    *p++ = '.';

    for (int i = 0; i < first - dot; i++) {
        *p++ = '0';
    }

    std::memcpy(p, digits + first, static_cast<std::size_t>(length - first));
    return p + (length - first);
}

// The range of TimeFormat: from 0001-01-01 (a day before, for the zones) to 9999-12-31 (two days after).
constexpr std::int64_t DAY_MILLIS = 86400000;
constexpr std::int64_t MIN_TIME = (-719162 - 1) * DAY_MILLIS;
constexpr std::int64_t MAX_TIME = (2932896 + 2) * DAY_MILLIS;

// The times that the C runtime converts on all the platforms: from 1970 to the year 3000 (Windows), two days in, so
// that the local time of any zone is in that range too.
constexpr std::int64_t LOW_CONVERTED = 2 * 86400;
constexpr std::int64_t HIGH_CONVERTED = 32535215999 - 2 * 86400;

} // namespace

char *putLong(char *p, std::int64_t value) {
    auto magnitude = static_cast<std::uint64_t>(value);

    if (value < 0) {
        *p++ = '-';
        magnitude = 0 - magnitude;
    }

    return putUnsigned(p, magnitude);
}

char *putToken(char *p, const char *text, std::size_t size) {
    const bool quote = size == 0 || hasSpace(text, size);

    if (quote) {
        *p++ = '"';
    }

    p = putEncoded(p, text, size);

    if (quote) {
        *p++ = '"';
    }

    return p;
}

char *putNullToken(char *p) {
    return putText(p, "\\NULL");
}

char *putToken(char *p, const char *prefix, const char *text, std::size_t size) {
    const std::size_t prefixSize = std::strlen(prefix);
    const bool quote = (prefixSize == 0 && size == 0) || hasSpace(prefix, prefixSize) || hasSpace(text, size);

    if (quote) {
        *p++ = '"';
    }

    p = putEncoded(p, prefix, prefixSize);
    p = putEncoded(p, text, size);

    if (quote) {
        *p++ = '"';
    }

    return p;
}

char *putUtfChar(char *p, std::int32_t value) {
    const auto unit = static_cast<std::uint32_t>(value) & 0xFFFF;

    if (unit == ' ') {
        return putText(p, "\" \"");
    }

    return putUnit(p, unit);
}

char *putShortString(char *p, std::int32_t value) {
    if (value == 0) {
        return putNullToken(p);
    }

    // The int widened to a long: a negative one has four bytes 0xFF in front.
    const auto code = static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
    std::uint32_t units[8];
    int count = 0;
    bool quote = false;

    for (int shift = 56; shift >= 0; shift -= 8) {
        const auto unit = static_cast<std::uint32_t>(code >> shift) & 0xFF;

        if (unit != 0) {
            units[count++] = unit;
            quote = quote || unit == ' ';
        }
    }

    if (quote) {
        *p++ = '"';
    }

    for (int i = 0; i < count; i++) {
        p = putUnit(p, units[i]);
    }

    if (quote) {
        *p++ = '"';
    }

    return p;
}

char *putDecimal(char *p, std::int32_t decimal) {
    // Decimal: the flag in the low bits gives the shift of the mantissa and its precision.
    static constexpr std::int32_t EXTRA_PRECISION[] = {-19, -19, 7, 8, -19, -19, 7, -19};
    static constexpr std::int32_t EXTRA_DIVISORS[] = {-1, -1, 10000000, 100000000, 0, 0, 128, -1};
    static constexpr std::int32_t INF_PRECISION = -19;
    static constexpr std::int32_t M128_FLAG = 0x60;
    const std::int32_t flag = decimal & 0x7F;
    const std::int32_t power = flag & 0x0F;
    const int shift = power != 0 || EXTRA_DIVISORS[flag >> 4] < 0 ? 4 : 7;
    std::int32_t precision = power != 0 ? power - 9 : EXTRA_PRECISION[flag >> 4];
    std::int64_t mantissa = flag == M128_FLAG ? static_cast<std::int64_t>(decimal >> 7) * 78125 : decimal >> shift;

    if (precision <= INF_PRECISION) {
        return putText(p, mantissa == 0 ? "NaN" : mantissa > 0 ? "Infinity" : "-Infinity");
    }

    if (mantissa == 0) {
        *p++ = '0';
        return p;
    }

    while (precision > 0 && mantissa % 10 == 0) {
        mantissa /= 10;
        precision--;
    }

    if (precision <= 0) {
        return putLong(p, mantissa * POWERS[-precision]);
    }

    char digits[24];
    const int length = digitsOf(digits, mantissa);
    const int first = mantissa < 0 ? 1 : 0;
    return putWithDot(p, digits, length, first, length - precision);
}

char *putWideDecimal(char *p, std::int64_t wide) {
    static constexpr int BIAS = 128;
    static constexpr int EXACT_LONG_POWERS = 18;
    static constexpr int MAX_LEADING_ZEROES = 6;
    static constexpr int MAX_TRAILING_ZEROES = 6;
    static constexpr std::int64_t SCIENTIFIC_MODULO = 10000000;
    std::int64_t significand = wide >> 8;
    int rank = static_cast<int>(wide & 0xFF);

    if (rank == 0) {
        return putText(p, significand == 0 ? "NaN" : significand > 0 ? "Infinity" : "-Infinity");
    }

    if (significand == 0) {
        *p++ = '0';
        return p;
    }

    // toIntegerString: an integer that needs no scientific notation.
    if (rank > BIAS) {
        if (rank - BIAS <= EXACT_LONG_POWERS) {
            const std::int64_t pow10 = POWERS[rank - BIAS];
            const std::int64_t result = significand / pow10;

            if (result * pow10 == significand && result % SCIENTIFIC_MODULO != 0) {
                return putLong(p, result);
            }
        }
    } else if (rank == BIAS) {
        if (significand % SCIENTIFIC_MODULO != 0) {
            return putLong(p, significand);
        }
    } else if (BIAS - rank <= MAX_TRAILING_ZEROES) {
        const std::int64_t pow10 = POWERS[BIAS - rank];
        // The multiplication of Java wraps around.
        const auto result =
            static_cast<std::int64_t>(static_cast<std::uint64_t>(significand) * static_cast<std::uint64_t>(pow10));

        if (result / pow10 == significand && result % SCIENTIFIC_MODULO != 0) {
            return putLong(p, result);
        }
    }

    // appendFractionalOrScientific.
    while (significand % 10 == 0) {
        significand /= 10;
        rank--;
    }

    char digits[24];
    const int length = digitsOf(digits, significand);
    const int first = significand < 0 ? 1 : 0;

    if (rank > BIAS) {
        const int dot = length - (rank - BIAS);

        if (dot > first || first - dot <= MAX_LEADING_ZEROES) {
            return putWithDot(p, digits, length, first, dot);
        }
    } else if (BIAS - rank <= MAX_TRAILING_ZEROES) {
        std::memcpy(p, digits, static_cast<std::size_t>(length));
        p += length;

        for (int i = 0; i < BIAS - rank; i++) {
            *p++ = '0';
        }

        return p;
    }

    // The scientific notation: the first digit, the others after a dot, and the exponent.
    const int count = length - first;
    std::memcpy(p, digits, static_cast<std::size_t>(first + 1));
    p += first + 1;

    if (count != 1) {
        *p++ = '.';
        std::memcpy(p, digits + first + 1, static_cast<std::size_t>(count - 1));
        p += count - 1;
    }

    *p++ = 'E';
    return putLong(p, BIAS - rank + count - 1);
}

char *putSequence(char *p, std::int32_t value) {
    const std::uint32_t millis = static_cast<std::uint32_t>(value) >> 22;

    if (millis == 0) {
        return putLong(p, value);
    }

    p = putLong(p, millis);
    *p++ = ':';
    return putLong(p, value & 0x3FFFFF);
}

char *putDate(char *p, std::int32_t dayId) {
    if (dayId == 0) {
        *p++ = '0';
        return p;
    }

    return putLong(p, yearMonthDay(dayId));
}

std::int32_t yearMonthDay(std::int32_t dayId) {
    const std::int32_t j = add(dayId, 2472632);
    const std::int32_t g = floorDiv(j, 146097);
    const std::int32_t dg = sub(j, mul(g, 146097));
    const std::int32_t c = (dg / 36524 + 1) * 3 / 4;
    const std::int32_t dc = dg - c * 36524;
    const std::int32_t b = dc / 1461;
    const std::int32_t db = dc - b * 1461;
    const std::int32_t a = (db / 365 + 1) * 3 / 4;
    const std::int32_t da = db - a * 365;
    const std::int32_t y = add(add(add(mul(g, 400), c * 100), b * 4), a);
    const std::int32_t m = (da * 5 + 308) / 153 - 2;
    const std::int32_t d = da - (m + 4) * 153 / 5 + 122;
    const std::int32_t yyyy = add(sub(y, 4800), (m + 2) / 12);
    const std::int32_t mm = (m + 2) % 12 + 1;
    const std::int32_t dd = d + 1;
    // Math.abs of the int minimum is the minimum.
    const std::int32_t absYear = yyyy >= 0 ? yyyy : sub(0, yyyy);
    const std::int32_t yyyymmdd = add(mul(absYear, 10000), mm * 100 + dd);
    return yyyy >= 0 ? yyyymmdd : sub(0, yyyymmdd);
}

std::int32_t localZoneOffset(std::int64_t utcSeconds) {
    std::int32_t offset = 0;

    if (localOffsetSeconds(utcSeconds, offset)) {
        return offset;
    }

    const std::int64_t converted =
        utcSeconds < LOW_CONVERTED ? LOW_CONVERTED : utcSeconds > HIGH_CONVERTED ? HIGH_CONVERTED : utcSeconds;
    return localOffsetSeconds(converted, offset) ? offset : 0;
}

TimeFormat::TimeFormat(ZoneOffset offset) : offset_(offset), cache_() {
    for (Entry &entry : cache_) {
        entry.second = INT64_MIN; // out of the range: never a key
    }
}

char *TimeFormat::format(char *p, std::int64_t timeMillis, bool millis) {
    if (timeMillis == 0) {
        *p++ = '0';
        return p;
    }

    if (timeMillis < MIN_TIME || timeMillis > MAX_TIME) {
        return putLong(p, timeMillis);
    }

    const std::int64_t second = floorDiv(timeMillis, std::int64_t{1000});
    Entry &entry = cache_[static_cast<std::uint64_t>(second) % CACHE_SIZE];

    if (entry.second != second) {
        fill(entry, second);
    }

    if (!entry.valid) {
        return putLong(p, timeMillis);
    }

    std::memcpy(p, entry.text, 15);
    p += 15;

    if (millis) {
        const auto part = static_cast<std::int32_t>(timeMillis - second * 1000);
        *p++ = '.';
        *p++ = static_cast<char>('0' + part / 100);
        p = put2(p, part % 100);
    }

    std::memcpy(p, entry.text + 15, 5);
    return p + 5;
}

void TimeFormat::fill(Entry &entry, std::int64_t second) const {
    // TimeFormat.formatFast: the date and the time of day of the local time, and the offset as +hhmm (its seconds
    // dropped).
    const std::int32_t offset = offset_(second);
    const std::int64_t local = second + offset;
    const std::int64_t day = floorDiv(local, std::int64_t{86400});
    const auto dayTime = static_cast<std::int32_t>(local - day * 86400);
    const std::int32_t ymd = yearMonthDay(static_cast<std::int32_t>(day));
    entry.second = second;
    entry.valid = ymd >= 10101 && ymd <= 99991231;

    if (!entry.valid) {
        return;
    }

    char *p = entry.text;
    p = put2(p, ymd / 1000000 % 100);
    p = put2(p, ymd / 10000 % 100);
    p = put2(p, ymd / 100 % 100);
    p = put2(p, ymd % 100);
    *p++ = '-';
    p = put2(p, dayTime / 3600 % 24);
    p = put2(p, dayTime / 60 % 60);
    p = put2(p, dayTime % 60);
    *p++ = offset >= 0 ? '+' : '-';
    const std::int32_t absOffset = offset >= 0 ? offset : -offset;
    p = put2(p, absOffset / 3600 % 24);
    put2(p, absOffset / 60 % 60);
}

} // namespace dxfg::tape::text
