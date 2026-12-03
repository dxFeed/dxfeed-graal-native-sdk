// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_TEXT_FORMAT_HPP
#define DXFG_TAPE_TEXT_FORMAT_HPP

#include "encoding.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

/// The text forms of a text tape of QD: the tokens of TextCoding and the text forms of the fields
/// (DataIntField.toString and the like), each written at p with the end returned. Nothing here allocates.
namespace dxfg::tape::text {

/// The most chars of a number of a field in its text form, a time with its zone and a short string as a token
/// included (8 chars of 6 each and the quotes).
constexpr std::size_t MAX_FIELD_TEXT = 56;

/// The most chars of a token per byte of its UTF-8 text (a char as \uXXXX), and of the quotes around it.
constexpr std::size_t MAX_TOKEN_PER_BYTE = 6;
constexpr std::size_t TOKEN_QUOTES = 2;

/// The inline parts of the hot paths, called for each field: the usual cases here, the rest in text_format.cpp.
namespace detail {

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

// The chars of a token that need nothing: those that TextCoding.encode keeps as they are, but the space (which puts
// the token in quotes).
struct TokenChars {
    bool flags[256];

    constexpr TokenChars() : flags() {
        for (int c = 0x21; c <= 0x7E; c++) {
            flags[c] = c != '\\' && c != '"';
        }
    }
};

inline constexpr TokenChars TOKEN_CHARS{};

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
inline void storeWord(char *p, std::uint64_t word) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    word = __builtin_bswap64(word);
#endif
    std::memcpy(p, &word, sizeof(word));
}

// The zero bits of a nonzero word above its highest one bit and below its lowest one bit.
inline unsigned highZeroBits(std::uint64_t word) {
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long index = 0;
    _BitScanReverse64(&index, word);
    return 63 - static_cast<unsigned>(index);
#else
    return static_cast<unsigned>(__builtin_clzll(word));
#endif
}

inline unsigned lowZeroBits(std::uint64_t word) {
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long index = 0;
    _BitScanForward64(&index, word);
    return static_cast<unsigned>(index);
#else
    return static_cast<unsigned>(__builtin_ctzll(word));
#endif
}

inline std::uint64_t magnitudeOf(std::int64_t value) {
    const auto magnitude = static_cast<std::uint64_t>(value);
    return value < 0 ? 0 - magnitude : magnitude;
}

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

        if (scale == 0) {
            // An integer: the digits alone, without the dot and the fraction.
            if (zeros >= 7) {
                return nullptr;
            }

            if (negative) {
                *p++ = '-';
            }

            storeWord(p, (digits + ZEROS) >> 8 * (8 - count));
            return p + count;
        }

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

// putWideDecimal() of the numbers that putShortWide() does not take.
char *putLongWide(char *p, std::int64_t significand, int rank);

// putToken() after its first done chars, which are written at p and need nothing.
char *putTokenRest(char *p, const char *text, std::size_t size, std::size_t done);

// putShortString() of any value.
char *putShortStringOther(char *p, std::int32_t value);

// The range of TimeFormat: from 0001-01-01 (a day before, for the zones) to 9999-12-31 (two days after).
constexpr std::int64_t DAY_MILLIS = 86400000;
constexpr std::int64_t MIN_TIME = (-719162 - 1) * DAY_MILLIS;
constexpr std::int64_t MAX_TIME = (2932896 + 2) * DAY_MILLIS;

} // namespace detail

/// Long.toString.
char *putLong(char *p, std::int64_t value);

/// TextQTPComposer.write of a token of UTF-8 text: TextCoding.encode (the chars from ' ' to '~' but '\\' and '"' as
/// they are, \0 \t \n \r \f \\ \" and \uXXXX for the others, a char above U+FFFF as its two surrogates), in quotes
/// when it has a space or is empty. The text must be valid UTF-8 (the writer checks it).
DXFG_TAPE_INLINE char *putToken(char *p, const char *text, std::size_t size) {
    // The chars that need nothing (most tokens have only them), 8 at a time and then one by one.
    std::size_t done = 0;

    for (; size - done >= 8; done += 8) {
        std::uint64_t word;
        std::memcpy(&word, text + done, sizeof(word));

        if ((detail::escapedBytes(word) | detail::zeroBytes(word ^ (' ' * detail::ONES))) != 0) {
            break;
        }

        std::memcpy(p + done, &word, sizeof(word));
    }

    for (; done < size && detail::TOKEN_CHARS.flags[static_cast<unsigned char>(text[done])]; done++) {
        p[done] = text[done];
    }

    return done == size && size != 0 ? p + size : detail::putTokenRest(p, text, size, done);
}

/// putToken() of the null string: \NULL.
char *putNullToken(char *p);

/// putToken() of a prefix (printable ASCII) followed by UTF-8 text, as one token.
char *putToken(char *p, const char *prefix, const char *text, std::size_t size);

/// The token of a UTF_CHAR field (CompactCharField.toString): the char of the low 16 bits of the value.
char *putUtfChar(char *p, std::int32_t value);

/// The token of a SHORT_STRING field (ShortString.decode of the int widened to a long): the non-zero bytes from the
/// highest one as chars, \NULL for 0. It may store chars after the end it returns, up to 5 from p.
DXFG_TAPE_INLINE char *putShortString(char *p, std::int32_t value) {
    if (value == 0) {
        std::memcpy(p, "\\NULL", 5);
        return p + 5;
    }

    // The usual short string: 1 to 4 chars from the low end of a positive int, none of them a space or a char to
    // escape (0 among them). The bytes above its chars take a plain char for the check of all 8 at once.
    if (value > 0) {
        const auto code = static_cast<std::uint32_t>(value);
        const unsigned count = 8 - detail::highZeroBits(code) / 8;
        const std::uint64_t word = code | std::uint64_t{0x4141414141414141} << 8 * count;

        if ((detail::escapedBytes(word) | detail::zeroBytes(word ^ (' ' * detail::ONES))) == 0) {
            // The chars from the highest one: the int shifted up to its highest byte, stored from that byte.
            const std::uint32_t chars = code << 8 * (4 - count);
            p[0] = static_cast<char>(chars >> 24);
            p[1] = static_cast<char>(chars >> 16);
            p[2] = static_cast<char>(chars >> 8);
            p[3] = static_cast<char>(chars);
            return p + count;
        }
    }

    return detail::putShortStringOther(p, value);
}

/// Decimal.toString of a DECIMAL field.
char *putDecimal(char *p, std::int32_t decimal);

/// WideDecimal.toString of a WIDE_DECIMAL field. It may store chars after the end it returns, up to MAX_FIELD_TEXT
/// from p.
DXFG_TAPE_INLINE char *putWideDecimal(char *p, std::int64_t wide) {
    const std::int64_t significand = wide >> 8;
    const int rank = static_cast<int>(wide & 0xFF);
    const std::uint64_t magnitude = detail::magnitudeOf(significand);
    // A rank below WIDE_BIAS (NaN and infinities included) and a significand of 0 take the other way.
    const auto scale = static_cast<unsigned>(rank - detail::WIDE_BIAS);

    if (scale <= detail::SHORT_WIDE_SCALE && magnitude - 1 < detail::SHORT_WIDE_LIMIT - 1) {
        char *const end = detail::putShortWide(p, significand < 0, magnitude, scale);

        if (end != nullptr) {
            return end;
        }
    }

    return detail::putLongWide(p, significand, rank);
}

/// The text of a SEQUENCE field (SequenceField.toString): "<millis>:<sequence>" when the milliseconds are not 0.
char *putSequence(char *p, std::int32_t value);

/// The text of a DATE field (DateField.toString): the yyyymmdd of the day, 0 for 0.
char *putDate(char *p, std::int32_t dayId);

/// DayUtil.getYearMonthDayByDayId: the yyyymmdd of a day since the epoch, with the int arithmetic of Java.
std::int32_t yearMonthDay(std::int32_t dayId);

/// The offset of the local time zone from UTC at a time in seconds, in seconds.
using ZoneOffset = std::int32_t (*)(std::int64_t utcSeconds);

/// The offset of the local time zone of the C runtime (platform.hpp). The C runtime of Windows converts no time
/// before 1970 or after the year 3000: those take the offset of the nearest time it converts (exact for a zone
/// without changes of its offset).
std::int32_t localZoneOffset(std::int64_t utcSeconds);

/// TimeFormat.DEFAULT.withTimeZone() of QD (and withMillis()): "yyyyMMdd-HHmmss[.SSS]+hhmm" in the local time zone,
/// "0" for 0 and Long.toString for a time out of its range. The text of the last seconds is cached, and so is the
/// offset of the zone in the last ZONE_SPAN seconds when it is the same at their first and last second.
class TimeFormat {
  public:
    explicit TimeFormat(ZoneOffset offset = &localZoneOffset);

    /// The text of a time in milliseconds since the epoch; MAX_FIELD_TEXT chars at most.
    DXFG_TAPE_INLINE char *format(char *p, std::int64_t timeMillis, bool millis) {
        // The usual time inline: after 1970, its second in the cache; the other times out of line.
        if (timeMillis > 0 && timeMillis <= detail::MAX_TIME) {
            const std::int64_t second = timeMillis / 1000;
            const Entry &entry = cache_[static_cast<std::uint64_t>(second) % CACHE_SIZE];

            if (entry.second == second && entry.valid) {
                std::memcpy(p, entry.text, 15);
                p += 15;

                if (millis) {
                    const auto part = static_cast<std::uint32_t>(timeMillis - second * 1000);
                    p[0] = '.';
                    p[1] = static_cast<char>('0' + part / 100);
                    p[2] = static_cast<char>('0' + part / 10 % 10);
                    p[3] = static_cast<char>('0' + part % 10);
                    p += 4;
                }

                std::memcpy(p, entry.text + 15, 5);
                return p + 5;
            }
        }

        return formatOther(p, timeMillis, millis);
    }

    /// The span of the cached offset: no zone changes its offset twice in a quarter of an hour, so an offset that is
    /// the same at both ends of the span holds in the whole span.
    static constexpr std::int64_t ZONE_SPAN = 900;

  private:
    static constexpr int CACHE_SIZE = 8;

    // The text of a second without the milliseconds: "yyyyMMdd-HHmmss" and "+hhmm"; valid is false when the date is
    // out of the range of TimeFormat.
    struct Entry {
        std::int64_t second;
        bool valid;
        char text[20];
    };

    // format() of any time: the ones that format() does not take inline, the cache misses among them.
    char *formatOther(char *p, std::int64_t timeMillis, bool millis);
    void fill(Entry &entry, std::int64_t second);

    // The offset of the zone at a second: the cached one of its span, or offset_ in a span with a change.
    std::int32_t offsetAt(std::int64_t second);

    ZoneOffset offset_;
    Entry cache_[CACHE_SIZE];
    std::int64_t zoneSpan_;  // the number of the span of zoneOffset_ (second / ZONE_SPAN rounded down)
    std::int32_t zoneOffset_; // the offset in the whole span when zoneSteady_
    bool zoneSteady_;
};

} // namespace dxfg::tape::text

#endif // DXFG_TAPE_TEXT_FORMAT_HPP
