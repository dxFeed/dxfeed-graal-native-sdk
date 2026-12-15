// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_FILE_SINK_HPP
#define DXFG_TAPE_FILE_SINK_HPP

#include "compressor.hpp"
#include "error.hpp"
#include "platform.hpp"
#include "tape_files.hpp"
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
    /// each time mark, compressed as timeCompression says (the kind of the tape). For a split tape only whether each
    /// file has one, next to it.
    const char *timePath = nullptr;
    /// The time of the lines as text in the local time zone (time=text), else in milliseconds (time=long).
    bool timeText = false;
    CompressionSettings timeCompression;
    /// Called before each write to the time file (compressed or not), as fileHook.
    WriteHook timeFileHook;
    /// A split tape: the period of its files in milliseconds, 0 for a tape of one file. The path of a split tape has
    /// the timestamp marker '~'; no file opens at open(), each opens and closes at the calls of the encoder
    /// (splitCalls() or textSplitCalls()), named by SplitFiles, compressed as compression and timeCompression say
    /// (their kinds and levels; a zip entry is named after its file and dated at the open).
    std::int64_t split = 0;
    /// "tmpDir": the directory of the files while they are written, each moved to its place when it is closed;
    /// nullptr for none.
    const char *tmpDir = nullptr;
    /// The retention of a split tape: storageTime in milliseconds and storageSize in bytes, UNLIMITED for none.
    std::int64_t storageTime = UNLIMITED;
    std::int64_t storageSize = UNLIMITED;
    /// The clock of the retention (milliseconds since the epoch) and the clock of the idle close (one that only goes
    /// forward), nullptr for those of the system.
    std::int64_t (*wallClock)() = nullptr;
    std::int64_t (*idleClock)() = nullptr;
    /// How often the file thread of a split tape checks whether its file is idle, in milliseconds; 0 for a second
    /// (FileConstants.MAX_BUFFER_TIME of QD).
    std::int64_t idleCheckMillis = 0;
    /// Moves the files from tmpDir by a copy and a delete, as between volumes (the seam of the tests).
    bool moveByCopy = false;
    /// The binary mode of a split tape: the idle close of the encoder (BinaryEncoder::idleClose(), whose footer goes to
    /// write() and whose close to splitCalls()), called on the file thread while the caller is between batches.
    void *idleCloseContext = nullptr;
    void (*idleClose)(void *context) = nullptr;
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
///
/// A split tape has a file for each period of the times (SinkConfig::split): the encoder opens a file before its header
/// and closes it after its footer (FileWriterImpl.reopenFiles). In the binary mode the calls go with the buffers to the
/// file thread, in the text mode the encoder makes them on the file thread. The file thread closes a file that has
/// been open for twice the period while the caller is between batches (enterBatch() and leaveBatch()), as QD's
/// FlushThread: it takes the buffer of the caller and writes it, then ends the file through the encoder. A closed file
/// moves from tmpDir to its place, and then the retention deletes the oldest files (FileWriterImpl.deleteOldFiles).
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

    /// The files of a split tape for the binary encoder, on the caller thread: an open goes with the next bytes (the
    /// header), a close after the bytes before it (the footer), which it hands over.
    SplitFileCalls splitCalls() {
        return SplitFileCalls{this, &FileSink::markOpen, &FileSink::markClose};
    }

    /// The files of a split tape for the encoder of the text mode, on the file thread.
    SplitFileCalls textSplitCalls() {
        return SplitFileCalls{this, &FileSink::openFormatted, &FileSink::closeFormatted};
    }

    /// A split tape: the caller starts a batch (or the close), waiting while the file thread closes an idle file.
    void enterBatch() {
        const Lock lock(mutex_);

        while (ownedByFileThread_) {
            condition_.wait(mutex_);
        }

        callerBusy_ = true;
    }

    /// A split tape: the caller ends a batch; the file thread may close an idle file until the next enterBatch().
    void leaveBatch() {
        const Lock lock(mutex_);
        callerBusy_ = false;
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

    /// Hands the rest to the file thread, stops and joins it and closes the file (moved from tmpDir; then the
    /// retention of a split tape runs once more, as FileWriterImpl.close). Returns false with the first error of the
    /// file thread or of the close. Does nothing for a sink that is not open or already closed.
    bool close(Error &error);

    /// A writer whose open failed after this sink opened: stops and joins the file thread with nothing handed over, and
    /// closes the files as a failed open of the sink does (the temporary ones are deleted, the others stay empty).
    /// Does nothing for a sink that is not open.
    void abandon();

  private:
    static void run(void *self);
    static void putFormatted(void *self, const unsigned char *data, std::size_t size);
    static bool writeFileOf(void *self, const unsigned char *data, std::size_t size, Error &error);
    static bool writeTimeFileOf(void *self, const unsigned char *data, std::size_t size, Error &error);
    static void putTimeMark(void *self, std::int64_t timeMillis, std::uint64_t position);
    static void putFormattedTimeMark(void *self, std::int64_t timeMillis, std::uint64_t position);
    static void markOpen(void *self, std::int64_t nameTime, std::int64_t clockMillis);
    static void markClose(void *self);
    static void openFormatted(void *self, std::int64_t nameTime, std::int64_t clockMillis);
    static void closeFormatted(void *self);

    // A time mark of the binary mode on its way to the file thread.
    struct TimeMark {
        std::int64_t timeMillis;
        std::uint64_t position;
    };

    // The opening and the closing of the files that go with a buffer of the binary mode of a split tape: the open
    // before its bytes, the close after them.
    struct FileOps {
        bool open = false;
        bool close = false;
        std::int64_t nameTime = 0;
        std::int64_t clockMillis = 0;
    };

    void runFileThread();
    bool processBuffer(const unsigned char *data, std::size_t size, const TimeMark *marks, std::size_t markCount,
                       const FileOps &ops, Error &error);
    void checkIdle();
    bool idleElapsed();
    bool createFiles(const char *path, const char *timePath, Error &error);
    bool openCompressors(const CompressionSettings &compression, const CompressionSettings &timeCompression,
                         Error &error);
    void abandonFiles();
    bool openSplitFiles(std::int64_t nameTime, std::int64_t clockMillis, Error &error);
    bool createFile(File &file, const char *path, char *&openPath, Error &error);
    bool closeFiles(bool finish, Error &error);
    void freePaths();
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
    // The file operations of the buffer of the caller, and of the pending one (guarded by mutex_).
    FileOps activeOps_;
    FileOps pendingOps_;
    // A split tape: the caller is in a batch, and the file thread owns the side of the caller for an idle close (the
    // caller waits in enterBatch()); guarded by mutex_. While it owns it, the file thread writes each buffer that it
    // hands over itself (handOver() reads ownedByFileThread_: the caller reads it only after it waits for the end of
    // the ownership).
    bool callerBusy_ = false;
    bool ownedByFileThread_ = false;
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
    // The files, file thread only after the open (and the caller thread before the start and after the join): the
    // compression of each file, the path of the open file and of its time file (where they are written: in tmpDir,
    // or their place), their places, and the files of a split tape.
    CompressionSettings compression_;
    CompressionSettings timeCompression_;
    bool hasTimeFile_ = false;
    char *openPath_ = nullptr;
    char *openTimePath_ = nullptr;
    char *finalPath_ = nullptr;
    char *finalTimePath_ = nullptr;
    char *tmpDir_ = nullptr;
    bool moveByCopy_ = false;
    std::int64_t split_ = 0;
    SplitFiles splitFiles_;
    std::int64_t storageTime_ = UNLIMITED;
    std::int64_t storageSize_ = UNLIMITED;
    bool storageLimited_ = false;
    std::int64_t (*wallClock_)() = nullptr;
    std::int64_t (*idleClock_)() = nullptr;
    std::int64_t idleCheckMillis_ = 0;
    // The idle close: the time of the last open by idleClock_, the time of the next check by monotonicMillis(), and the
    // call of the binary encoder.
    std::int64_t lastOpen_ = 0;
    std::int64_t nextIdleCheck_ = 0;
    void *idleCloseContext_ = nullptr;
    void (*idleClose_)(void *context) = nullptr;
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
