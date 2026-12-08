// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The containers of the compressed tapes for the tests of the tape writer: a gzip file or a zip file of one entry, as
// the JDK writes them for QD (GZIPOutputStream, ZipOutputStream with a data descriptor). readContainer() checks that a
// container is whole and consistent, inflates its data with the zlib of the writer (src/main/cpp/tape/zlib) and gives
// its fields that depend neither on the time nor on the deflate stream, which a test compares with those of QD.

#ifndef DXFG_TEST_TAPE_CONTAINERS_HPP
#define DXFG_TEST_TAPE_CONTAINERS_HPP

#ifndef Z_PREFIX
#    define Z_PREFIX
#endif

#include <zlib.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <sstream>
#include <string>

namespace dxfg {
namespace test {

struct TapeContainer {
    // The fields that QD writes the same for the same data: the gzip header; the zip headers without the time, the CRC,
    // the compressed size and the offsets.
    std::string fields{};
    // The size and the CRC-32 of the data.
    uint64_t size = 0;
    uint32_t crc = 0;
    // The compressed size of the data.
    uint64_t compressedSize = 0;
    // zip: the DOS date and time of the entry (date << 16 | time), and whether it has the zip64 fields.
    uint32_t dosDateTime = 0;
    bool zip64 = false;
};

namespace containers {

constexpr uint64_t MAGIC32 = 0xFFFFFFFFu;

// A little-endian number; all ones when it is past the end, which no check takes for a valid value.
inline uint64_t le(const std::string &bytes, uint64_t at, int width) {
    uint64_t value = 0;

    if (at > bytes.size() || bytes.size() - at < static_cast<uint64_t>(width)) {
        return ~uint64_t{0};
    }

    for (int i = width - 1; i >= 0; i--) {
        value = value << 8 | static_cast<uint8_t>(bytes[static_cast<size_t>(at) + i]);
    }

    return value;
}

inline std::string hex(const std::string &bytes) {
    static const char DIGITS[] = "0123456789abcdef";
    std::string text;

    for (const char c : bytes) {
        text += DIGITS[static_cast<uint8_t>(c) >> 4];
        text += DIGITS[static_cast<uint8_t>(c) & 15];
    }

    return text;
}

// Inflates the raw deflate stream that starts at `from`, up to its end: the data goes to `out`, its size and CRC into
// the container. `end` is the offset after the stream. False with the error when the stream is broken or cut.
inline bool inflateFrom(const std::string &file, uint64_t from, const std::function<void(const char *, size_t)> &out,
                        TapeContainer &container, uint64_t &end, std::string &error) {
    z_stream stream{};

    if (inflateInit2(&stream, -15) != Z_OK) {
        error = "inflateInit2 failed";
        return false;
    }

    static constexpr size_t CHUNK = 1 << 16;
    std::string buffer(CHUNK, '\0');
    uint64_t at = from;
    uLong crc = crc32(0L, Z_NULL, 0);
    int status = Z_OK;

    container.size = 0;

    while (status != Z_STREAM_END) {
        if (stream.avail_in == 0) {
            if (at >= file.size()) {
                error = "the deflate stream is cut at the byte " + std::to_string(at);
                inflateEnd(&stream);
                return false;
            }

            const uint64_t take = std::min<uint64_t>(file.size() - at, CHUNK);

            stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(file.data() + at));
            stream.avail_in = static_cast<uInt>(take);
            at += take;
        }

        stream.next_out = reinterpret_cast<Bytef *>(&buffer[0]);
        stream.avail_out = static_cast<uInt>(CHUNK);
        status = inflate(&stream, Z_NO_FLUSH);

        if (status != Z_OK && status != Z_STREAM_END) {
            error = "the deflate stream is broken (" + std::to_string(status) + ") after " +
                    std::to_string(container.size) + " bytes of data";
            inflateEnd(&stream);
            return false;
        }

        const size_t produced = CHUNK - stream.avail_out;

        crc = crc32(crc, reinterpret_cast<const Bytef *>(buffer.data()), static_cast<uInt>(produced));
        container.size += produced;

        if (produced > 0) {
            out(buffer.data(), produced);
        }
    }

    end = at - stream.avail_in;
    container.crc = static_cast<uint32_t>(crc);
    container.compressedSize = end - from;
    inflateEnd(&stream);

    return true;
}

inline bool fail(std::string &error, const std::string &message) {
    error = message;
    return false;
}

inline bool readGzip(const std::string &file, const std::function<void(const char *, size_t)> &out,
                     TapeContainer &container, std::string &error) {
    if (file.size() < 18 || static_cast<uint8_t>(file[0]) != 0x1f || static_cast<uint8_t>(file[1]) != 0x8b) {
        return fail(error, "not a gzip file");
    }

    // The header of the JDK: deflate, no flags, no time, no extra flags, an unknown OS.
    container.fields = "gzip header " + hex(file.substr(0, 10));

    uint64_t end = 0;

    if (!inflateFrom(file, 10, out, container, end, error)) {
        return false;
    }

    if (file.size() - end != 8) {
        return fail(error, "the gzip trailer is " + std::to_string(file.size() - end) + " bytes, not 8");
    }

    if (le(file, end, 4) != container.crc || le(file, end + 4, 4) != (container.size & MAGIC32)) {
        return fail(error, "the gzip trailer does not match the data");
    }

    return true;
}

inline bool readZip(const std::string &file, const std::function<void(const char *, size_t)> &out,
                    TapeContainer &container, std::string &error) {
    std::ostringstream fields;
    const uint64_t n = file.size();

    // The END record, without a comment: QD writes none.
    if (n < 22 || le(file, n - 22, 4) != 0x06054b50) {
        return fail(error, "no END record at the end of the zip file");
    }

    const uint64_t endAt = n - 22;
    uint64_t count = le(file, endAt + 8, 2);
    uint64_t cenSize = le(file, endAt + 12, 4);
    uint64_t cenAt = le(file, endAt + 16, 4);
    uint64_t cenEnd = endAt;

    fields << "end disk=" << le(file, endAt + 4, 2) << " cenDisk=" << le(file, endAt + 6, 2) << " count=" << count
           << " total=" << le(file, endAt + 10, 2) << " comment=" << le(file, endAt + 20, 2);

    if (le(file, endAt + 20, 2) != 0 || le(file, endAt + 8, 2) != le(file, endAt + 10, 2)) {
        return fail(error, "a zip comment or different entry counts in the END record");
    }

    // The zip64 END record and its locator, when the central directory is at 4 GiB or more.
    if (endAt >= 20 + 56 && le(file, endAt - 20, 4) == 0x07064b50) {
        const uint64_t locatorAt = endAt - 20;
        const uint64_t zip64EndAt = le(file, locatorAt + 8, 8);

        if (zip64EndAt + 56 != locatorAt || le(file, zip64EndAt, 4) != 0x06064b50) {
            return fail(error, "the zip64 END locator does not point at the zip64 END record");
        }

        fields << "; zip64 end size=" << le(file, zip64EndAt + 4, 8) << " madeBy=" << le(file, zip64EndAt + 12, 2)
               << " needed=" << le(file, zip64EndAt + 14, 2) << " disk=" << le(file, zip64EndAt + 16, 4)
               << " cenDisk=" << le(file, zip64EndAt + 20, 4) << " count=" << le(file, zip64EndAt + 24, 8)
               << " total=" << le(file, zip64EndAt + 32, 8) << "; locator disk=" << le(file, locatorAt + 4, 4)
               << " disks=" << le(file, locatorAt + 16, 4);
        count = le(file, zip64EndAt + 32, 8);
        cenSize = le(file, zip64EndAt + 40, 8);
        cenAt = le(file, zip64EndAt + 48, 8);
        cenEnd = zip64EndAt;
        container.zip64 = true;
    }

    if (count != 1 || cenAt + cenSize != cenEnd || cenSize < 46 || le(file, cenAt, 4) != 0x02014b50) {
        return fail(error, "not one entry in the central directory where the END record says");
    }

    // The central directory: its single entry.
    const uint64_t nameLength = le(file, cenAt + 28, 2);
    const uint64_t extraLength = le(file, cenAt + 30, 2);
    const uint64_t commentLength = le(file, cenAt + 32, 2);
    const std::string name = file.substr(static_cast<size_t>(cenAt + 46), static_cast<size_t>(nameLength));
    const uint32_t cenTime = static_cast<uint32_t>(le(file, cenAt + 12, 4));
    const uint64_t cenCrc = le(file, cenAt + 16, 4);
    uint64_t cenCompressed = le(file, cenAt + 20, 4);
    uint64_t cenSizeField = le(file, cenAt + 24, 4);
    uint64_t locAt = le(file, cenAt + 42, 4);

    if (46 + nameLength + extraLength + commentLength != cenSize) {
        return fail(error, "the central directory entry has a wrong size");
    }

    fields << "; cen madeBy=" << le(file, cenAt + 4, 2) << " needed=" << le(file, cenAt + 6, 2) << " flag=0x" << std::hex
           << le(file, cenAt + 8, 2) << std::dec << " method=" << le(file, cenAt + 10, 2)
           << " compressed=" << (cenCompressed == MAGIC32 ? "zip64" : "32") << " size="
           << (cenSizeField == MAGIC32 ? "zip64" : "32") << " name=" << name << " extra=" << extraLength
           << " comment=" << commentLength << " disk=" << le(file, cenAt + 34, 2)
           << " internal=" << le(file, cenAt + 36, 2) << " external=" << le(file, cenAt + 38, 4);

    // The zip64 extra field: the size, then the compressed size, then the offset, each only when its field is the magic.
    if (extraLength > 0) {
        const uint64_t extraAt = cenAt + 46 + nameLength;
        const uint64_t dataLength = le(file, extraAt + 2, 2);
        uint64_t at = extraAt + 4;

        if (le(file, extraAt, 2) != 1 || dataLength + 4 != extraLength) {
            return fail(error, "the central directory entry has an extra field other than zip64");
        }

        fields << " zip64extra=" << dataLength;

        if (cenSizeField == MAGIC32) {
            cenSizeField = le(file, at, 8);
            at += 8;
        }

        if (cenCompressed == MAGIC32) {
            cenCompressed = le(file, at, 8);
            at += 8;
        }

        if (locAt == MAGIC32) {
            locAt = le(file, at, 8);
            at += 8;
        }

        if (at != extraAt + extraLength) {
            return fail(error, "the zip64 extra field has a wrong size");
        }

        container.zip64 = true;
    }

    // The local header, with the sizes and the CRC in the data descriptor after the data (flag bit 3).
    if (le(file, locAt, 4) != 0x04034b50) {
        return fail(error, "no local header where the central directory says");
    }

    const uint64_t locNameLength = le(file, locAt + 26, 2);
    const uint64_t locExtraLength = le(file, locAt + 28, 2);

    fields << "; loc at=" << locAt << " needed=" << le(file, locAt + 4, 2) << " flag=0x" << std::hex
           << le(file, locAt + 6, 2) << std::dec << " method=" << le(file, locAt + 8, 2)
           << " crc=" << le(file, locAt + 14, 4) << " compressed=" << le(file, locAt + 18, 4)
           << " size=" << le(file, locAt + 22, 4) << " name="
           << file.substr(static_cast<size_t>(locAt + 30), static_cast<size_t>(locNameLength))
           << " extra=" << locExtraLength;

    if (static_cast<uint32_t>(le(file, locAt + 10, 4)) != cenTime) {
        return fail(error, "the local header and the central directory have different times");
    }

    uint64_t dataEnd = 0;

    if (!inflateFrom(file, locAt + 30 + locNameLength + locExtraLength, out, container, dataEnd, error)) {
        return false;
    }

    // The data descriptor: 8-byte sizes when either size is 4 GiB or more, as ZipOutputStream writes it.
    const bool wide = container.compressedSize >= MAGIC32 || container.size >= MAGIC32;
    const uint64_t width = wide ? 8 : 4;

    fields << "; ext width=" << width;

    if (le(file, dataEnd, 4) != 0x08074b50 || dataEnd + 8 + 2 * width != cenAt) {
        return fail(error, "no data descriptor between the data and the central directory");
    }

    if (le(file, dataEnd + 4, 4) != container.crc || le(file, dataEnd + 8, static_cast<int>(width)) !=
        container.compressedSize || le(file, dataEnd + 8 + width, static_cast<int>(width)) != container.size) {
        return fail(error, "the data descriptor does not match the data");
    }

    if (cenCrc != container.crc || cenCompressed != container.compressedSize || cenSizeField != container.size) {
        return fail(error, "the central directory does not match the data");
    }

    container.dosDateTime = cenTime;
    container.fields = "zip " + fields.str();

    return true;
}

} // namespace containers

// Reads a gzip or a zip container (`zip`), giving its data to `out`; false with the error when it is not whole and
// consistent.
inline bool readContainer(const std::string &file, bool zip, const std::function<void(const char *, size_t)> &out,
                          TapeContainer &container, std::string &error) {
    container = TapeContainer{};

    return zip ? containers::readZip(file, out, container, error) : containers::readGzip(file, out, container, error);
}

// The same with the data into a string.
inline bool readContainer(const std::string &file, bool zip, std::string &data, TapeContainer &container,
                          std::string &error) {
    data.clear();

    return readContainer(
        file, zip, [&data](const char *bytes, size_t size) { data.append(bytes, size); }, container, error);
}

} // namespace test
} // namespace dxfg

#endif // DXFG_TEST_TAPE_CONTAINERS_HPP
