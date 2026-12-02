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

// The chars of the numbers 00 to 99, two per number.
struct Pairs {
    char text[200];

    constexpr Pairs() : text() {
        for (int i = 0; i < 100; i++) {
            text[2 * i] = static_cast<char>('0' + i / 10);
            text[2 * i + 1] = static_cast<char>('0' + i % 10);
        }
    }
};

constexpr Pairs PAIRS{};

// The chars that TextCoding.encode keeps as they are: the printable ASCII ones except the backslash and the quote.
struct Plain {
    bool flags[256];

    constexpr Plain() : flags() {
        for (int c = 0x20; c <= 0x7E; c++) {
            flags[c] = c != '\\' && c != '"';
        }
    }
};

constexpr Plain PLAIN{};

int digitCount(std::uint64_t value) {
    int count = 1;

    for (;;) {
        if (value < 10) {
            return count;
        }

        if (value < 100) {
            return count + 1;
        }

        if (value < 1000) {
            return count + 2;
        }

        if (value < 10000) {
            return count + 3;
        }

        value /= 10000;
        count += 4;
    }
}

// The count digits of a number (count is its digitCount), written from the last one two at a time.
char *putDigits(char *p, std::uint64_t value, int count) {
    char *const end = p + count;
    char *q = end;

    while (value > UINT32_MAX) {
        const auto pair = static_cast<std::uint32_t>(value % 100);
        value /= 100;
        q -= 2;
        std::memcpy(q, PAIRS.text + 2 * pair, 2);
    }

    auto small = static_cast<std::uint32_t>(value);

    while (small >= 100) {
        const std::uint32_t pair = small % 100;
        small /= 100;
        q -= 2;
        std::memcpy(q, PAIRS.text + 2 * pair, 2);
    }

    if (small >= 10) {
        std::memcpy(q - 2, PAIRS.text + 2 * small, 2);
    } else {
        q[-1] = static_cast<char>('0' + small);
    }

    return end;
}

char *putUnsigned(char *p, std::uint64_t value) {
    return putDigits(p, value, digitCount(value));
}

// Decimal.toString and WideDecimal: the digits of a number (count is the digitCount of its magnitude) with its sign
// and a dot in front of the last fraction digits, or "0.", zeros and the digits when the number has fewer digits.
char *putWithDot(char *p, bool negative, std::uint64_t magnitude, int count, int fraction) {
    if (negative) {
        *p++ = '-';
    }

    const int whole = count - fraction;

    if (whole > 0) {
        // The fraction digits from the last one, the dot, then the whole digits.
        char *const end = p + count + 1;
        char *q = end;
        int left = fraction;

        for (; left >= 2; left -= 2) {
            const auto pair = static_cast<std::uint32_t>(magnitude % 100);
            magnitude /= 100;
            q -= 2;
            std::memcpy(q, PAIRS.text + 2 * pair, 2);
        }

        if (left != 0) {
            *--q = static_cast<char>('0' + magnitude % 10);
            magnitude /= 10;
        }

        q[-1] = '.';
        putDigits(p, magnitude, whole);
        return end;
    }

    *p++ = '0';
    *p++ = '.';
    std::memset(p, '0', static_cast<std::size_t>(-whole));
    return putDigits(p - whole, magnitude, count);
}

std::uint64_t magnitudeOf(std::int64_t value) {
    const auto magnitude = static_cast<std::uint64_t>(value);
    return value < 0 ? 0 - magnitude : magnitude;
}

// The 8 digits of a number below 10^8 (the zeros in front included) as the bytes of a word from its lowest byte, the
// values 0 to 9 rather than the chars. In the lanes of the word: the halves of 4 digits, their pairs and their digits,
// each a division by a multiplication (exact below 10000 and below 100).
DXFG_TAPE_INLINE std::uint64_t eightDigits(std::uint32_t value) {
    const std::uint64_t halves = value / 10000 | std::uint64_t{value % 10000} << 32;
    const std::uint64_t hundreds = (halves * 10486 >> 20) & 0x0000007F0000007F;
    const std::uint64_t pairs = hundreds | (halves - hundreds * 100) << 16;
    const std::uint64_t tens = (pairs * 103 >> 10) & 0x000F000F000F000F;
    return tens | (pairs - tens * 10) << 8;
}

// Stores the bytes of a word from its lowest one.
void storeWord(char *p, std::uint64_t word) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    word = __builtin_bswap64(word);
#endif
    std::memcpy(p, &word, sizeof(word));
}

// The zero bits of a nonzero word above its highest one bit and below its lowest one bit.
unsigned highZeroBits(std::uint64_t word) {
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long index = 0;
    _BitScanReverse64(&index, word);
    return 63 - static_cast<unsigned>(index);
#else
    return static_cast<unsigned>(__builtin_clzll(word));
#endif
}

unsigned lowZeroBits(std::uint64_t word) {
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long index = 0;
    _BitScanForward64(&index, word);
    return static_cast<unsigned>(index);
#else
    return static_cast<unsigned>(__builtin_ctzll(word));
#endif
}

char *putText(char *p, const char *text) {
    const std::size_t size = std::strlen(text);
    std::memcpy(p, text, size);
    return p + size;
}

char *put2(char *p, std::int32_t value) {
    std::memcpy(p, PAIRS.text + 2 * value, 2);
    return p + 2;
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

constexpr std::uint64_t ONES = 0x0101010101010101;
constexpr std::uint64_t HIGHS = 0x8080808080808080;

// Whether a byte of a word is 0 (the high bit of its byte set, the bits above the first zero byte may be wrong).
constexpr std::uint64_t zeroBytes(std::uint64_t word) {
    return (word - ONES) & ~word & HIGHS;
}

// The high bits of the bytes of 8 chars that TextCoding.encode does not keep as they are (non-zero when any).
constexpr std::uint64_t escapedBytes(std::uint64_t word) {
    const std::uint64_t below = (word - 0x20 * ONES) & ~word & HIGHS; // < 0x20
    const std::uint64_t above = ((word + ONES) | word) & HIGHS;       // >= 0x7F
    return below | above | zeroBytes(word ^ ('\\' * ONES)) | zeroBytes(word ^ ('"' * ONES));
}

// TextCoding.encode of UTF-8 text, each char as its UTF-16 units; space tells whether the text has a space.
char *putEncoded(char *p, const char *text, std::size_t size, bool &space) {
    const auto *bytes = reinterpret_cast<const unsigned char *>(text);

    for (std::size_t i = 0; i < size;) {
        // 8 chars at a time while they need no escapes.
        if (size - i >= 8) {
            std::uint64_t word;
            std::memcpy(&word, bytes + i, 8);

            if (escapedBytes(word) == 0) {
                space = space || zeroBytes(word ^ (' ' * ONES)) != 0;
                std::memcpy(p, &word, 8);
                p += 8;
                i += 8;
                continue;
            }
        }

        const unsigned char c = bytes[i];

        if (PLAIN.flags[c]) {
            space = space || c == ' ';
            *p++ = static_cast<char>(c);
            i++;
            continue;
        }

        if (c < 0x80) {
            p = putUnit(p, c);
            i++;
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

// The token written from start to end put in quotes when it is empty or has a space (the escapes have none).
char *quoteToken(char *start, char *end, bool quote) {
    if (!quote) {
        return end;
    }

    std::memmove(start + 1, start, static_cast<std::size_t>(end - start));
    *start = '"';
    end[1] = '"';
    return end + 2;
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
    bool space = false;
    char *const end = putEncoded(p, text, size, space);
    return quoteToken(p, end, size == 0 || space);
}

char *putNullToken(char *p) {
    return putText(p, "\\NULL");
}

char *putToken(char *p, const char *prefix, const char *text, std::size_t size) {
    const std::size_t prefixSize = std::strlen(prefix);
    bool space = false;
    char *end = putEncoded(p, prefix, prefixSize, space);
    end = putEncoded(end, text, size, space);
    return quoteToken(p, end, (prefixSize == 0 && size == 0) || space);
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

    const std::uint64_t magnitude = magnitudeOf(mantissa);
    return putWithDot(p, mantissa < 0, magnitude, digitCount(magnitude), precision);
}

namespace {

// The bias of the rank of a WideDecimal, and the largest scale (rank - WIDE_BIAS) and the limit of the magnitude that
// putShortWide() takes.
constexpr int WIDE_BIAS = 128;
constexpr unsigned SHORT_WIDE_SCALE = 8;
constexpr std::uint64_t SHORT_WIDE_LIMIT = 10000000000000000; // 10^16

// putWideDecimal() of a magnitude from 1 below SHORT_WIDE_LIMIT and a scale up to SHORT_WIDE_SCALE, nullptr when the
// text is in the scientific notation (an integer with 7 zeros or more at its end, 7 zeros or more after the dot) or
// the magnitude has 8 zeros or more at its end. Without branches on the numbers of the digits and of the zeros, which
// vary from value to value, and without reading back what it stores: the 16 digits (the zeros in front included) in
// two words, the whole ones stored as 16 chars from the first one, the dot and the 8 last digits after them, then the
// end moved by the counts. It stores up to 26 chars after p, within MAX_FIELD_TEXT.
DXFG_TAPE_INLINE char *putShortWide(char *p, bool negative, std::uint64_t magnitude, unsigned scale) {
    constexpr std::uint64_t ZEROS = '0' * ONES;

    if (magnitude < 100000000 && scale < 8) {
        // The same with one word, the most frequent case: the digits and the "0" before the dot fit 8 chars.
        const std::uint64_t digits = eightDigits(static_cast<std::uint32_t>(magnitude));
        const unsigned count = 8 - lowZeroBits(digits) / 8;
        const unsigned zeros = highZeroBits(digits) / 8;

        if (zeros >= scale + 7 || scale > count + 6) {
            return nullptr;
        }

        const unsigned length = count > scale ? count : scale + 1;
        const unsigned fraction = scale - (zeros < scale ? zeros : scale);
        const std::uint64_t chars = digits + ZEROS;

        if (negative) {
            *p++ = '-';
        }

        storeWord(p, chars >> 8 * (8 - length));
        p += length - scale;
        *p = '.';
        storeWord(p + 1, chars >> (8 * (8 - scale) & 63));
        return p + fraction + (fraction != 0);
    }

    const auto upper = static_cast<std::uint32_t>(magnitude / 100000000);
    const std::uint64_t high = eightDigits(upper);
    const std::uint64_t low = eightDigits(static_cast<std::uint32_t>(magnitude - std::uint64_t{upper} * 100000000));

    if (low == 0) {
        return nullptr;
    }

    // The digits from the first one other than 0, and the zeros at the end of the magnitude (fewer than 8 here).
    const unsigned count = high != 0 ? 16 - lowZeroBits(high) / 8 : 8 - lowZeroBits(low) / 8;
    const unsigned zeros = highZeroBits(low) / 8;

    if (zeros >= scale + 7 || scale > count + 6) {
        return nullptr;
    }

    // The digits with a "0" before the dot when the number is below 1, and the digits of the fraction without the
    // zeros at its end.
    const unsigned length = count > scale ? count : scale + 1;
    const unsigned fraction = scale - (zeros < scale ? zeros : scale);
    // The 16 chars without the 16 - length first ones: a shift of the two words as one number of 128 bits. The length
    // is at least 9 here (more than 8 digits or a scale of 8), so the shift stays within the high word.
    const std::uint64_t first = high + ZEROS;
    const std::uint64_t second = low + ZEROS;
    const unsigned shift = 8 * (16 - length);

    if (negative) {
        *p++ = '-';
    }

    storeWord(p, first >> shift | (second << 1) << (63 - shift));
    storeWord(p + 8, second >> shift);
    p += length - scale;
    *p = '.';
    // The last scale digits (all 8 chars for a scale of 0, which the end leaves out).
    storeWord(p + 1, (low + ZEROS) >> (8 * (8 - scale) & 63));
    return p + fraction + (fraction != 0);
}

// putWideDecimal() of the numbers that putShortWide() does not take, out of line: the registers that it saves would
// cost the short way.
#if defined(_MSC_VER) && !defined(__clang__)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
char *putLongWide(char *p, std::int64_t significand, int rank) {
    static constexpr int BIAS = WIDE_BIAS;
    static constexpr int EXACT_LONG_POWERS = 18;
    static constexpr int MAX_LEADING_ZEROES = 6;
    static constexpr int MAX_TRAILING_ZEROES = 6;
    static constexpr std::int64_t SCIENTIFIC_MODULO = 10000000;

    if (rank == 0) {
        return putText(p, significand == 0 ? "NaN" : significand > 0 ? "Infinity" : "-Infinity");
    }

    if (significand == 0) {
        *p++ = '0';
        return p;
    }

    // toIntegerString: an integer that needs no scientific notation, so with fewer than 7 zeros at its end
    // (SCIENTIFIC_MODULO). A smaller rank multiplies the significand, and the multiplication of Java wraps around.
    if (rank < BIAS && BIAS - rank <= MAX_TRAILING_ZEROES) {
        const std::int64_t pow10 = POWERS[BIAS - rank];
        const auto result =
            static_cast<std::int64_t>(static_cast<std::uint64_t>(significand) * static_cast<std::uint64_t>(pow10));

        if (result / pow10 == significand && result % SCIENTIFIC_MODULO != 0) {
            return putLong(p, result);
        }
    }

    // The zeros at the end of the significand, counted once: they also decide toIntegerString for rank >= BIAS, where
    // the integer is the significand without rank - BIAS of them.
    int zeros = 0;

    while (significand % 10 == 0) {
        significand /= 10;
        zeros++;
    }

    if (rank >= BIAS && rank - BIAS <= EXACT_LONG_POWERS && zeros >= rank - BIAS && zeros - (rank - BIAS) < 7) {
        return putLong(p, significand * POWERS[zeros - (rank - BIAS)]);
    }

    // appendFractionalOrScientific of the significand without the zeros.
    rank -= zeros;
    const bool negative = significand < 0;
    const std::uint64_t magnitude = magnitudeOf(significand);
    const int count = digitCount(magnitude);

    if (rank > BIAS) {
        if (count - (rank - BIAS) >= -MAX_LEADING_ZEROES) {
            return putWithDot(p, negative, magnitude, count, rank - BIAS);
        }
    } else if (BIAS - rank <= MAX_TRAILING_ZEROES) {
        if (negative) {
            *p++ = '-';
        }

        p = putDigits(p, magnitude, count);
        std::memset(p, '0', static_cast<std::size_t>(BIAS - rank));
        return p + (BIAS - rank);
    }

    // The scientific notation: the first digit, the others after a dot, and the exponent.
    if (negative) {
        *p++ = '-';
    }

    putDigits(p, magnitude, count);

    if (count != 1) {
        std::memmove(p + 2, p + 1, static_cast<std::size_t>(count - 1));
        p[1] = '.';
        p += count + 1;
    } else {
        p++;
    }

    *p++ = 'E';
    return putLong(p, BIAS - rank + count - 1);
}

} // namespace

char *putWideDecimal(char *p, std::int64_t wide) {
    const std::int64_t significand = wide >> 8;
    const int rank = static_cast<int>(wide & 0xFF);
    const std::uint64_t magnitude = magnitudeOf(significand);
    // A rank below WIDE_BIAS (NaN and infinities included) and a significand of 0 take the other way.
    const auto scale = static_cast<unsigned>(rank - WIDE_BIAS);

    if (scale <= SHORT_WIDE_SCALE && magnitude - 1 < SHORT_WIDE_LIMIT - 1) {
        char *const end = putShortWide(p, significand < 0, magnitude, scale);

        if (end != nullptr) {
            return end;
        }
    }

    return putLongWide(p, significand, rank);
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

TimeFormat::TimeFormat(ZoneOffset offset)
    : offset_(offset), cache_(), zoneSpan_(INT64_MIN), zoneOffset_(0), zoneSteady_(false) {
    for (Entry &entry : cache_) {
        entry.second = INT64_MIN; // out of the range: never a key
    }
}

std::int32_t TimeFormat::offsetAt(std::int64_t second) {
    const std::int64_t span = floorDiv(second, ZONE_SPAN);

    if (span != zoneSpan_) {
        const std::int64_t first = span * ZONE_SPAN;
        zoneSpan_ = span;
        zoneOffset_ = offset_(first);
        zoneSteady_ = offset_(first + ZONE_SPAN - 1) == zoneOffset_;
    }

    return zoneSteady_ ? zoneOffset_ : offset_(second);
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

void TimeFormat::fill(Entry &entry, std::int64_t second) {
    // TimeFormat.formatFast: the date and the time of day of the local time, and the offset as +hhmm (its seconds
    // dropped).
    const std::int32_t offset = offsetAt(second);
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
