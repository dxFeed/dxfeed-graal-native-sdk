// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_COMPRESSOR_HPP
#define DXFG_TAPE_COMPRESSOR_HPP

#include "binary_encoder.hpp"
#include "error.hpp"

#include <cstddef>
#include <cstdint>

namespace dxfg::tape {

/// The compression of a tape, as QD's StreamCompression: none, gzip (a .gz file) or zip (a .zip file of one entry).
enum class Compression : std::uint8_t { NONE, GZIP, ZIP };

/// How a tape is compressed.
struct CompressionSettings {
    Compression kind = Compression::NONE;
    /// The level of deflate, 0 to 9, or -1 for the default of zlib (6), as QD's [level=N].
    int level = -1;
    /// zip: the name of the entry (UTF-8, not terminated; Compressor::open() copies it) and its DOS date and time
    /// (dosDateTime()).
    const char *entryName = nullptr;
    std::size_t entryNameSize = 0;
    std::uint32_t dosDateTime = 0;
};

/// The DOS date and time of the local time of a time in milliseconds since the epoch, as ZipEntry.setTime of the JDK
/// keeps it (the low 32 bits of its xdostime): 1980-01-01 00:00 before 1980. After 2099 the JDK adds an extended
/// timestamp field to the entry, which the writer does not write.
std::uint32_t dosDateTime(std::int64_t utcMillis);

/// Compresses the bytes of a tape into the container of QD, byte for byte as the JDK writes it under QD: a gzip file
/// as GZIPOutputStream, or a zip file of one entry as ZipOutputStream (a data descriptor after the data; the zip64
/// fields when a size or an offset reaches 4 GiB), with the deflate of zlib at the level of QD. Its output goes to a
/// function, which writes it to the file. It writes nothing until it has data or is finished.
class Compressor {
  public:
    /// The function that writes the output; false fails the call that gave it the output with the error it sets.
    using Sink = bool (*)(void *context, const unsigned char *data, std::size_t size, Error &error);

    /// The size of the output buffer of deflate.
    static constexpr std::size_t OUTPUT_SIZE = std::size_t{64} << 10;

    Compressor() = default;
    Compressor(const Compressor &) = delete;
    Compressor &operator=(const Compressor &) = delete;

    ~Compressor() {
        release();
    }

    /// Allocates the state of deflate and the output buffer with the allocator (nullptr: realloc; freed with free).
    /// False with the error (out of memory, or a zip entry name too long) and nothing allocated.
    bool open(const CompressionSettings &settings, Reallocate allocator, Sink sink, void *context, Error &error);

    /// Whether open() succeeded and release() has not been called.
    bool isActive() const {
        return stream_ != nullptr;
    }

    /// Compresses the bytes, writing the output that deflate gives.
    bool write(const unsigned char *data, std::size_t size, Error &error);

    /// Whether bytes were given after the last flush().
    bool hasUnflushed() const {
        return unflushed_;
    }

    /// Writes all the output of the bytes given so far (a sync flush of deflate, as QD's flush every second).
    bool flush(Error &error);

    /// Ends the deflate stream and writes the end of the container: the gzip trailer, or the data descriptor, the
    /// central directory and its end.
    bool finish(Error &error);

    /// Frees the state; safe to call more than once.
    void release();

    /// The tests: counts the sizes as if that many more bytes had been compressed into that many bytes (and written),
    /// to reach the zip64 sizes and offsets without writing gigabytes.
    void addAccountedForTests(std::uint64_t uncompressed, std::uint64_t compressed) {
        uncompressed_ += uncompressed;
        compressed_ += compressed;
        written_ += compressed;
    }

  private:
    static void *allocate(void *opaque, unsigned items, unsigned size);
    static void deallocate(void *opaque, void *address);

    // Not named after the functions of zlib: zlib.h makes them macros (Z_PREFIX) in compressor.cpp only.
    bool run(const unsigned char *data, std::size_t size, int flush, Error &error);
    bool emit(const unsigned char *data, std::size_t size, Error &error);
    bool writeHeader(Error &error);
    bool writeZipEnd(Error &error);

    CompressionSettings settings_{};
    Reallocate allocator_ = nullptr;
    Sink sink_ = nullptr;
    void *context_ = nullptr;
    // The z_stream of zlib, the output buffer and the copy of the entry name (settings_.entryName points to it).
    void *stream_ = nullptr;
    unsigned char *output_ = nullptr;
    char *entryName_ = nullptr;
    bool headerWritten_ = false;
    bool unflushed_ = false;
    // The CRC-32 and the size of the data, the size of the deflate stream and of the whole file so far.
    std::uint32_t crc_ = 0;
    std::uint64_t uncompressed_ = 0;
    std::uint64_t compressed_ = 0;
    std::uint64_t written_ = 0;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_COMPRESSOR_HPP
