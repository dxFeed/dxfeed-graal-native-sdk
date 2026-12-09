// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_ENCODING_HPP
#define DXFG_TAPE_ENCODING_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(_MSC_VER) && !defined(__clang__)
#    include <intrin.h>
#    include <stdlib.h>
#endif

/// The primitive encodings of the binary QTP format, byte for byte those of QD: the compact numbers and the UTF chars
/// of com.devexperts.io.BufferedOutput, the char arrays of com.devexperts.io.IOUtil and the symbol ciphers of
/// com.devexperts.qd.kit.PentaCodec. Each function writes at p and returns the end; the caller provides the room.
// The primitives of the hot path are inlined into the calls of the writer: MSVC does not inline the larger ones itself.
#if defined(_MSC_VER) && !defined(__clang__)
#    define DXFG_TAPE_INLINE __forceinline
#else
#    define DXFG_TAPE_INLINE inline __attribute__((always_inline))
#endif

namespace dxfg::tape::encoding {

/// The most bytes of a compact long (9) and of a compact int (5).
constexpr std::size_t MAX_COMPACT_LONG = 9;
constexpr std::size_t MAX_COMPACT_INT = 5;

/// The largest Unicode code point.
constexpr std::uint32_t MAX_CODE_POINT = 0x10FFFF;

DXFG_TAPE_INLINE unsigned char *putInt32(unsigned char *p, std::uint32_t u) {
    p[0] = static_cast<unsigned char>(u >> 24);
    p[1] = static_cast<unsigned char>(u >> 16);
    p[2] = static_cast<unsigned char>(u >> 8);
    p[3] = static_cast<unsigned char>(u);
    return p + 4;
}

/// BufferedOutput.writeCompactInt: 1 to 5 bytes.
DXFG_TAPE_INLINE unsigned char *putCompactInt(unsigned char *p, std::int32_t v) {
    const auto u = static_cast<std::uint32_t>(v);

    if (v >= 0) {
        if (v < 0x40) {
            *p++ = static_cast<unsigned char>(u);
        } else if (v < 0x2000) {
            *p++ = static_cast<unsigned char>(0x80 | u >> 8);
            *p++ = static_cast<unsigned char>(u);
        } else if (v < 0x100000) {
            *p++ = static_cast<unsigned char>(0xC0 | u >> 16);
            *p++ = static_cast<unsigned char>(u >> 8);
            *p++ = static_cast<unsigned char>(u);
        } else if (v < 0x8000000) {
            p = putInt32(p, 0xE0000000u | u);
        } else {
            *p++ = 0xF0;
            p = putInt32(p, u);
        }
    } else {
        if (v >= -0x40) {
            *p++ = static_cast<unsigned char>(u & 0x7F);
        } else if (v >= -0x2000) {
            *p++ = static_cast<unsigned char>(0xBF & u >> 8);
            *p++ = static_cast<unsigned char>(u);
        } else if (v >= -0x100000) {
            *p++ = static_cast<unsigned char>(0xDF & u >> 16);
            *p++ = static_cast<unsigned char>(u >> 8);
            *p++ = static_cast<unsigned char>(u);
        } else if (v >= -0x8000000) {
            p = putInt32(p, 0xEFFFFFFFu & u);
        } else {
            *p++ = 0xF7;
            p = putInt32(p, u);
        }
    }

    return p;
}

/// BufferedOutput.writeCompactLong: the compact int form when the value fits an int, else 5 to 9 bytes.
DXFG_TAPE_INLINE unsigned char *putCompactLong(unsigned char *p, std::int64_t v) {
    if (v == static_cast<std::int32_t>(v)) {
        return putCompactInt(p, static_cast<std::int32_t>(v));
    }

    const auto hi = static_cast<std::int32_t>(static_cast<std::uint64_t>(v) >> 32);
    const auto h = static_cast<std::uint32_t>(hi);

    if (hi >= 0) {
        if (hi < 0x04) {
            *p++ = static_cast<unsigned char>(0xF0 | h);
        } else if (hi < 0x200) {
            *p++ = static_cast<unsigned char>(0xF8 | h >> 8);
            *p++ = static_cast<unsigned char>(h);
        } else if (hi < 0x10000) {
            *p++ = 0xFC;
            *p++ = static_cast<unsigned char>(h >> 8);
            *p++ = static_cast<unsigned char>(h);
        } else if (hi < 0x800000) {
            p = putInt32(p, 0xFE000000u | h);
        } else {
            *p++ = 0xFF;
            p = putInt32(p, h);
        }
    } else {
        if (hi >= -0x04) {
            *p++ = static_cast<unsigned char>(0xF7 & h);
        } else if (hi >= -0x200) {
            *p++ = static_cast<unsigned char>(0xFB & h >> 8);
            *p++ = static_cast<unsigned char>(h);
        } else if (hi >= -0x10000) {
            *p++ = 0xFD;
            *p++ = static_cast<unsigned char>(h >> 8);
            *p++ = static_cast<unsigned char>(h);
        } else if (hi >= -0x800000) {
            p = putInt32(p, 0xFEFFFFFFu & h);
        } else {
            *p++ = 0xFF;
            p = putInt32(p, h);
        }
    }

    return putInt32(p, static_cast<std::uint32_t>(v));
}

/// Copies size bytes like memcpy, inline for up to 64 bytes: overlapping loads and stores of words touch only the bytes
/// of both ranges. The copies of a record (a symbol, the fields) are short and of varying size, where a call of memcpy
/// costs more than the copy.
DXFG_TAPE_INLINE void copyShort(unsigned char *dst, const void *source, std::size_t size) {
    const auto *src = static_cast<const unsigned char *>(source);

    if (size >= 8 && size <= 64) {
        std::uint64_t a, b, c, d;

        if (size <= 16) {
            std::memcpy(&a, src, 8);
            std::memcpy(&b, src + size - 8, 8);
            std::memcpy(dst, &a, 8);
            std::memcpy(dst + size - 8, &b, 8);
        } else {
            // The first 16 or 32 bytes and the last 16 or 32 bytes.
            const std::size_t half = size <= 32 ? 16 : 32;

            for (std::size_t i = 0; i < half; i += 16) {
                std::memcpy(&a, src + i, 8);
                std::memcpy(&b, src + i + 8, 8);
                std::memcpy(&c, src + size - half + i, 8);
                std::memcpy(&d, src + size - half + i + 8, 8);
                std::memcpy(dst + i, &a, 8);
                std::memcpy(dst + i + 8, &b, 8);
                std::memcpy(dst + size - half + i, &c, 8);
                std::memcpy(dst + size - half + i + 8, &d, 8);
            }
        }
    } else if (size >= 4 && size < 8) {
        std::uint32_t a, b;
        std::memcpy(&a, src, 4);
        std::memcpy(&b, src + size - 4, 4);
        std::memcpy(dst, &a, 4);
        std::memcpy(dst + size - 4, &b, 4);
    } else if (size >= 2 && size < 4) {
        std::uint16_t a, b;
        std::memcpy(&a, src, 2);
        std::memcpy(&b, src + size - 2, 2);
        std::memcpy(dst, &a, 2);
        std::memcpy(dst + size - 2, &b, 2);
    } else if (size == 1) {
        *dst = *src;
    } else if (size != 0) {
        std::memcpy(dst, src, size);
    }
}

/// Copies size bytes like memcpy and returns whether they are all ASCII, inline: words for 8 bytes or more (the last
/// one overlapping), else the bytes.
DXFG_TAPE_INLINE bool copyAscii(unsigned char *dst, const void *source, std::size_t size) {
    const auto *src = static_cast<const unsigned char *>(source);

    if (size >= 8) {
        std::uint64_t bits = 0;
        std::uint64_t word;

        for (std::size_t i = 0; i + 8 < size; i += 8) {
            std::memcpy(&word, src + i, 8);
            std::memcpy(dst + i, &word, 8);
            bits |= word;
        }

        std::memcpy(&word, src + size - 8, 8);
        std::memcpy(dst + size - 8, &word, 8);
        return ((bits | word) & 0x8080808080808080u) == 0;
    }

    unsigned bits = 0;

    for (std::size_t i = 0; i < size; i++) {
        dst[i] = src[i];
        bits |= src[i];
    }

    return bits < 0x80;
}

/// Whether size bytes at a and at b are equal, like memcmp() == 0, inline for up to 16 bytes.
DXFG_TAPE_INLINE bool equalShort(const unsigned char *a, const unsigned char *b, std::size_t size) {
    if (size >= 8 && size <= 16) {
        std::uint64_t a0, a1, b0, b1;
        std::memcpy(&a0, a, 8);
        std::memcpy(&a1, a + size - 8, 8);
        std::memcpy(&b0, b, 8);
        std::memcpy(&b1, b + size - 8, 8);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0;
    }

    return std::memcmp(a, b, size) == 0;
}

/// The form of a compact number of up to 8 bytes by the index of the highest bit of 2 * s + 1, where s is the value with
/// the sign folded in: n bytes hold n - 1 ones and a zero, then the low 7 * n bits of the signed value, written as the
/// high bytes of a big-endian word ((value & mask | prefix) << shift). 9 bytes: 0xFF and 64 bits.
struct CompactForm {
    std::uint64_t mask;
    std::uint64_t prefix;
    std::uint32_t shift;
    std::uint32_t size;
};

struct CompactForms {
    CompactForm forms[64];

    constexpr CompactForms() : forms{} {
        for (std::uint32_t high = 0; high < 64; high++) {
            const std::uint32_t n = (high + 7) / 7 < 9 ? (high + 7) / 7 : 9;
            const std::uint32_t bits = 7 * n;
            forms[high].size = n;

            if (n < 9) {
                forms[high].mask = (std::uint64_t{1} << bits) - 1;
                forms[high].prefix = std::uint64_t{(1u << n) - 2} << bits;
                forms[high].shift = 64 - 8 * n;
            }
        }
    }
};

inline constexpr CompactForms COMPACT_FORMS{};
DXFG_TAPE_INLINE std::uint64_t bigEndian64(std::uint64_t u) {
#if defined(_MSC_VER) && !defined(__clang__)
    return _byteswap_uint64(u);
#elif defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return u;
#else
    return __builtin_bswap64(u);
#endif
}

/// The bytes of putCompactLong(v) without branches on the length: the same bytes, but it stores 8 or 9 bytes whatever
/// the length, so the caller provides MAX_COMPACT_LONG bytes of room. Branches on the length are mispredicted when the
/// lengths of the values vary.
DXFG_TAPE_INLINE unsigned char *putCompactWide(unsigned char *p, std::int64_t v) {
    const auto u = static_cast<std::uint64_t>(v);
    const std::uint64_t s = u ^ static_cast<std::uint64_t>(v >> 63);
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long high = 0;
    _BitScanReverse64(&high, s << 1 | 1);
#else
    const auto high = static_cast<unsigned>(63 - __builtin_clzll(s << 1 | 1));
#endif
    const CompactForm &form = COMPACT_FORMS.forms[high];

    if (form.size == 9) {
        *p = 0xFF;
        const std::uint64_t word = bigEndian64(u);
        std::memcpy(p + 1, &word, sizeof(word));
        return p + 9;
    }

    const std::uint64_t word = bigEndian64(((u & form.mask) | form.prefix) << form.shift);
    std::memcpy(p, &word, sizeof(word));
    return p + form.size;
}

/// putCompactWide() of an int (up to 5 bytes): it stores 8 bytes, so the caller provides 8 bytes of room.
DXFG_TAPE_INLINE unsigned char *putCompactWide(unsigned char *p, std::int32_t v) {
    const auto u = static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
    const auto s = static_cast<std::uint32_t>(v ^ (v >> 31));
#if defined(_MSC_VER) && !defined(__clang__)
    unsigned long high = 0;
    _BitScanReverse64(&high, std::uint64_t{s} << 1 | 1);
#else
    const auto high = static_cast<unsigned>(63 - __builtin_clzll(std::uint64_t{s} << 1 | 1));
#endif
    const CompactForm &form = COMPACT_FORMS.forms[high];
    const std::uint64_t word = bigEndian64(((u & form.mask) | form.prefix) << form.shift);
    std::memcpy(p, &word, sizeof(word));
    return p + form.size;
}

/// IOUtil.getCompactLength: the number of bytes of putCompactLong(v).
inline std::size_t compactLength(std::int64_t v) {
    unsigned char bytes[MAX_COMPACT_LONG];
    return static_cast<std::size_t>(putCompactLong(bytes, v) - bytes);
}

/// BufferedOutput.writeUTFChar: UTF-8 of a code point up to 0x10FFFF; a surrogate is a 3-byte unit of its own.
DXFG_TAPE_INLINE unsigned char *putUtfChar(unsigned char *p, std::uint32_t c) {
    if (c <= 0x7F) {
        *p++ = static_cast<unsigned char>(c);
    } else if (c <= 0x7FF) {
        *p++ = static_cast<unsigned char>(0xC0 | c >> 6);
        *p++ = static_cast<unsigned char>(0x80 | (c & 0x3F));
    } else if (c <= 0xFFFF) {
        *p++ = static_cast<unsigned char>(0xE0 | c >> 12);
        *p++ = static_cast<unsigned char>(0x80 | (c >> 6 & 0x3F));
        *p++ = static_cast<unsigned char>(0x80 | (c & 0x3F));
    } else {
        *p++ = static_cast<unsigned char>(0xF0 | c >> 18);
        *p++ = static_cast<unsigned char>(0x80 | (c >> 12 & 0x3F));
        *p++ = static_cast<unsigned char>(0x80 | (c >> 6 & 0x3F));
        *p++ = static_cast<unsigned char>(0x80 | (c & 0x3F));
    }

    return p;
}

/// Decodes one code point of strict UTF-8 (no overlong form, no surrogate, nothing above 0x10FFFF) at the start of
/// [p, p + size), size > 0. Returns the number of its bytes, or 0 when the bytes are not valid UTF-8.
inline std::size_t decodeUtf8(const unsigned char *p, std::size_t size, std::uint32_t &codePoint) {
    const std::uint32_t b0 = p[0];

    if (b0 < 0x80) {
        codePoint = b0;
        return 1;
    }

    std::size_t length;
    std::uint32_t minimum;

    if (b0 >= 0xC2 && b0 <= 0xDF) {
        length = 2;
        minimum = 0x80;
        codePoint = b0 & 0x1F;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        length = 3;
        minimum = 0x800;
        codePoint = b0 & 0x0F;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        length = 4;
        minimum = 0x10000;
        codePoint = b0 & 0x07;
    } else {
        return 0;
    }

    if (size < length) {
        return 0;
    }

    for (std::size_t i = 1; i < length; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            return 0;
        }

        codePoint = codePoint << 6 | (p[i] & 0x3F);
    }

    if (codePoint < minimum || codePoint > MAX_CODE_POINT || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
        return 0;
    }

    return length;
}

/// The measures of a UTF-8 string as QD writes it as a char array (IOUtil.writeCharArray): its length in UTF-16 units
/// and the number of its CESU-8 bytes (each UTF-16 unit as BufferedOutput.writeUTFChar writes it).
struct Utf16Measure {
    std::size_t units = 0;
    std::size_t bytes = 0;
};

/// Measures a UTF-8 string; false when it is not valid UTF-8.
inline bool measureUtf8(const char *text, std::size_t size, Utf16Measure &measure) {
    const auto *p = reinterpret_cast<const unsigned char *>(text);
    std::size_t units = 0;
    std::size_t bytes = 0;
    std::size_t i = 0;

    while (i < size) {
        if (p[i] < 0x80) {
            units++;
            bytes++;
            i++;
            continue;
        }

        std::uint32_t codePoint = 0;
        const std::size_t length = decodeUtf8(p + i, size - i, codePoint);

        if (length == 0) {
            return false;
        }

        if (codePoint > 0xFFFF) {
            units += 2;
            bytes += 6; // two surrogates of 3 bytes each
        } else {
            units++;
            bytes += codePoint <= 0x7FF ? 2 : 3;
        }

        i += length;
    }

    measure.units = units;
    measure.bytes = bytes;
    return true;
}

/// Writes the UTF-16 units of a valid UTF-8 string as BufferedOutput.writeUTFChar writes each of them (CESU-8: a code
/// point above 0xFFFF becomes two 3-byte surrogates).
inline unsigned char *putCesu8(unsigned char *out, const char *text, std::size_t size) {
    const auto *p = reinterpret_cast<const unsigned char *>(text);
    std::size_t i = 0;

    while (i < size) {
        if (p[i] < 0x80) {
            *out++ = p[i++];
            continue;
        }

        std::uint32_t codePoint = 0;
        const std::size_t length = decodeUtf8(p + i, size - i, codePoint);

        if (codePoint > 0xFFFF) {
            const std::uint32_t offset = codePoint - 0x10000;
            out = putUtfChar(out, 0xD800 + (offset >> 10));
            out = putUtfChar(out, 0xDC00 + (offset & 0x3FF));
        } else {
            out = putUtfChar(out, codePoint);
        }

        i += length;
    }

    return out;
}

/// The penta codes of PentaCodec: 'A'..'Z' are 1..26, '.' 27, '/' 28, '$' 29 (5 bits each); the other printable ASCII
/// chars except ' and ` get 10-bit codes from 0x3C0 in ASCII order; a char without a code has 0 bits.
struct PentaTable {
    std::uint16_t code[128] = {};
    std::uint8_t bits[128] = {};

    constexpr PentaTable() {
        for (int c = 'A'; c <= 'Z'; c++) {
            code[c] = static_cast<std::uint16_t>(c - 'A' + 1);
            bits[c] = 5;
        }

        code['.'] = 27;
        code['/'] = 28;
        code['$'] = 29;
        bits['.'] = 5;
        bits['/'] = 5;
        bits['$'] = 5;
        std::uint16_t next = 0x3C0;

        for (int c = ' '; c <= '~'; c++) {
            if (bits[c] != 0 || c == '\'' || c == '`') {
                continue;
            }

            code[c] = next++;
            bits[c] = 10;
        }
    }
};

inline constexpr PentaTable PENTA{};

/// PentaCodec.encode: the cipher of a symbol, or 0 when QD writes it as a string. The empty symbol has a cipher.
inline std::int32_t pentaCipher(const char *symbol, std::size_t size) {
    if (size > 7) {
        return 0;
    }

    std::int64_t penta = 0;
    int length = 0;

    for (std::size_t i = 0; i < size; i++) {
        const auto c = static_cast<unsigned char>(symbol[i]);

        if (c >= 128 || PENTA.bits[c] == 0) {
            return 0;
        }

        penta = (penta << PENTA.bits[c]) + PENTA.code[c];
        length += PENTA.bits[c];
    }

    if (length <= 30) {
        return static_cast<std::int32_t>(penta + 0x40000000);
    }

    if (length != 35) {
        return 0;
    }

    const auto low = static_cast<std::uint32_t>(penta & 0x3FFFFFFF);

    if (symbol[0] == '/') {
        return static_cast<std::int32_t>(low + 0x80000000u);
    }

    if (symbol[0] == '$') {
        return static_cast<std::int32_t>(low + 0xC0000000u);
    }

    return 0;
}

/// The most bytes of the cipher form of a symbol.
constexpr std::size_t MAX_PENTA = 5;

/// PentaCodec.WriterImpl.writeSymbol for a cipher: the shortest form by the value of the penta.
inline unsigned char *putPenta(unsigned char *p, std::int32_t cipher) {
    const auto c = static_cast<std::uint32_t>(cipher);
    const std::int64_t low = c & 0x3FFFFFFF;
    const std::int64_t penta = c >> 30 == 1 ? low : c >> 30 == 2 ? (std::int64_t{28} << 30) + low
                                                                 : (std::int64_t{29} << 30) + low;

    if (penta == 0) {
        *p++ = 0xFE;
    } else if (penta < 0x8000) {
        *p++ = static_cast<unsigned char>(penta >> 8);
        *p++ = static_cast<unsigned char>(penta);
    } else if (penta < 0x100000) {
        *p++ = static_cast<unsigned char>(0xE0 | penta >> 16);
        *p++ = static_cast<unsigned char>(penta >> 8);
        *p++ = static_cast<unsigned char>(penta);
    } else if (penta < 0x40000000) {
        p = putInt32(p, 0x80000000u | static_cast<std::uint32_t>(penta));
    } else {
        *p++ = static_cast<unsigned char>(0xF0 | penta >> 32);
        p = putInt32(p, static_cast<std::uint32_t>(penta));
    }

    return p;
}

// ---- The decoders of the inbound half of a connection ----
// Each reads at p up to end, advances p past what it read and returns whether the bytes sufficed and were valid; on a
// failure p stays where it was. They mirror the readers of com.devexperts.io.BufferedInput and of PentaCodec.

/// The number of bytes of a compact number by its first byte: 1 to 8, or 9 for 0xFF.
constexpr std::size_t compactSizeOf(unsigned char first) {
    return first < 0x80   ? 1
           : first < 0xC0 ? 2
           : first < 0xE0 ? 3
           : first < 0xF0 ? 4
           : first < 0xF8 ? 5
           : first < 0xFC ? 6
           : first < 0xFE ? 7
           : first < 0xFF ? 8
                          : 9;
}

/// The low bits of a value as a signed number of that many bits.
constexpr std::int64_t signExtend(std::uint64_t value, unsigned bits) {
    const std::uint64_t sign = std::uint64_t{1} << (bits - 1);
    return static_cast<std::int64_t>((value & ((sign << 1) - 1)) ^ sign) - static_cast<std::int64_t>(sign);
}

inline std::uint32_t getInt32(const unsigned char *p) {
    return std::uint32_t{p[0]} << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | p[3];
}

/// BufferedInput.readCompactLong.
inline bool getCompactLong(const unsigned char *&p, const unsigned char *end, std::int64_t &value) {
    if (p >= end) {
        return false;
    }

    const std::size_t size = compactSizeOf(p[0]);

    if (static_cast<std::size_t>(end - p) < size) {
        return false;
    }

    const std::uint32_t first = p[0];

    switch (size) {
    case 1:
        value = signExtend(first, 7);
        break;
    case 2:
        value = signExtend((first & 0x3F) << 8 | p[1], 14);
        break;
    case 3:
        value = signExtend((first & 0x1F) << 16 | std::uint32_t{p[1]} << 8 | p[2], 21);
        break;
    case 4:
        value = signExtend((first & 0x0F) << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | p[3], 28);
        break;
    default: {
        // The high 32 bits come first and the low 32 bits are the last 4 bytes.
        std::int64_t high;

        if (size == 5) {
            high = signExtend(first & 0x07, 3);
        } else if (size == 6) {
            high = signExtend((first & 0x03) << 8 | p[1], 10);
        } else if (size == 7) {
            high = signExtend((first & 0x01) << 16 | std::uint32_t{p[1]} << 8 | p[2], 17);
        } else if (size == 8) {
            high = signExtend(std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | p[3], 24);
        } else {
            high = static_cast<std::int32_t>(getInt32(p + 1));
        }

        value = static_cast<std::int64_t>(static_cast<std::uint64_t>(high) << 32 | getInt32(p + size - 4));
        break;
    }
    }

    p += size;
    return true;
}

/// BufferedInput.readCompactInt: a compact long of the longer forms is cut to its low 32 bits, as QD does.
inline bool getCompactInt(const unsigned char *&p, const unsigned char *end, std::int32_t &value) {
    std::int64_t wide = 0;

    if (!getCompactLong(p, end, wide)) {
        return false;
    }

    value = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(wide)));
    return true;
}

/// BufferedInput.readUTFString without the decoding: the length in bytes as a compact long, then the bytes. A null
/// string (length -1) gives a null text. The text points into the input; any other negative length fails.
inline bool getUtfBytes(const unsigned char *&p, const unsigned char *end, const unsigned char *&text,
                        std::size_t &size) {
    const unsigned char *q = p;
    std::int64_t length = 0;

    if (!getCompactLong(q, end, length) || length < -1 || length > end - q) {
        return false;
    }

    p = q + (length > 0 ? length : 0);
    text = length < 0 ? nullptr : q;
    size = length < 0 ? 0 : static_cast<std::size_t>(length);
    return true;
}

/// BufferedInput.readUTFChar: one UTF-16 unit or code point of UTF-8 as QD accepts it, which is leniently: overlong
/// forms and the 3-byte forms of surrogates pass. Returns the number of bytes (1 to 4), or 0 for a truncated or
/// malformed char.
inline std::size_t getUtfChar(const unsigned char *p, const unsigned char *end, std::uint32_t &codePoint) {
    if (p >= end) {
        return 0;
    }

    const std::uint32_t first = p[0];
    std::size_t size;

    if (first < 0x80) {
        codePoint = first;
        return 1;
    }

    if ((first & 0xE0) == 0xC0) {
        size = 2;
        codePoint = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        size = 3;
        codePoint = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        size = 4;
        codePoint = first & 0x07;
    } else {
        return 0;
    }

    if (static_cast<std::size_t>(end - p) < size) {
        return 0;
    }

    for (std::size_t i = 1; i < size; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            return 0;
        }

        codePoint = codePoint << 6 | (p[i] & 0x3F);
    }

    return codePoint > MAX_CODE_POINT ? 0 : size;
}

/// Re-encodes UTF-8 as QD reads it (lenient, see getUtfChar) into the canonical CESU-8 that putCesu8 writes: each UTF-16
/// unit by putUtfChar. out has room for 2 * size bytes. Returns false for a malformed text.
inline bool toCesu8(const unsigned char *text, std::size_t size, unsigned char *out, std::size_t &outSize,
                    std::size_t &units) {
    const unsigned char *p = text;
    const unsigned char *end = text + size;
    unsigned char *o = out;
    std::size_t count = 0;

    while (p < end) {
        std::uint32_t codePoint = 0;
        const std::size_t length = getUtfChar(p, end, codePoint);

        if (length == 0) {
            return false;
        }

        if (codePoint > 0xFFFF) {
            const std::uint32_t offset = codePoint - 0x10000;
            o = putUtfChar(o, 0xD800 + (offset >> 10));
            o = putUtfChar(o, 0xDC00 + (offset & 0x3FF));
            count += 2;
        } else {
            o = putUtfChar(o, codePoint);
            count++;
        }

        p += length;
    }

    outSize = static_cast<std::size_t>(o - out);
    units = count;
    return true;
}

/// The chars of the penta codes (the inverse of PENTA): 0 for a code without a char.
struct PentaChars {
    unsigned char chars[1024] = {};

    constexpr PentaChars() {
        for (int c = ' '; c <= '~'; c++) {
            if (PENTA.bits[c] != 0) {
                chars[PENTA.code[c]] = static_cast<unsigned char>(c);
            }
        }
    }
};

inline constexpr PentaChars PENTA_CHARS{};

/// The cipher of the symbol "*" that a subscription uses for all symbols of a record (PentaCodec.getWildcardCipher).
constexpr std::int32_t wildcardCipher() {
    return static_cast<std::int32_t>(0x40000000 + PENTA.code['*']);
}

/// PentaCodec.encodePenta: the cipher of a penta of up to 35 bits, 0 when it has none.
inline std::int32_t cipherOfPenta(std::uint64_t penta) {
    unsigned length = 0;

    while ((penta >> length) != 0) {
        length += 5;
    }

    if (length <= 30) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(penta) + 0x40000000u);
    }

    const std::uint64_t high = penta >> 30;
    const auto low = static_cast<std::uint32_t>(penta & 0x3FFFFFFF);

    if (high == PENTA.code['/']) {
        return static_cast<std::int32_t>(low + 0x80000000u);
    }

    if (high == PENTA.code['$']) {
        return static_cast<std::int32_t>(low + 0xC0000000u);
    }

    return 0;
}

/// PentaCodec.pentaToString: the chars of a penta (7 at most for 35 bits; out has room for 8). False when a code has
/// no char.
inline bool pentaToChars(std::uint64_t penta, char *out, std::size_t &size) {
    unsigned length = 0;

    while ((penta >> length) != 0) {
        length += 5;
    }

    std::size_t count = 0;

    while (length > 0) {
        length -= 5;
        auto code = static_cast<std::uint32_t>(penta >> length) & 0x1F;

        if (code >= 30 && length > 0) {
            length -= 5;
            code = static_cast<std::uint32_t>(penta >> length) & 0x3FF;
        }

        if (PENTA_CHARS.chars[code] == 0 || count >= 8) {
            return false;
        }

        out[count++] = static_cast<char>(PENTA_CHARS.chars[code]);
    }

    size = count;
    return true;
}

/// How a symbol is written in a message: PentaCodec's forms.
enum class SymbolKind : std::uint8_t {
    /// A penta (the empty symbol is the penta 0).
    PENTA,
    /// A string of UTF-8, its length in bytes (not used by QD on write).
    UTF8,
    /// A string of CESU-8, its length in UTF-16 units.
    CESU8,
    /// The symbol of the previous record of the message.
    REPEAT
};

/// A symbol as it stands in the message, before it is turned into a cipher or a string.
struct SymbolToken {
    SymbolKind kind = SymbolKind::REPEAT;
    std::uint64_t penta = 0;
    /// The bytes of the string of the UTF8 and CESU8 kinds (in the input) and their count.
    const unsigned char *text = nullptr;
    std::size_t textSize = 0;
    /// The event flags of the prefix 0xF8 or 0xF9, and whether there was a prefix.
    std::int32_t eventFlags = 0;
    bool hasEventFlags = false;
};

/// The state of a reader of symbols: the most recently used event flags, which a message starts with 1.
constexpr std::int32_t INITIAL_MRU_EVENT_FLAGS = 1;

/// PentaCodec.ReaderImpl.readSymbol: the event flags prefix and the symbol form. mruEventFlags is the state of the
/// message (INITIAL_MRU_EVENT_FLAGS at its start). Returns nullptr, or the reason of the failure.
inline const char *getSymbol(const unsigned char *&p, const unsigned char *end, std::int32_t &mruEventFlags,
                             SymbolToken &token) {
    const unsigned char *q = p;
    token = SymbolToken();

    for (;;) {
        if (q >= end) {
            return "Truncated symbol";
        }

        const std::uint32_t first = *q++;
        const auto left = static_cast<std::size_t>(end - q);

        if (first < 0x80) {
            if (left < 1) {
                return "Truncated symbol";
            }

            token.penta = first << 8 | q[0];
            q += 1;
        } else if (first < 0xC0) {
            if (left < 3) {
                return "Truncated symbol";
            }

            token.penta = (first & 0x3F) << 24 | std::uint32_t{q[0]} << 16 | std::uint32_t{q[1]} << 8 | q[2];
            q += 3;
        } else if (first < 0xE0) {
            return "Reserved symbol prefix";
        } else if (first < 0xF0) {
            if (left < 2) {
                return "Truncated symbol";
            }

            token.penta = (first & 0x0F) << 16 | std::uint32_t{q[0]} << 8 | q[1];
            q += 2;
        } else if (first < 0xF8) {
            if (left < 4) {
                return "Truncated symbol";
            }

            token.penta = std::uint64_t{first & 0x07} << 32 | getInt32(q);
            q += 4;
        } else if (first == 0xF8 || first == 0xF9) {
            if (token.hasEventFlags) {
                return "Duplicated event flags prefix";
            }

            if (first == 0xF9 && !getCompactInt(q, end, mruEventFlags)) {
                return "Truncated event flags";
            }

            token.hasEventFlags = true;
            token.eventFlags = mruEventFlags;
            continue;
        } else if (first < 0xFC) {
            return "Reserved symbol prefix";
        } else if (first == 0xFC) {
            std::int64_t length = 0;

            if (!getCompactLong(q, end, length) || length < 0 || length > end - q) {
                return "Truncated or invalid UTF-8 symbol";
            }

            token.kind = SymbolKind::UTF8;
            token.text = q;
            token.textSize = static_cast<std::size_t>(length);
            q += length;
            p = q;
            return nullptr;
        } else if (first == 0xFD) {
            std::int64_t units = 0;

            if (!getCompactLong(q, end, units) || units < 0 || units > end - q) {
                return "Truncated or invalid CESU-8 symbol";
            }

            const unsigned char *body = q;

            for (std::int64_t i = 0; i < units; i++) {
                std::uint32_t codePoint = 0;
                const std::size_t length = getUtfChar(q, end, codePoint);

                if (length == 0 || codePoint > 0xFFFF) {
                    return "Invalid char of a CESU-8 symbol";
                }

                q += length;
            }

            token.kind = SymbolKind::CESU8;
            token.text = body;
            token.textSize = static_cast<std::size_t>(q - body);
            p = q;
            return nullptr;
        } else if (first == 0xFE) {
            token.penta = 0;
        } else {
            token.kind = SymbolKind::REPEAT;
            p = q;
            return nullptr;
        }

        token.kind = SymbolKind::PENTA;
        p = q;
        return nullptr;
    }
}

/// TimeUtil.getSecondsFromTime: the seconds of a time in milliseconds, rounded down and saturated to an int.
inline std::int32_t secondsOf(std::int64_t millis) {
    if (millis >= 0) {
        const std::int64_t seconds = millis / 1000;
        return seconds > INT32_MAX ? INT32_MAX : static_cast<std::int32_t>(seconds);
    }

    const std::int64_t seconds = (millis + 1) / 1000 - 1;
    return seconds < INT32_MIN ? INT32_MIN : static_cast<std::int32_t>(seconds);
}

/// TimeUtil.getMillisFromTime: the milliseconds of a time within its second, 0..999.
inline std::int32_t millisOf(std::int64_t millis) {
    const std::int64_t remainder = millis % 1000;
    return static_cast<std::int32_t>(remainder < 0 ? remainder + 1000 : remainder);
}

/// TimeSequenceUtil.getTimeSequenceFromTimeSecondsAndSequence.
inline std::int64_t timeSequence(std::int32_t seconds, std::int32_t sequence) {
    return static_cast<std::int64_t>(static_cast<std::uint64_t>(static_cast<std::uint32_t>(seconds)) << 32 |
                                     static_cast<std::uint32_t>(sequence));
}

/// TimeSequenceUtil.getTimeSequenceFromTimeMillis.
inline std::int64_t timeSequenceOfMillis(std::int64_t millis) {
    return timeSequence(secondsOf(millis), millisOf(millis) << 22);
}

/// TimeSequenceUtil.getTimeMillisFromTimeSequence.
inline std::int64_t millisOfTimeSequence(std::int64_t sequence) {
    const auto seconds = static_cast<std::int32_t>(sequence >> 32);
    const auto low = static_cast<std::int32_t>(static_cast<std::uint32_t>(sequence));
    return static_cast<std::int64_t>(seconds) * 1000 + ((low >> 22) & 0x3FF);
}

} // namespace dxfg::tape::encoding

#endif // DXFG_TAPE_ENCODING_HPP
