// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_FILE_SINK_HPP
#define DXFG_TAPE_FILE_SINK_HPP

#include "compressor.hpp"
#include "error.hpp"
#include "platform.hpp"
#include "text_encoder.hpp"
#include "text_format.hpp"

#include <cstddef>
#include <cstdint>

namespace dxfg::tape {

/// A seam of the tests: called before a write. Returning false fails that write with the error it sets (e.g. a full
/// disk); it may also wait (a slow disk).
struct WriteHook {
    void *context = nullptr;
    bool (*beforeWrite)(void *context, const void *data, std::size_t size, Error &error) = nullptr;
};

/// How a FileSink writes its file.
struct SinkConfig {
    /// The size of each of the two buffers, 0 for the default.
    std::size_t bufferSize = 0;
    /// Called on the file thread before each write of the bytes of the tape (formatted in the text mode), before they
    /// are compressed.
    WriteHook hook;
    /// Called before each write to the file (compressed or not): on the file thread, and on the caller thread for the
    /// end of a compressed file at the close.
    WriteHook fileHook;
    /// The text mode: an encoder initialized with formattedOutput() as its output; nullptr for the binary mode.
    TextEncoder *encoder = nullptr;
    /// The allocations of the text mode and of the compression, nullptr for realloc (freed with free).
    Reallocate allocator = nullptr;
    CompressionSettings compression;
    /// The longest time that compressed bytes wait for their sync flush to the file, in milliseconds; 0 for a second,
    /// as QD flushes its compressed tapes.
    std::int64_t syncFlushMillis = 0;
    /// The time file of time=long and time=text (QD's ".time" file), nullptr for none: a line "<time>:<position>" for
    /// each time mark, compressed as timeCompression says (the kind of the tape).
    const char *timePath = nullptr;
    /// The time of the lines as text in the local time zone (time=text), else in milliseconds (time=long).
    bool timeText = false;
    CompressionSettings timeCompression;
    /// Called before each write to the time file (compressed or not), as fileHook.
    WriteHook timeFileHook;
};

/// The bytes of a tape on their way to its file: the caller fills one buffer while the file thread writes the other.
/// When both are full the caller waits. An error of the file thread is sticky: failed() tells it at any time, the
/// later bytes are dropped and close() returns it.
///
/// In the text mode the bytes are the frames of text_frames.hpp: the file thread formats them with the TextEncoder,
/// which it owns from the open on, into an output buffer of the size of the buffers, and writes that buffer when it is
/// full and after each buffer of frames. Running out of memory there is an error of the file thread too.
///
/// A compressed tape goes through the Compressor on the file thread, which flushes the compressed bytes to the file at
/// most a second (syncFlushMillis) after they came, also when no more bytes come; close() ends the compressed file.
///
/// With a time file the file thread writes the lines of the time marks there (TimestampedPosition.writeTo), after the
/// bytes of the tape that they come with, through a Compressor of its own: the marks of the binary mode come from the
/// caller with the buffers (timeMarks()), those of the text mode from the encoder on the file thread
/// (formattedTimeMarks()).
class FileSink {
  public:
    /// The size of each of the two buffers by default.
    static constexpr std::size_t DEFAULT_BUFFER_SIZE = std::size_t{1} << 20;

    FileSink() = default;
    FileSink(const FileSink &) = delete;
    FileSink &operator=(const FileSink &) = delete;
    ~FileSink();

    /// Creates the file, allocates the buffers and the state of the compression and starts the file thread. A failure
    /// leaves the file empty and the sink closed.
    bool open(const char *path, const SinkConfig &config, Error &error);

    /// The output of the encoder of the text mode: the output buffer of the file thread.
    Output formattedOutput() {
        return Output{this, &FileSink::putFormatted};
    }

    /// The time marks of the binary mode, put on the caller thread: each goes to the file thread with the buffer that
    /// is filled at the time (a full list of them hands it over, as write() does).
    TimeMarks timeMarks() {
        return TimeMarks{this, &FileSink::putTimeMark};
    }

    /// The time marks of the encoder of the text mode, on the file thread.
    TimeMarks formattedTimeMarks() {
        return TimeMarks{this, &FileSink::putFormattedTimeMark};
    }

    /// Copies the bytes into the buffers, handing each full buffer to the file thread; waits while the file thread
    /// still writes the other buffer. Drops the bytes after an error of the file thread.
    void write(const void *data, std::size_t size);

    /// The room for size bytes in the buffer when it has that room and the file thread has not failed (the bytes go
    /// there, then commit()), else nullptr (the bytes go to write()).
    unsigned char *reserve(std::size_t size) {
        return bufferSize_ - used_ >= size && !failed() ? active_ + used_ : nullptr;
    }

    /// The end of the bytes put at reserve().
    void commit(std::size_t size) {
        used_ += size;

        if (used_ == bufferSize_) {
            handOver(true);
        }
    }

    /// Puts one byte. It does not wait after write() or commit(), which hand a full buffer over, so the buffer has room
    /// for it; a buffer that it fills is handed over by the next call, which may wait (as write() does).
    void putByte(unsigned char byte);

    /// The end of a batch: hands the filled part of the buffer to the file thread when that thread is idle and either
    /// enough bytes have gathered or some time has passed since the last hand-over. Never waits.
    void endBatch();

    /// Whether the sink is open: open() succeeded and close() has not been called.
    bool isOpen() const {
        return open_;
    }

    /// Whether the file thread has failed; read without a lock.
    bool failed() const {
        return loadRelaxed(&failed_) != 0;
    }

    /// Copies the error of the file thread (after failed() returned true).
    void copyError(Error &error);

    /// Hands the rest to the file thread, stops and joins it and closes the file. Returns false with the first error
    /// of the file thread or of the close. Does nothing for a sink that is not open or already closed.
    bool close(Error &error);

  private:
    static void run(void *self);
    static void putFormatted(void *self, const unsigned char *data, std::size_t size);
    static bool writeFileOf(void *self, const unsigned char *data, std::size_t size, Error &error);
    static bool writeTimeFileOf(void *self, const unsigned char *data, std::size_t size, Error &error);
    static void putTimeMark(void *self, std::int64_t timeMillis, std::uint64_t position);
    static void putFormattedTimeMark(void *self, std::int64_t timeMillis, std::uint64_t position);

    // A time mark of the binary mode on its way to the file thread.
    struct TimeMark {
        std::int64_t timeMillis;
        std::uint64_t position;
    };

    void runFileThread();
    void failThread(const Error &error);
    void handOver(bool wait);
    void freeBuffers();
    bool writeOut(const unsigned char *data, std::size_t size, Error &error);
    bool writeFile(const unsigned char *data, std::size_t size, Error &error);
    bool flushCompressed(Error &error);
    bool writeTime(const unsigned char *data, std::size_t size, Error &error);
    bool putTimeLine(std::int64_t timeMillis, std::uint64_t position, Error &error);
    bool flushTimeLines(Error &error);
    bool format(const unsigned char *data, std::size_t size, Error &error);
    bool formatFrame(const unsigned char *frame);
    bool reserveCarry(std::size_t size);
    void flushFormatted();
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    void failFormat(int32_t code, const char *message, ...);

    File file_;
    WriteHook hook_;
    WriteHook fileHook_;
    Mutex mutex_;
    Condition condition_;
    Thread thread_;
    unsigned char *buffers_[2] = {nullptr, nullptr};
    std::size_t bufferSize_ = 0;
    std::size_t flushSize_ = 0;
    // The buffer that the caller fills, and its filled size. Caller thread only.
    unsigned char *active_ = nullptr;
    std::size_t used_ = 0;
    std::int64_t lastHandOver_ = 0;
    // The buffer that the file thread writes (nullptr when it is idle) and its size; guarded by mutex_.
    unsigned char *pending_ = nullptr;
    std::size_t pendingSize_ = 0;
    // The time marks of the binary mode: two lists of markCapacity_, one for each buffer. The caller fills the list of
    // its buffer (markCount_ of them); the file thread writes the pending one with the pending buffer (guarded by
    // mutex_ as it).
    TimeMark *marks_[2] = {nullptr, nullptr};
    std::size_t markCapacity_ = 0;
    TimeMark *activeMarks_ = nullptr;
    std::size_t markCount_ = 0;
    const TimeMark *pendingMarks_ = nullptr;
    std::size_t pendingMarkCount_ = 0;
    bool stop_ = false;
    // The error of the file thread: written under mutex_ before failed_ is set, read after it is.
    Error threadError_;
    std::int32_t failed_ = 0;
    bool open_ = false;
    // Keeps the fields that the file thread writes for each record (formattedSize_, carrySize_) off the cache lines of
    // failed_ and the fields before it, which the caller reads for each record: sharing a line costs both threads.
    // 128 bytes: a cache line of Apple silicon, two of x64 (whose prefetcher fetches lines in pairs). Only clang warns
    // of an unused private field, and GCC before 11 rejects [[maybe_unused]] on a field, so the attribute is clang's.
#if defined(__clang__)
    [[maybe_unused]]
#endif
    unsigned char cacheLineGap_[128] = {};
    // The text mode, file thread only after the open: the encoder, the output buffer, the start of a frame that
    // crossed the end of a buffer and the first error of the formatting.
    TextEncoder *encoder_ = nullptr;
    Reallocate reallocate_ = nullptr;
    unsigned char *formatted_ = nullptr;
    std::size_t formattedSize_ = 0;
    unsigned char *carry_ = nullptr;
    std::size_t carryCapacity_ = 0;
    std::size_t carrySize_ = 0;
    Error formatError_;
    bool formatFailed_ = false;
    // The compression, file thread only after the open (and the caller thread after the join): the compressor, and
    // the time (monotonicMillis()) by which its bytes are flushed to the file, -1 when it has none to flush.
    Compressor compressor_;
    std::int64_t syncFlushMillis_ = 0;
    std::int64_t flushDeadline_ = -1;
    // The time file, file thread only after the open (and the caller thread after the join): the file, its
    // compressor, the hook, and the lines formatted for it (timeLinesSize_ of timeLinesCapacity_ bytes).
    File timeFile_;
    Compressor timeCompressor_;
    WriteHook timeFileHook_;
    bool timeText_ = false;
    text::TimeFormat timeFormat_;
    char *timeLines_ = nullptr;
    std::size_t timeLinesCapacity_ = 0;
    std::size_t timeLinesSize_ = 0;
#ifdef DXFG_TAPE_PROBE
    // The probe build: the time of the file thread by stage in nanoseconds, printed by close(). The write and the
    // emit (without the writes in it) are timed at each call, the decoding and the formatting of a record on every
    // PROBE_SAMPLE-th record (the formatting without the emits and the writes in it).
    struct Probe {
        std::int64_t total = 0;
        std::int64_t write = 0;
        std::int64_t emit = 0;
        std::int64_t decode = 0;
        std::int64_t encode = 0;
        std::uint64_t records = 0;
        std::uint64_t sampled = 0;
        std::uint64_t writes = 0;
    };
    Probe probe_;
    void printProbe() const;
#endif
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_FILE_SINK_HPP
