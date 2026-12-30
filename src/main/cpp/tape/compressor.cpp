// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "compressor.hpp"

#include "dxfg_v4_qtp_writer.h"
#include "platform.hpp"

// zlib with its global names prefixed (z_deflate...), as the build compiles it: see zlib/README.md.
#ifndef Z_PREFIX
#    define Z_PREFIX
#endif
#include "zlib/zlib.h"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

// The magic values of ZipOutputStream: a size or an offset that needs the zip64 fields.
constexpr std::uint64_t ZIP64_MAGIC = 0xFFFFFFFFu;

constexpr std::uint32_t LOCAL_SIGNATURE = 0x04034b50;
constexpr std::uint32_t DESCRIPTOR_SIGNATURE = 0x08074b50;
constexpr std::uint32_t CENTRAL_SIGNATURE = 0x02014b50;
constexpr std::uint32_t ZIP64_END_SIGNATURE = 0x06064b50;
constexpr std::uint32_t ZIP64_LOCATOR_SIGNATURE = 0x07064b50;
constexpr std::uint32_t END_SIGNATURE = 0x06054b50;

// The version needed to extract a deflated entry (2.0), and with the zip64 fields (4.5).
constexpr std::uint16_t VERSION_DEFLATED = 20;
constexpr std::uint16_t VERSION_ZIP64 = 45;
// The flags of the entry: the sizes and the CRC in a data descriptor (bit 3), the name in UTF-8 (bit 11).
constexpr std::uint16_t ENTRY_FLAGS = 0x0808;
constexpr std::uint16_t METHOD_DEFLATED = 8;

// The size of a central directory entry without the name and the extra field.
constexpr std::size_t CENTRAL_HEADER = 46;
// The longest name: a central directory entry (with the zip64 field of three values) must fit 0xFFFF bytes.
constexpr std::size_t MAX_ENTRY_NAME = 0xFFFF - CENTRAL_HEADER - 4 - 3 * 8;

// The gzip header of GZIPOutputStream: deflate, no flags, no time, no extra flags, an unknown operating system.
constexpr unsigned char GZIP_HEADER[] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 0xff};

// The most that one call of zlib takes (its sizes are unsigned int).
constexpr std::size_t MAX_CHUNK = std::size_t{1} << 30;

// The default memory level of zlib, which the Deflater of the JDK uses.
constexpr int MEMORY_LEVEL = 8;

// Little-endian numbers into a small buffer.
class Bytes {
  public:
    void put16(std::uint64_t value) {
        put(value, 2);
    }

    void put32(std::uint64_t value) {
        put(value, 4);
    }

    void put64(std::uint64_t value) {
        put(value, 8);
    }

    const unsigned char *data() const {
        return data_;
    }

    std::size_t size() const {
        return size_;
    }

  private:
    void put(std::uint64_t value, int width) {
        for (int i = 0; i < width; i++) {
            data_[size_++] = static_cast<unsigned char>(value >> (8 * i));
        }
    }

    // The largest: the data descriptor, the central directory entry and the ends without the name.
    unsigned char data_[160] = {};
    std::size_t size_ = 0;
};

std::int64_t floorDiv(std::int64_t value, std::int64_t divisor) {
    const std::int64_t quotient = value / divisor;

    return quotient * divisor > value ? quotient - 1 : quotient;
}

z_stream *zStream(void *stream) {
    return static_cast<z_stream *>(stream);
}

} // namespace

std::uint32_t dosDateTime(std::int64_t utcMillis) {
    const std::int64_t utcSeconds = floorDiv(utcMillis, 1000);
    std::int32_t offset = 0;

    if (!localOffsetSeconds(utcSeconds, offset)) {
        offset = 0;
    }

    const std::int64_t local = utcSeconds + offset;
    const std::int64_t days = floorDiv(local, 86400);
    const std::int64_t secondOfDay = local - days * 86400;
    // The civil date of the days since 1970-01-01 (the algorithm of H. Hinnant's chrono-compatible date library).
    const std::int64_t shifted = days + 719468;
    const std::int64_t era = floorDiv(shifted, 146097);
    const std::int64_t dayOfEra = shifted - era * 146097;
    const std::int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
    const std::int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
    const std::int64_t monthIndex = (5 * dayOfYear + 2) / 153;
    const std::int64_t day = dayOfYear - (153 * monthIndex + 2) / 5 + 1;
    const std::int64_t month = monthIndex < 10 ? monthIndex + 3 : monthIndex - 9;
    const std::int64_t year = yearOfEra + era * 400 + (month <= 2 ? 1 : 0);

    if (year < 1980) {
        return (std::uint32_t{1} << 21) | (std::uint32_t{1} << 16);
    }

    const auto value = static_cast<std::uint64_t>(year - 1980) << 25 | static_cast<std::uint64_t>(month) << 21 |
                       static_cast<std::uint64_t>(day) << 16 | static_cast<std::uint64_t>(secondOfDay / 3600) << 11 |
                       static_cast<std::uint64_t>(secondOfDay / 60 % 60) << 5 |
                       static_cast<std::uint64_t>(secondOfDay % 60 >> 1);

    return static_cast<std::uint32_t>(value);
}

void *Compressor::allocate(void *opaque, unsigned items, unsigned size) {
    const auto *self = static_cast<const Compressor *>(opaque);

    if (items != 0 && size > static_cast<std::size_t>(-1) / items) {
        return nullptr;
    }

    const std::size_t bytes = static_cast<std::size_t>(items) * size;
    void *memory = reallocate(self->allocator_, nullptr, bytes);

    // Zeroed, so that no byte of the output depends on what the memory held before.
    if (memory != nullptr) {
        std::memset(memory, 0, bytes);
    }

    return memory;
}

void Compressor::deallocate(void *, void *address) {
    std::free(address);
}

bool Compressor::open(const CompressionSettings &settings, Reallocate allocator, Sink sink, void *context,
                      Error &error) {
    release();

    if (settings.kind == Compression::ZIP && settings.entryNameSize > MAX_ENTRY_NAME) {
        error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "The name of the zip entry is too long (%zu bytes, at most %zu)",
                  settings.entryNameSize, MAX_ENTRY_NAME);
        return false;
    }

    settings_ = settings;
    allocator_ = allocator;
    sink_ = sink;
    context_ = context;
    headerWritten_ = false;
    unflushed_ = false;
    crc_ = 0;
    uncompressed_ = 0;
    compressed_ = 0;
    written_ = 0;

    auto *stream = static_cast<z_stream *>(reallocate(allocator, nullptr, sizeof(z_stream)));
    output_ = static_cast<unsigned char *>(reallocate(allocator, nullptr, OUTPUT_SIZE));
    // The copy of the entry name, which the central directory repeats at the end.
    const bool named = settings.kind == Compression::ZIP && settings.entryNameSize != 0;
    entryName_ = named ? static_cast<char *>(reallocate(allocator, nullptr, settings.entryNameSize)) : nullptr;
    int status = Z_MEM_ERROR;

    if (named && entryName_ != nullptr) {
        std::memcpy(entryName_, settings.entryName, settings.entryNameSize);
        settings_.entryName = entryName_;
    }

    if (stream != nullptr && output_ != nullptr && (entryName_ != nullptr || !named)) {
        std::memset(stream, 0, sizeof(z_stream));
        stream->zalloc = &Compressor::allocate;
        stream->zfree = &Compressor::deallocate;
        stream->opaque = this;
        // Raw deflate (no zlib wrapper), as the Deflater of GZIPOutputStream and ZipOutputStream (nowrap).
        status = deflateInit2(stream, settings.level, Z_DEFLATED, -MAX_WBITS, MEMORY_LEVEL, Z_DEFAULT_STRATEGY);
    }

    if (status != Z_OK) {
        std::free(stream);
        std::free(output_);
        std::free(entryName_);
        output_ = nullptr;
        entryName_ = nullptr;

        if (status == Z_MEM_ERROR) {
            error.set(DXFG_V4_QTP_ERROR_OUT_OF_MEMORY, "No memory for the compression of the tape");
        } else {
            error.set(DXFG_V4_QTP_ERROR_INVALID_ARGUMENT, "zlib cannot compress at the level %d (error %d)",
                      settings.level, status);
        }

        return false;
    }

    stream_ = stream;
    return true;
}

void Compressor::release() {
    if (stream_ != nullptr) {
        deflateEnd(zStream(stream_));
        std::free(stream_);
        stream_ = nullptr;
    }

    std::free(output_);
    std::free(entryName_);
    output_ = nullptr;
    entryName_ = nullptr;
}

bool Compressor::write(const unsigned char *data, std::size_t size, Error &error) {
    if (size == 0) {
        return true;
    }

    uncompressed_ += size;
    unflushed_ = true;

    for (std::size_t at = 0; at < size; at += MAX_CHUNK) {
        const std::size_t chunk = size - at < MAX_CHUNK ? size - at : MAX_CHUNK;
        crc_ = static_cast<std::uint32_t>(crc32(crc_, data + at, static_cast<uInt>(chunk)));
    }

    return run(data, size, Z_NO_FLUSH, error);
}

bool Compressor::flush(Error &error) {
    if (!unflushed_) {
        return true;
    }

    unflushed_ = false;
    return run(nullptr, 0, Z_SYNC_FLUSH, error);
}

bool Compressor::run(const unsigned char *data, std::size_t size, int flush, Error &error) {
    z_stream *stream = zStream(stream_);

    for (;;) {
        const std::size_t chunk = size < MAX_CHUNK ? size : MAX_CHUNK;
        const int chunkFlush = chunk == size ? flush : Z_NO_FLUSH;
        stream->next_in = const_cast<Bytef *>(data);
        stream->avail_in = static_cast<uInt>(chunk);
        data = data != nullptr ? data + chunk : nullptr;
        size -= chunk;
        int status = Z_OK;

        // Until deflate has taken the chunk and, with a flush, given all its output: it fills the output buffer.
        do {
            stream->next_out = output_;
            stream->avail_out = static_cast<uInt>(OUTPUT_SIZE);
            status = deflate(stream, chunkFlush);

            // Z_BUF_ERROR: nothing to do, as a sync flush right after another one.
            if (status != Z_OK && status != Z_STREAM_END && status != Z_BUF_ERROR) {
                error.set(DXFG_V4_QTP_ERROR_IO, "zlib failed to compress the tape (error %d)", status);
                return false;
            }

            const std::size_t produced = OUTPUT_SIZE - stream->avail_out;
            compressed_ += produced;

            if (produced != 0 && !emit(output_, produced, error)) {
                return false;
            }
        } while (stream->avail_out == 0);

        if (chunkFlush == Z_FINISH && status != Z_STREAM_END) {
            error.set(DXFG_V4_QTP_ERROR_IO, "zlib did not end the compressed stream (error %d)", status);
            return false;
        }

        if (size == 0) {
            return true;
        }
    }
}

bool Compressor::emit(const unsigned char *data, std::size_t size, Error &error) {
    if (!headerWritten_ && !writeHeader(error)) {
        return false;
    }

    if (size == 0) {
        return true;
    }

    written_ += size;
    return sink_(context_, data, size, error);
}

bool Compressor::writeHeader(Error &error) {
    headerWritten_ = true;

    if (settings_.kind == Compression::GZIP) {
        return emit(GZIP_HEADER, sizeof(GZIP_HEADER), error);
    }

    // The local header of ZipOutputStream with a data descriptor: no CRC and no sizes, no extra field.
    Bytes header;
    header.put32(LOCAL_SIGNATURE);
    header.put16(VERSION_DEFLATED);
    header.put16(ENTRY_FLAGS);
    header.put16(METHOD_DEFLATED);
    header.put32(settings_.dosDateTime);
    header.put32(0);
    header.put32(0);
    header.put32(0);
    header.put16(settings_.entryNameSize);
    header.put16(0);

    return emit(header.data(), header.size(), error) &&
           emit(reinterpret_cast<const unsigned char *>(settings_.entryName), settings_.entryNameSize, error);
}

bool Compressor::finish(Error &error) {
    if (!isActive()) {
        return true;
    }

    unflushed_ = false;

    if (!run(nullptr, 0, Z_FINISH, error)) {
        return false;
    }

    if (settings_.kind == Compression::GZIP) {
        // The trailer: the CRC-32 and the size modulo 2^32 of the data.
        Bytes trailer;
        trailer.put32(crc_);
        trailer.put32(uncompressed_ & ZIP64_MAGIC);
        return emit(trailer.data(), trailer.size(), error);
    }

    return writeZipEnd(error);
}

bool Compressor::writeZipEnd(Error &error) {
    // The data descriptor: 8-byte sizes when either reaches 4 GiB (ZipOutputStream.writeEXT).
    Bytes descriptor;
    descriptor.put32(DESCRIPTOR_SIGNATURE);
    descriptor.put32(crc_);

    if (compressed_ >= ZIP64_MAGIC || uncompressed_ >= ZIP64_MAGIC) {
        descriptor.put64(compressed_);
        descriptor.put64(uncompressed_);
    } else {
        descriptor.put32(compressed_);
        descriptor.put32(uncompressed_);
    }

    if (!emit(descriptor.data(), descriptor.size(), error)) {
        return false;
    }

    // The central directory entry (ZipOutputStream.writeCEN): the magic and the zip64 extra field for a size of 4 GiB
    // or more, the size before the compressed size; the local header is at 0.
    const std::uint64_t centralOffset = written_;
    const bool bigSize = uncompressed_ >= ZIP64_MAGIC;
    const bool bigCompressed = compressed_ >= ZIP64_MAGIC;
    const bool zip64Entry = bigSize || bigCompressed;
    const std::size_t zip64Data = (bigSize ? 8 : 0) + (bigCompressed ? 8 : 0);
    const std::uint16_t version = zip64Entry ? VERSION_ZIP64 : VERSION_DEFLATED;
    Bytes central;
    central.put32(CENTRAL_SIGNATURE);
    central.put16(version); // made by: the version needed, the external attributes are not set
    central.put16(version);
    central.put16(ENTRY_FLAGS);
    central.put16(METHOD_DEFLATED);
    central.put32(settings_.dosDateTime);
    central.put32(crc_);
    central.put32(bigCompressed ? ZIP64_MAGIC : compressed_);
    central.put32(bigSize ? ZIP64_MAGIC : uncompressed_);
    central.put16(settings_.entryNameSize);
    central.put16(zip64Entry ? zip64Data + 4 : 0);
    central.put16(0); // comment
    central.put16(0); // disk
    central.put16(0); // internal attributes
    central.put32(0); // external attributes
    central.put32(0); // offset of the local header

    Bytes zip64;

    if (zip64Entry) {
        zip64.put16(1);
        zip64.put16(zip64Data);

        if (bigSize) {
            zip64.put64(uncompressed_);
        }

        if (bigCompressed) {
            zip64.put64(compressed_);
        }
    }

    if (!emit(central.data(), central.size(), error) ||
        !emit(reinterpret_cast<const unsigned char *>(settings_.entryName), settings_.entryNameSize, error) ||
        !emit(zip64.data(), zip64.size(), error)) {
        return false;
    }

    // The end of the central directory (ZipOutputStream.writeEND): the zip64 end record and its locator when the
    // central directory starts at 4 GiB or more.
    const std::uint64_t centralSize = written_ - centralOffset;
    const bool zip64End = centralOffset >= ZIP64_MAGIC || centralSize >= ZIP64_MAGIC;
    Bytes end;

    if (zip64End) {
        const std::uint64_t zip64EndOffset = written_;
        end.put32(ZIP64_END_SIGNATURE);
        end.put64(44); // the size of the record after this field
        end.put16(VERSION_ZIP64);
        end.put16(VERSION_ZIP64);
        end.put32(0);
        end.put32(0);
        end.put64(1);
        end.put64(1);
        end.put64(centralSize);
        end.put64(centralOffset);
        end.put32(ZIP64_LOCATOR_SIGNATURE);
        end.put32(0);
        end.put64(zip64EndOffset);
        end.put32(1);
    }

    end.put32(END_SIGNATURE);
    end.put16(0);
    end.put16(0);
    end.put16(1);
    end.put16(1);
    end.put32(centralSize >= ZIP64_MAGIC ? ZIP64_MAGIC : centralSize);
    end.put32(centralOffset >= ZIP64_MAGIC ? ZIP64_MAGIC : centralOffset);
    end.put16(0); // comment

    return emit(end.data(), end.size(), error);
}

} // namespace dxfg::tape
