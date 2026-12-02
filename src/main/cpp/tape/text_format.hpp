// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_TEXT_FORMAT_HPP
#define DXFG_TAPE_TEXT_FORMAT_HPP

#include <cstddef>
#include <cstdint>

/// The text forms of a text tape of QD: the tokens of TextCoding and the text forms of the fields
/// (DataIntField.toString and the like), each written at p with the end returned. Nothing here allocates.
namespace dxfg::tape::text {

/// The most chars of a number of a field in its text form, a time with its zone and a short string as a token
/// included (8 chars of 6 each and the quotes).
constexpr std::size_t MAX_FIELD_TEXT = 56;

/// The most chars of a token per byte of its UTF-8 text (a char as \uXXXX), and of the quotes around it.
constexpr std::size_t MAX_TOKEN_PER_BYTE = 6;
constexpr std::size_t TOKEN_QUOTES = 2;

/// Long.toString.
char *putLong(char *p, std::int64_t value);

/// TextQTPComposer.write of a token of UTF-8 text: TextCoding.encode (the chars from ' ' to '~' but '\\' and '"' as
/// they are, \0 \t \n \r \f \\ \" and \uXXXX for the others, a char above U+FFFF as its two surrogates), in quotes
/// when it has a space or is empty. The text must be valid UTF-8 (the writer checks it).
char *putToken(char *p, const char *text, std::size_t size);

/// putToken() of the null string: \NULL.
char *putNullToken(char *p);

/// putToken() of a prefix (printable ASCII) followed by UTF-8 text, as one token.
char *putToken(char *p, const char *prefix, const char *text, std::size_t size);

/// The token of a UTF_CHAR field (CompactCharField.toString): the char of the low 16 bits of the value.
char *putUtfChar(char *p, std::int32_t value);

/// The token of a SHORT_STRING field (ShortString.decode of the int widened to a long): the non-zero bytes from the
/// highest one as chars, \NULL for 0.
char *putShortString(char *p, std::int32_t value);

/// Decimal.toString of a DECIMAL field.
char *putDecimal(char *p, std::int32_t decimal);

/// WideDecimal.toString of a WIDE_DECIMAL field. It may store chars after the end it returns, up to MAX_FIELD_TEXT
/// from p.
char *putWideDecimal(char *p, std::int64_t wide);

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
    char *format(char *p, std::int64_t timeMillis, bool millis);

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
