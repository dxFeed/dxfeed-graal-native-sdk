// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The option records of TapeBench: option symbols in random order with repeats, regional records, a share of
// TimeAndSale and OptionSale, event flags on the indexed and time series records. It is deterministic: the golden
// tapes of the tape writer (src/build/GenerateTapeGolden.java, its OptionsGen) have the same records, bit for bit, so a
// change here needs the same change there. It uses only the scheme functions of the tape writer (no isolate).

#ifndef DXFG_TAPE_BENCH_OPTIONS_GENERATOR_HPP
#define DXFG_TAPE_BENCH_OPTIONS_GENERATOR_HPP

#include <dxfg_v4_qtp_writer.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dxfg {
namespace tape_bench {

// The identifiers of the serial types (dxfg_v4_qtp_get_field_serial_type()).
constexpr int32_t UTF_CHAR = 2;
constexpr int32_t COMPACT_INT = 8;
constexpr int32_t UTF_CHAR_ARRAY = 10;
constexpr int32_t DECIMAL = 24;
constexpr int32_t SHORT_STRING = 40;
constexpr int32_t TIME_SECONDS = 56;
constexpr int32_t SEQUENCE = 72;
constexpr int32_t DATE = 88;
constexpr int32_t LONG = 104;
constexpr int32_t WIDE_DECIMAL = 120;
constexpr int32_t TIME_MILLIS = 152;
constexpr int32_t SERIAL_OBJECT = 249;

// 2026-11-30 00:00:00 UTC in seconds and in milliseconds.
constexpr int32_t BASE_SECONDS = 1796040000;
constexpr int64_t BASE_MILLIS = BASE_SECONDS * int64_t{1000};

inline bool isLong(int32_t serialType) {
    return serialType == LONG || serialType == WIDE_DECIMAL || serialType == TIME_MILLIS;
}

// SplitMix64, as the Java generator has it.
class Random {
    uint64_t state_;

  public:
    explicit Random(uint64_t seed) : state_(seed) {
    }

    uint64_t nextLong() {
        uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);

        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;

        return z ^ (z >> 31);
    }

    // Long.remainderUnsigned(nextLong(), n) of Java.
    int32_t rnd(int32_t n) {
        return static_cast<int32_t>(nextLong() % static_cast<uint64_t>(n));
    }
};

// The letters of a number in base 26, the least significant first.
inline std::string base26(int32_t k) {
    std::string s;

    do {
        s += static_cast<char>('A' + k % 26);
        k /= 26;
    } while (k > 0);

    return s;
}

// A raw WideDecimal: the significand and the rank (128 + the scale) in the low byte.
inline int64_t wide(int64_t significand, int32_t scale) {
    return static_cast<int64_t>(static_cast<uint64_t>(significand) << 8) | (128 + scale);
}

class OptionsGenerator : public Random {
  public:
    static constexpr int32_t MAX_FIELDS = 32;
    static constexpr const char *REGIONS = "ABCDEHIJKMNPQTVWXYZ";
    static constexpr int32_t REGION_COUNT = 19;

    // The strings of the UTF_CHAR_ARRAY fields (UTF-8): a value of such a field is an index here, or -1 for null.
    static const char *string(int64_t index) {
        static const char *const STRINGS[] = {"", "T", "@FTI", "\xC3\xA9"};

        return STRINGS[index];
    }

    struct Kind {
        std::string name;
        int32_t record = -1;
        bool indexed = false;
        int32_t fieldCount = 0;
        std::array<int32_t, MAX_FIELDS> types{};
    };

    std::vector<Kind> kinds{};
    std::vector<std::string> symbols{};
    std::string error{};

    // The record of the last next(): its kind, symbol, flags, time and the values of its fields in their order.
    int32_t kind = 0;
    int32_t symbol = -1;
    int32_t flags = 0;
    int64_t timeMillis = 0;
    std::array<int64_t, MAX_FIELDS> values{};

    // Check error after the construction: it is not empty when the scheme lacks a record or a record has too many
    // fields. The records and the serial types of the fields are those of the writer (its dxscheme.bat or its scheme),
    // of the default scheme without one; firstField is the number of the first field of a record for the writer (2
    // with time=field).
    OptionsGenerator(uint64_t seed, int32_t symbolCount, dxfg_v4_qtp_writer_t *writer = nullptr,
                     int32_t firstField = 0)
        : Random(seed) {
        std::vector<std::string> names{};

        for (const char *base : {"Quote", "Trade", "TimeAndSale", "Summary"}) {
            names.emplace_back(base);

            for (int32_t r = 0; r < REGION_COUNT; r++) {
                names.push_back(std::string(base) + "&" + REGIONS[r]);
            }
        }

        for (const char *name : {"OptionSale", "Profile", "Greeks", "TheoPrice", "Underlying", "Series"}) {
            names.emplace_back(name);
        }

        for (const auto &name : names) {
            Kind k{};

            k.name = name;

            const bool found = writer == nullptr
                                   ? dxfg_v4_qtp_find_record(name.c_str(), &k.record) == 0 &&
                                         dxfg_v4_qtp_get_field_count(k.record, &k.fieldCount) == 0
                                   : dxfg_v4_qtp_writer_find_record(writer, name.c_str(), &k.record) == 0 &&
                                         dxfg_v4_qtp_writer_get_field_count(writer, k.record, &k.fieldCount) == 0;

            if (!found) {
                error = "no record " + name;
                return;
            }

            // The fields of the record itself, after EventTime and EventSequence of time=field.
            k.fieldCount -= writer == nullptr ? 0 : firstField;

            if (k.fieldCount > MAX_FIELDS) {
                error = "too many fields in " + name;
                return;
            }

            for (int32_t f = 0; f < k.fieldCount; f++) {
                auto *type = &k.types[static_cast<size_t>(f)];

                if (writer == nullptr) {
                    dxfg_v4_qtp_get_field_serial_type(k.record, f, type);
                } else {
                    dxfg_v4_qtp_writer_get_field_serial_type(writer, k.record, firstField + f, type);
                }
            }

            // The indexed and time series records, which carry the event flags.
            k.indexed = name.rfind("TimeAndSale", 0) == 0 || name == "OptionSale" || name == "Greeks" ||
                        name == "TheoPrice" || name == "Underlying" || name == "Series";
            kinds.push_back(k);
        }

        symbols.reserve(static_cast<size_t>(symbolCount));

        for (int32_t k = 0; k < symbolCount; k++) {
            symbols.push_back(symbolOf(k));
        }
    }

    static std::string symbolOf(int32_t k) {
        static const char *const UNDERLYINGS[] = {"AAPL",  "SPY",   "IBM", "F",   "GE",   "GOOGL", "$SPX",
                                                  "$VIX",  "$NDX",  "BRK/A", "QQQ", "TSLA", "SPXW"};

        if (k % 64 == 0) {
            return UNDERLYINGS[k / 64 % 13];
        }

        if (k % 64 == 32) {
            return ".SPXW" + std::to_string(261218 + k / 64 % 10) + (k % 3 == 0 ? "P" : "C") +
                   std::to_string(1000 + k % 4000) + ".25";
        }

        return "." + base26(k / 400 + 2000) + std::to_string(261211 + k % 5 * 7) + (k % 2 == 1 ? "P" : "C") +
               std::to_string((k / 10 % 40) * 25 + 5) + (k % 3 == 0 ? ".5" : "");
    }

    // Makes the record number i (from 0): the time grows by tickMillis after each perTick records.
    void next(int64_t i, int32_t tickMillis, int32_t perTick) {
        static const int32_t FLAGS[] = {0x02, 0x01, 0x04, 0x08, 0x11, 0x40, 0x81, 0x28};

        kind = kindOf(rnd(100));

        if (!(i > 0 && rnd(8) == 0)) {
            symbol = rnd(static_cast<int32_t>(symbols.size()));
        }

        const Kind &k = kinds[static_cast<size_t>(kind)];

        flags = 0;

        if (k.indexed && rnd(2) == 0) {
            flags = FLAGS[rnd(8)];
        }

        timeMillis = BASE_MILLIS + (i / perTick) * tickMillis;

        const auto seconds = static_cast<int32_t>(timeMillis / 1000);
        const auto millis = static_cast<int32_t>(timeMillis % 1000);

        for (int32_t f = 0; f < k.fieldCount; f++) {
            values[static_cast<size_t>(f)] = value(k.types[static_cast<size_t>(f)], seconds, millis);
        }
    }

  private:
    // The kind of the record of a roll of 0..99, with one more roll for the region of a regional record.
    int32_t kindOf(int32_t roll) {
        constexpr int32_t group = REGION_COUNT + 1;
        const int32_t extra = static_cast<int32_t>(4 * group);

        if (roll < 40) {
            return 0;
        }

        if (roll < 60) {
            return 1 + rnd(REGION_COUNT);
        }

        if (roll < 64) {
            return group;
        }

        if (roll < 68) {
            return group + 1 + rnd(REGION_COUNT);
        }

        if (roll < 74) {
            return 2 * group;
        }

        if (roll < 78) {
            return 2 * group + 1 + rnd(REGION_COUNT);
        }

        if (roll < 86) {
            return extra; // OptionSale
        }

        if (roll < 88) {
            return 3 * group;
        }

        if (roll < 89) {
            return 3 * group + 1 + rnd(REGION_COUNT);
        }

        if (roll < 90) {
            return extra + 1; // Profile
        }

        if (roll < 93) {
            return extra + 2; // Greeks
        }

        if (roll < 95) {
            return extra + 3; // TheoPrice
        }

        if (roll < 97) {
            return extra + 4; // Underlying
        }

        return extra + 5; // Series
    }

    // The calls of rnd() are sequenced as Java evaluates them, from left to right.
    int64_t value(int32_t type, int32_t seconds, int32_t millis) {
        switch (type) {
        case UTF_CHAR: {
            const int32_t r = rnd(32);

            return r < 26 ? 'A' + r : 0;
        }
        case COMPACT_INT:
            if (rnd(16) == 0) {
                return rnd(1 << 30);
            }

            return rnd(1000);
        case DECIMAL:
            return rnd(1000000);
        case SHORT_STRING: {
            if (rnd(2) == 0) {
                return 0;
            }

            const int32_t first = 'A' + rnd(26);
            const int32_t second = 'A' + rnd(26);

            return first << 8 | second;
        }
        case TIME_SECONDS:
            if (rnd(100) == 0) {
                return 0;
            }

            return seconds - rnd(5);
        case SEQUENCE: {
            const auto low = static_cast<uint32_t>(rnd(1 << 22));

            // An int of Java: the milliseconds << 22 wrap around.
            return static_cast<int32_t>(static_cast<uint32_t>(millis) << 22 | low);
        }
        case DATE:
            return 20400 + rnd(30);
        case LONG:
            if (rnd(8) == 0) {
                return static_cast<int64_t>(nextLong());
            }

            return rnd(100000);
        case WIDE_DECIMAL: {
            if (rnd(64) == 0) {
                return 0;
            }

            const int32_t significand = rnd(1000000);

            return wide(significand, rnd(4));
        }
        case TIME_MILLIS:
            return timeMillis - rnd(1000);
        case UTF_CHAR_ARRAY: {
            const int32_t r = rnd(8);

            return r < 4 ? -1 : r - 4;
        }
        default:
            return 0;
        }
    }
};

} // namespace tape_bench
} // namespace dxfg

#endif // DXFG_TAPE_BENCH_OPTIONS_GENERATOR_HPP
