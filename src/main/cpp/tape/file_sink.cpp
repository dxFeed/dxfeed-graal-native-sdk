// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "file_sink.hpp"

#include "dxfg_v4_tape.h"
#include "scheme.hpp"
#include "text_frames.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

// endBatch() hands a buffer over once this many bytes have gathered in it...
constexpr std::size_t FLUSH_SIZE = std::size_t{64} << 10;
// ...or once this many milliseconds have passed since the last hand-over.
constexpr std::int64_t FLUSH_INTERVAL_MILLIS = 100;

// The compressed bytes reach the file at most this many milliseconds after they came (by a sync flush), as QD's
// FlushThread flushes a compressed tape every second (FileConstants.MAX_BUFFER_TIME).
constexpr std::int64_t SYNC_FLUSH_MILLIS = 1000;

// The first room of the carry buffer.
constexpr std::size_t MIN_CARRY_CAPACITY = 256;

// The time marks of the binary mode that go with one buffer at most: one for each 16 bytes of the buffer, within these
// bounds (a mark comes with a message of the tape, a few bytes at least; a full list hands the buffer over).
constexpr std::size_t MIN_MARKS = 4;
constexpr std::size_t MAX_MARKS = 4096;

// The size of the buffer of the lines of the time file, which the file thread writes after each buffer of the tape.
constexpr std::size_t TIME_LINES_SIZE = std::size_t{64} << 10;

// The end of a line of the time file: PrintWriter.println of QD writes the line separator of the platform.
#ifdef _WIN32
constexpr char TIME_LINE_END[] = "\r\n";
#else
constexpr char TIME_LINE_END[] = "\n";
#endif

// The longest line of the time file: the time (a long or its text), ':', the position (a long) and the end.
constexpr std::size_t MAX_TIME_LINE = text::MAX_FIELD_TEXT + 1 + 20 + sizeof(TIME_LINE_END);

// The idle close of a split tape: QD's FlushThread looks every second (FileConstants.MAX_BUFFER_TIME) and closes a file
// that has been open for MAX_OPEN_FACTOR periods.
constexpr std::int64_t IDLE_CHECK_MILLIS = 1000;
constexpr std::int64_t MAX_OPEN_FACTOR = 2;

// The names that a temporary file in tmpDir tries before it gives up.
constexpr int TEMP_ATTEMPTS = 100;

// The separator that joins tmpDir and the name of a temporary file (Path.resolve).
#ifdef _WIN32
constexpr char SEPARATOR[] = "\\";
#else
constexpr char SEPARATOR[] = "/";
#endif

// A copy of a text with malloc, nullptr when out of memory.
char *copyText(const char *text) {
    const std::size_t size = std::strlen(text) + 1;
    auto *copy = static_cast<char *>(std::malloc(size));

    if (copy != nullptr) {
        std::memcpy(copy, text, size);
    }

    return copy;
}

// The file name of a path (Path.getFileName()).
const char *fileNameOf(const char *path) {
    const char *name = path + std::strlen(path);

    while (name > path && !isPathSeparator(name[-1])) {
        name--;
    }

    return name;
}

#ifdef DXFG_TAPE_PROBE
// The probe times the decoding and the formatting of every this many-th record.
constexpr std::uint64_t PROBE_SAMPLE = 64;
#endif

} // namespace

FileSink::~FileSink() {
    Error ignored;
    close(ignored);
}

bool FileSink::open(const char *path, const SinkConfig &config, Error &error) {
    bufferSize_ = config.bufferSize != 0 ? config.bufferSize : DEFAULT_BUFFER_SIZE;
    flushSize_ = bufferSize_ < FLUSH_SIZE ? bufferSize_ : FLUSH_SIZE;
    hook_ = config.hook;
    fileHook_ = config.fileHook;
    encoder_ = config.encoder;
    reallocate_ = config.allocator;
    syncFlushMillis_ = config.syncFlushMillis > 0 ? config.syncFlushMillis : SYNC_FLUSH_MILLIS;
    flushDeadline_ = -1;
    timeFileHook_ = config.timeFileHook;
    timeText_ = config.timeText;
    hasTimeFile_ = config.timePath != nullptr;
    compression_ = config.compression;
    timeCompression_ = config.timeCompression;
    moveByCopy_ = config.moveByCopy;
    split_ = config.split;
    storageTime_ = config.storageTime;
    storageSize_ = config.storageSize;
    storageLimited_ = storageTime_ != UNLIMITED || storageSize_ != UNLIMITED;
    wallClock_ = config.wallClock != nullptr ? config.wallClock : &wallClockMillis;
    idleClock_ = config.idleClock != nullptr ? config.idleClock : &monotonicMillis;
    idleCheckMillis_ = config.idleCheckMillis > 0 ? config.idleCheckMillis : IDLE_CHECK_MILLIS;
    idleCloseContext_ = config.idleCloseContext;
    idleClose_ = config.idleClose;

    if (config.tmpDir != nullptr) {
        tmpDir_ = copyText(config.tmpDir);

        if (tmpDir_ == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the name of tmpDir");
            return false;
        }
    }

    // A tape of one file creates its files now (the time file first: when it cannot be created, an existing tape at
    // the path is not truncated yet); a split tape creates each file at the call of the encoder.
    if (split_ != 0 ? !splitFiles_.init(path, config.compression.kind, hasTimeFile_, error)
                    : !createFiles(path, config.timePath, error)) {
        std::free(tmpDir_);
        tmpDir_ = nullptr;
        return false;
    }

    buffers_[0] = static_cast<unsigned char *>(std::malloc(bufferSize_));
    buffers_[1] = static_cast<unsigned char *>(std::malloc(bufferSize_));
    bool allocated = buffers_[0] != nullptr && buffers_[1] != nullptr;

    if (allocated && encoder_ != nullptr) {
        // The text mode: the output buffer.
        formatted_ = static_cast<unsigned char *>(reallocate(reallocate_, nullptr, bufferSize_));
        allocated = formatted_ != nullptr;
    }

    if (allocated && hasTimeFile_) {
        // The time file: the lines, and the lists of the marks of the binary mode.
        timeLinesCapacity_ = TIME_LINES_SIZE;
        timeLines_ = static_cast<char *>(reallocate(reallocate_, nullptr, timeLinesCapacity_));
        allocated = timeLines_ != nullptr;

        if (allocated && encoder_ == nullptr) {
            const std::size_t marks = bufferSize_ / 16;
            markCapacity_ = marks < MIN_MARKS ? MIN_MARKS : marks > MAX_MARKS ? MAX_MARKS : marks;
            marks_[0] = static_cast<TimeMark *>(std::malloc(markCapacity_ * sizeof(TimeMark)));
            marks_[1] = static_cast<TimeMark *>(std::malloc(markCapacity_ * sizeof(TimeMark)));
            allocated = marks_[0] != nullptr && marks_[1] != nullptr;
        }

        if (timeText_) {
            loadTimeZone();
            timeFormat_ = text::TimeFormat();
        }
    }

    if (!allocated) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the buffers of the file (%d x %zu bytes)",
                  encoder_ != nullptr ? 3 : 2, bufferSize_);
    } else if (split_ == 0 && !openCompressors(config.compression, config.timeCompression, error)) {
        // The error of a compressor; it writes nothing before data comes.
    } else if (thread_.start(&FileSink::run, this, error)) {
        active_ = buffers_[0];
        used_ = 0;
        activeMarks_ = marks_[0];
        markCount_ = 0;
        lastHandOver_ = monotonicMillis();
        open_ = true;
        return true;
    }

    compressor_.release();
    timeCompressor_.release();
    freeBuffers();
    abandonFiles();
    std::free(tmpDir_);
    tmpDir_ = nullptr;
    return false;
}

bool FileSink::createFiles(const char *path, const char *timePath, Error &error) {
    // FileWriterImpl.reopenFiles: the places of the files, and with tmpDir (created if missing, as
    // checkOrCreateDirectory) a new temporary file there for each, moved to its place at the close.
    freePaths();
    finalPath_ = copyText(path);
    finalTimePath_ = timePath != nullptr ? copyText(timePath) : nullptr;

    if (finalPath_ == nullptr || (timePath != nullptr && finalTimePath_ == nullptr)) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the name of the file %s", path);
        freePaths();
        return false;
    }

    if (tmpDir_ != nullptr && !createDirectories(tmpDir_, error)) {
        freePaths();
        return false;
    }

    if (timePath != nullptr && !createFile(timeFile_, finalTimePath_, openTimePath_, error)) {
        freePaths();
        return false;
    }

    if (!createFile(file_, finalPath_, openPath_, error)) {
        abandonFiles();
        return false;
    }

    return true;
}

bool FileSink::createFile(File &file, const char *path, char *&openPath, Error &error) {
    if (tmpDir_ == nullptr) {
        return file.create(path, error);
    }

    // Files.createTempFile(tmpDir, the file name, null): a new file named by the file name, a random number and ".tmp".
    const char *name = fileNameOf(path);
    const std::size_t dirSize = std::strlen(tmpDir_);
    const bool separated = dirSize != 0 && isDirectorySeparator(tmpDir_[dirSize - 1]);
    const std::size_t size = dirSize + sizeof(SEPARATOR) + std::strlen(name) + 20 + sizeof(".tmp");
    openPath = static_cast<char *>(std::malloc(size));

    if (openPath == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the name of a temporary file of %s", path);
        return false;
    }

    bool exists = true;

    for (int attempt = 0; exists && attempt < TEMP_ATTEMPTS; attempt++) {
        std::snprintf(openPath, size, "%s%s%s%llu.tmp", tmpDir_, separated ? "" : SEPARATOR, name,
                      static_cast<unsigned long long>(randomBits()));

        if (file.createNew(openPath, exists, error)) {
            return true;
        }
    }

    if (exists) {
        error.set(DXFG_V4_TAPE_ERROR_IO, "No new name for a temporary file of %s in %s", name, tmpDir_);
    }

    std::free(openPath);
    openPath = nullptr;
    return false;
}

bool FileSink::openCompressors(const CompressionSettings &compression, const CompressionSettings &timeCompression,
                               Error &error) {
    if (compression.kind != Compression::NONE &&
        !compressor_.open(compression, reallocate_, &FileSink::writeFileOf, this, error)) {
        return false;
    }

    if (finalTimePath_ != nullptr && timeCompression.kind != Compression::NONE &&
        !timeCompressor_.open(timeCompression, reallocate_, &FileSink::writeTimeFileOf, this, error)) {
        compressor_.release();
        return false;
    }

    return true;
}

bool FileSink::openSplitFiles(std::int64_t nameTime, std::int64_t clockMillis, Error &error) {
    // FileWriterImpl.reopenFiles of a split tape: the files named by the time; a zip entry is named after its file
    // and dated by the clock (ZipOutputStream.putNextEntry).
    const char *path = splitFiles_.pathForTime(nameTime);

    if (!createFiles(path, hasTimeFile_ ? splitFiles_.timePath() : nullptr, error)) {
        return false;
    }

    CompressionSettings compression = compression_;
    CompressionSettings timeCompression = timeCompression_;

    if (compression.kind == Compression::ZIP) {
        zipEntryNameOf(finalPath_, compression.entryName, compression.entryNameSize);
        compression.dosDateTime = dosDateTime(clockMillis);
    }

    if (finalTimePath_ != nullptr && timeCompression.kind == Compression::ZIP) {
        zipEntryNameOf(finalTimePath_, timeCompression.entryName, timeCompression.entryNameSize);
        timeCompression.dosDateTime = dosDateTime(clockMillis);
    }

    if (!openCompressors(compression, timeCompression, error)) {
        abandonFiles();
        return false;
    }

    lastOpen_ = idleClock_();
    nextIdleCheck_ = monotonicMillis() + idleCheckMillis_;
    return true;
}

bool FileSink::closeFiles(bool finish, Error &error) {
    // FileWriterImpl.closeCurrentFiles: the end of the compressed files, then the data file and its close handler (the
    // move from tmpDir, the retention), then the time file and its move. The first error is returned; a step after
    // it still runs (with finish false, after a failure, the compressed files are left unfinished).
    bool closed = true;
    Error stepError;
    const auto fail = [&closed, &error, &stepError]() {
        if (closed) {
            error = stepError;
            closed = false;
        }
    };

    flushDeadline_ = -1;

    if (finish && compressor_.isActive() && !compressor_.finish(stepError)) {
        fail();
    }

    if (finish && timeCompressor_.isActive() && !timeCompressor_.finish(stepError)) {
        fail();
    }

    compressor_.release();
    timeCompressor_.release();

    if (!file_.close(stepError)) {
        fail();
    }

    if (openPath_ != nullptr && !moveFile(openPath_, finalPath_, moveByCopy_, stepError)) {
        fail();
    }

    if (split_ != 0 && storageLimited_) {
        splitFiles_.deleteOldFiles(wallClock_(), storageTime_, storageSize_);
    }

    if (!timeFile_.close(stepError)) {
        fail();
    }

    if (openTimePath_ != nullptr && !moveFile(openTimePath_, finalTimePath_, moveByCopy_, stepError)) {
        fail();
    }

    freePaths();
    return closed;
}

void FileSink::abandonFiles() {
    // A failed open: the files close, and the temporary ones are deleted (the others stay, empty).
    Error ignored;
    file_.close(ignored);
    timeFile_.close(ignored);

    if (openPath_ != nullptr) {
        deleteFile(openPath_);
    }

    if (openTimePath_ != nullptr) {
        deleteFile(openTimePath_);
    }

    freePaths();
}

void FileSink::freePaths() {
    std::free(openPath_);
    std::free(openTimePath_);
    std::free(finalPath_);
    std::free(finalTimePath_);
    openPath_ = nullptr;
    openTimePath_ = nullptr;
    finalPath_ = nullptr;
    finalTimePath_ = nullptr;
}

void FileSink::freeBuffers() {
    std::free(buffers_[0]);
    std::free(buffers_[1]);
    std::free(formatted_);
    std::free(carry_);
    buffers_[0] = nullptr;
    buffers_[1] = nullptr;
    formatted_ = nullptr;
    carry_ = nullptr;
    carryCapacity_ = 0;
    carrySize_ = 0;
    std::free(marks_[0]);
    std::free(marks_[1]);
    std::free(timeLines_);
    marks_[0] = nullptr;
    marks_[1] = nullptr;
    activeMarks_ = nullptr;
    markCapacity_ = 0;
    markCount_ = 0;
    timeLines_ = nullptr;
    timeLinesCapacity_ = 0;
    timeLinesSize_ = 0;
}

void FileSink::write(const void *data, std::size_t size) {
    const auto *bytes = static_cast<const unsigned char *>(data);

    while (size > 0) {
        if (failed()) {
            return;
        }

        const std::size_t room = bufferSize_ - used_;
        const std::size_t chunk = size < room ? size : room;
        std::memcpy(active_ + used_, bytes, chunk);
        used_ += chunk;
        bytes += chunk;
        size -= chunk;

        if (used_ == bufferSize_) {
            handOver(true);
        }
    }
}

void FileSink::putByte(unsigned char byte) {
    if (failed()) {
        return;
    }

    if (used_ == bufferSize_) {
        write(&byte, 1); // a buffer that the last putByte() filled
        return;
    }

    active_[used_++] = byte;
}

void FileSink::putTimeMark(void *self, std::int64_t timeMillis, std::uint64_t position) {
    auto *sink = static_cast<FileSink *>(self);

    if (sink->failed()) {
        return;
    }

    if (sink->markCount_ == sink->markCapacity_) {
        sink->handOver(true);
    }

    sink->activeMarks_[sink->markCount_++] = TimeMark{timeMillis, position};
}

void FileSink::markOpen(void *self, std::int64_t nameTime, std::int64_t clockMillis) {
    auto *sink = static_cast<FileSink *>(self);

    // The open goes in front of the bytes of the buffer: a buffer with bytes (of no file) goes first.
    if (sink->used_ != 0 || sink->markCount_ != 0 || sink->activeOps_.open || sink->activeOps_.close) {
        sink->handOver(true);
    }

    sink->activeOps_.open = true;
    sink->activeOps_.nameTime = nameTime;
    sink->activeOps_.clockMillis = clockMillis;
}

void FileSink::markClose(void *self) {
    // After the footer: the buffer goes with the close, so that the next file starts in the next one.
    auto *sink = static_cast<FileSink *>(self);
    sink->activeOps_.close = true;
    sink->handOver(true);
}

void FileSink::openFormatted(void *self, std::int64_t nameTime, std::int64_t clockMillis) {
    auto *sink = static_cast<FileSink *>(self);

    if (!sink->formatFailed_ && !sink->openSplitFiles(nameTime, clockMillis, sink->formatError_)) {
        sink->formatFailed_ = true;
    }
}

void FileSink::closeFormatted(void *self) {
    // The text and the time lines of the file before its close.
    auto *sink = static_cast<FileSink *>(self);
    sink->flushFormatted();

    if (!sink->formatFailed_ && !sink->flushTimeLines(sink->formatError_)) {
        sink->formatFailed_ = true;
    }

    if (!sink->formatFailed_ && !sink->closeFiles(true, sink->formatError_)) {
        sink->formatFailed_ = true;
    }
}

void FileSink::endBatch() {
    if ((used_ == 0 && markCount_ == 0 && !activeOps_.open && !activeOps_.close) || failed()) {
        return;
    }

    if (used_ < flushSize_ && monotonicMillis() - lastHandOver_ < FLUSH_INTERVAL_MILLIS) {
        return;
    }

    handOver(false);
}

void FileSink::copyError(Error &error) {
    const Lock lock(mutex_);
    error = threadError_;
}

void FileSink::handOver(bool wait) {
    if (used_ == 0 && markCount_ == 0 && !activeOps_.open && !activeOps_.close) {
        return;
    }

    if (ownedByFileThread_) {
        // The file thread owns the side of the caller (an idle close): it writes the buffer itself.
        Error error;

        if (!failed() && !processBuffer(active_, used_, activeMarks_, markCount_, activeOps_, error)) {
            const Lock lock(mutex_);
            failThread(error);
        }
    } else {
        const Lock lock(mutex_);

        // The file thread still writes the other buffer: both are full.
        while (pending_ != nullptr) {
            if (!wait) {
                return;
            }

            condition_.wait(mutex_);
        }

        pending_ = active_;
        pendingSize_ = used_;
        pendingMarks_ = activeMarks_;
        pendingMarkCount_ = markCount_;
        pendingOps_ = activeOps_;
        condition_.notifyAll();

        // The file thread is done with the other buffer: it cleared pending_ after writing it.
        const bool first = active_ == buffers_[0];
        active_ = first ? buffers_[1] : buffers_[0];
        activeMarks_ = first ? marks_[1] : marks_[0];
    }

    used_ = 0;
    markCount_ = 0;
    activeOps_ = FileOps();
    lastHandOver_ = monotonicMillis();
}

void FileSink::run(void *self) {
    static_cast<FileSink *>(self)->runFileThread();
}

void FileSink::runFileThread() {
    mutex_.lock();

    for (;;) {
        // Idle: waits for a buffer, for the time of the sync flush of the compressed bytes, or for the next check of
        // the idle file of a split tape.
        while (pending_ == nullptr && !stop_) {
            const std::int64_t now = monotonicMillis();
            std::int64_t wait = flushDeadline_ >= 0 ? flushDeadline_ - now : INT64_MAX;

            if (split_ != 0 && file_.isOpen() && nextIdleCheck_ - now < wait) {
                wait = nextIdleCheck_ - now;
            }

            if (wait <= 0) {
                break;
            }

            if (wait == INT64_MAX) {
                condition_.wait(mutex_);
            } else {
                condition_.waitFor(mutex_, wait);
            }
        }

        if (pending_ == nullptr && !stop_) {
            const std::int64_t now = monotonicMillis();

            if (split_ != 0 && file_.isOpen() && now >= nextIdleCheck_) {
                nextIdleCheck_ = now + idleCheckMillis_;
                checkIdle();
                continue;
            }

            // The time of the sync flush has come with no buffer to write.
            const bool skip = loadRelaxed(&failed_) != 0;
            mutex_.unlock();

            Error error;
            const bool flushed = skip || flushCompressed(error);
            flushDeadline_ = -1;
            mutex_.lock();

            if (!flushed) {
                failThread(error);
            }

            continue;
        }

        if (pending_ == nullptr) {
            break; // stopped, and everything is written; close() ends the last file
        }

        const unsigned char *data = pending_;
        const std::size_t size = pendingSize_;
        const TimeMark *marks = pendingMarks_;
        const std::size_t markCount = pendingMarkCount_;
        const FileOps ops = pendingOps_;
        const bool skip = loadRelaxed(&failed_) != 0; // after an error the rest is dropped
        mutex_.unlock();

        Error error;
        const bool written = skip || processBuffer(data, size, marks, markCount, ops, error);
        mutex_.lock();

        if (!written) {
            failThread(error);
        }

        pending_ = nullptr;
        condition_.notifyAll();
    }

    mutex_.unlock();
}

bool FileSink::processBuffer(const unsigned char *data, std::size_t size, const TimeMark *marks,
                             std::size_t markCount, const FileOps &ops, Error &error) {
    // A split tape: the next file opens before the bytes of the buffer (its header).
    if (ops.open && !openSplitFiles(ops.nameTime, ops.clockMillis, error)) {
        return false;
    }

    bool written = true;

    if (encoder_ != nullptr) {
        written = format(data, size, error);
    } else if (size != 0) {
        written = writeOut(data, size, error);
    }

    // The lines of the time marks, after the bytes of the tape that they come with.
    for (std::size_t i = 0; written && i < markCount; i++) {
        written = putTimeLine(marks[i].timeMillis, marks[i].position, error);
    }

    if (written && timeLines_ != nullptr) {
        written = flushTimeLines(error);
    }

    // A stream of buffers flushes its compressed bytes by the time too.
    if (written && flushDeadline_ >= 0 && monotonicMillis() >= flushDeadline_) {
        written = flushCompressed(error);
    }

    // A split tape: the file closes after the bytes of the buffer (its footer).
    if (written && ops.close) {
        written = closeFiles(true, error);
    }

    return written;
}

bool FileSink::idleElapsed() {
    const std::int64_t limit = split_ > INT64_MAX / MAX_OPEN_FACTOR ? INT64_MAX : split_ * MAX_OPEN_FACTOR;
    return idleClock_() - lastOpen_ >= limit;
}

void FileSink::checkIdle() {
    // FileWriterImpl.FlushThread: a file open for MAX_OPEN_FACTOR periods closes. The writer closes it between the
    // batches of the caller only (holding mutex_ here, as at the return), by the time since its open.
    if (callerBusy_ || loadRelaxed(&failed_) != 0 || !idleElapsed()) {
        return;
    }

    ownedByFileThread_ = true;
    mutex_.unlock();

    // The buffer of the caller first (QD writes the data of a batch within a second), then the end of the file by the
    // encoder: its footer, and its close.
    handOver(true);

    if (!failed() && file_.isOpen() && idleElapsed()) {
        if (encoder_ != nullptr) {
            encoder_->idleClose();

            if (formatFailed_) {
                const Lock lock(mutex_);
                failThread(formatError_);
            }
        } else if (idleClose_ != nullptr) {
            idleClose_(idleCloseContext_);
        }
    }

    mutex_.lock();
    ownedByFileThread_ = false;
    condition_.notifyAll();
}

void FileSink::failThread(const Error &error) {
    threadError_ = error;
    storeRelease(&failed_, 1);
}

bool FileSink::flushCompressed(Error &error) {
    flushDeadline_ = -1;
    return compressor_.flush(error) && (!timeCompressor_.isActive() || timeCompressor_.flush(error));
}

void FileSink::putFormattedTimeMark(void *self, std::int64_t timeMillis, std::uint64_t position) {
    auto *sink = static_cast<FileSink *>(self);

    if (!sink->formatFailed_ && !sink->putTimeLine(timeMillis, position, sink->formatError_)) {
        sink->formatFailed_ = true;
    }
}

bool FileSink::putTimeLine(std::int64_t timeMillis, std::uint64_t position, Error &error) {
    // TimestampedPosition.writeTo: the time (Long.toString, or TimeFormat.DEFAULT.withTimeZone().withMillis()), ':'
    // and the position, then the line separator.
    if (timeLinesCapacity_ - timeLinesSize_ < MAX_TIME_LINE && !flushTimeLines(error)) {
        return false;
    }

    char *const start = timeLines_ + timeLinesSize_;
    char *p = timeText_ ? timeFormat_.format(start, timeMillis, true) : text::putLong(start, timeMillis);
    *p++ = ':';
    p = text::putLong(p, static_cast<std::int64_t>(position));
    std::memcpy(p, TIME_LINE_END, sizeof(TIME_LINE_END) - 1);
    p += sizeof(TIME_LINE_END) - 1;
    timeLinesSize_ += static_cast<std::size_t>(p - start);
    return true;
}

bool FileSink::flushTimeLines(Error &error) {
    const std::size_t size = timeLinesSize_;
    timeLinesSize_ = 0;
    return size == 0 || writeTime(reinterpret_cast<const unsigned char *>(timeLines_), size, error);
}

bool FileSink::writeTime(const unsigned char *data, std::size_t size, Error &error) {
    if (!timeCompressor_.isActive()) {
        return writeTimeFileOf(this, data, size, error);
    }

    if (!timeCompressor_.write(data, size, error)) {
        return false;
    }

    if (flushDeadline_ < 0) {
        flushDeadline_ = monotonicMillis() + syncFlushMillis_;
    }

    return true;
}

bool FileSink::writeTimeFileOf(void *self, const unsigned char *data, std::size_t size, Error &error) {
    auto *sink = static_cast<FileSink *>(self);

    if (sink->timeFileHook_.beforeWrite != nullptr &&
        !sink->timeFileHook_.beforeWrite(sink->timeFileHook_.context, data, size, error)) {
        return false;
    }

    return sink->timeFile_.write(data, size, error);
}

bool FileSink::writeOut(const unsigned char *data, std::size_t size, Error &error) {
    if (hook_.beforeWrite != nullptr && !hook_.beforeWrite(hook_.context, data, size, error)) {
        return false;
    }

    if (!compressor_.isActive()) {
        return writeFile(data, size, error);
    }

    if (!compressor_.write(data, size, error)) {
        return false;
    }

    if (flushDeadline_ < 0) {
        flushDeadline_ = monotonicMillis() + syncFlushMillis_;
    }

    return true;
}

bool FileSink::writeFileOf(void *self, const unsigned char *data, std::size_t size, Error &error) {
    return static_cast<FileSink *>(self)->writeFile(data, size, error);
}

bool FileSink::writeFile(const unsigned char *data, std::size_t size, Error &error) {
    if (fileHook_.beforeWrite != nullptr && !fileHook_.beforeWrite(fileHook_.context, data, size, error)) {
        return false;
    }

#ifdef DXFG_TAPE_PROBE
    const std::int64_t start = monotonicNanos();
    const bool written = file_.write(data, size, error);
    probe_.write += monotonicNanos() - start;
    probe_.writes++;
    return written;
#else
    return file_.write(data, size, error);
#endif
}

bool FileSink::format(const unsigned char *data, std::size_t size, Error &error) {
#ifdef DXFG_TAPE_PROBE
    const std::int64_t probeStart = monotonicNanos();
#endif
    const unsigned char *p = data;
    const unsigned char *const end = data + size;

    while (!formatFailed_) {
        if (carrySize_ != 0) {
            // A frame that crossed the end of the last buffer: its header first (with its size), then the rest.
            const std::size_t needed = frames::frameSize(carry_, carrySize_);
            const std::size_t wanted = needed != 0 ? needed : frames::RECORD_AT;

            if (!reserveCarry(wanted)) {
                break;
            }

            const auto available = static_cast<std::size_t>(end - p);
            const std::size_t taken = wanted - carrySize_ < available ? wanted - carrySize_ : available;
            std::memcpy(carry_ + carrySize_, p, taken);
            carrySize_ += taken;
            p += taken;

            if (carrySize_ < wanted) {
                break; // the frame goes on in the next buffer
            }

            if (needed != 0) {
                carrySize_ = 0;
                formatFrame(carry_);
            }

            continue;
        }

        if (p == end) {
            break;
        }

        const auto available = static_cast<std::size_t>(end - p);
        const std::size_t needed = frames::frameSize(p, available);

        if (needed != 0 && needed <= available) {
            formatFrame(p);
            p += needed;
            continue;
        }

        // The frame goes on in the next buffer.
        if (!reserveCarry(needed != 0 ? needed : frames::RECORD_AT)) {
            break;
        }

        std::memcpy(carry_, p, available);
        carrySize_ = available;
        p = end;
    }

    // The text of the buffer goes to the file as soon as its bytes would without the formatting.
    flushFormatted();
#ifdef DXFG_TAPE_PROBE
    probe_.total += monotonicNanos() - probeStart;
#endif

    if (formatFailed_) {
        error = formatError_;
        return false;
    }

    return true;
}

bool FileSink::formatFrame(const unsigned char *frame) {
    switch (frame[0]) {
    case frames::RECORD: {
#ifdef DXFG_TAPE_PROBE
        const bool sample = ++probe_.records % PROBE_SAMPLE == 0;
        const std::int64_t decodeStart = sample ? monotonicNanos() : 0;
#endif
        TextRecord record;
        record.record = frames::load<std::int32_t>(frame + frames::RECORD_AT);
        record.eventFlags = frames::load<std::int32_t>(frame + frames::EVENT_FLAGS_AT);
        record.eventTimeSequence = frames::load<std::int64_t>(frame + frames::TIME_SEQUENCE_AT);
        record.symbolSize = static_cast<std::size_t>(frames::load<std::uint64_t>(frame + frames::SYMBOL_SIZE_AT));
        record.symbol = reinterpret_cast<const char *>(frame + frames::RECORD_HEADER);
        // The values and the strings in place: the frame is whole here (in the buffer or in the carry buffer).
        record.slots = frame + frames::slotsAt(record.symbolSize);
        record.strings =
            record.slots + static_cast<std::size_t>(encoder_->records()[record.record].fieldCount) * frames::SLOT_SIZE;

#ifdef DXFG_TAPE_PROBE
        const std::int64_t encodeStart = sample ? monotonicNanos() : 0;
        const std::int64_t emitBefore = probe_.emit + probe_.write;
        const bool written = encoder_->writeRecord(record);

        if (sample) {
            const std::int64_t encodeEnd = monotonicNanos();
            probe_.decode += encodeStart - decodeStart;
            probe_.encode += encodeEnd - encodeStart - (probe_.emit + probe_.write - emitBefore);
            probe_.sampled++;
        }

        if (!written) {
#else
        if (!encoder_->writeRecord(record)) {
#endif
            failFormat(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory to format a record of %s",
                       encoder_->records()[record.record].name);
            return false;
        }

        return true;
    }
    case frames::CLOCK:
        encoder_->setClock(frames::loadClock(frame));
        return true;
    case frames::BATCH_END:
        encoder_->endBatch();
        return true;
    default: // FINISH
        encoder_->finish();
        return true;
    }
}

bool FileSink::reserveCarry(std::size_t size) {
    if (size <= carryCapacity_) {
        return true;
    }

    std::size_t capacity = carryCapacity_ * 2 > MIN_CARRY_CAPACITY ? carryCapacity_ * 2 : MIN_CARRY_CAPACITY;
    capacity = capacity > size ? capacity : size;
    auto *grown = static_cast<unsigned char *>(reallocate(reallocate_, carry_, capacity));

    if (grown == nullptr) {
        failFormat(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a record of %zu bytes on the file thread", size);
        return false;
    }

    carry_ = grown;
    carryCapacity_ = capacity;
    return true;
}

void FileSink::putFormatted(void *self, const unsigned char *data, std::size_t size) {
    auto *sink = static_cast<FileSink *>(self);
#ifdef DXFG_TAPE_PROBE
    const std::int64_t start = monotonicNanos();
    const std::int64_t writeBefore = sink->probe_.write;
    struct EmitTimer {
        FileSink *sink;
        std::int64_t start;
        std::int64_t writeBefore;
        ~EmitTimer() {
            sink->probe_.emit += monotonicNanos() - start - (sink->probe_.write - writeBefore);
        }
    } timer{sink, start, writeBefore};
#endif

    while (size > 0 && !sink->formatFailed_) {
        const std::size_t room = sink->bufferSize_ - sink->formattedSize_;
        const std::size_t chunk = size < room ? size : room;
        std::memcpy(sink->formatted_ + sink->formattedSize_, data, chunk);
        sink->formattedSize_ += chunk;
        data += chunk;
        size -= chunk;

        if (sink->formattedSize_ == sink->bufferSize_) {
            sink->flushFormatted();
        }
    }
}

void FileSink::flushFormatted() {
    const std::size_t size = formattedSize_;
    formattedSize_ = 0;

    if (size != 0 && !formatFailed_ && !writeOut(formatted_, size, formatError_)) {
        formatFailed_ = true;
    }
}

void FileSink::failFormat(int32_t code, const char *message, ...) {
    if (formatFailed_) {
        return;
    }

    va_list arguments;
    va_start(arguments, message);
    formatError_.setV(code, message, arguments);
    va_end(arguments);
    formatFailed_ = true;
}

bool FileSink::close(Error &error) {
    if (!open_) {
        return true;
    }

    open_ = false;

    if (!failed()) {
        handOver(true);
    }

    {
        const Lock lock(mutex_);
        stop_ = true;
        condition_.notifyAll();
    }

    thread_.join();
#ifdef DXFG_TAPE_PROBE
    printProbe();
#endif
    bool closed = true;

    if (loadRelaxed(&failed_) != 0) {
        error = threadError_;
        closed = false;
    }

    // The open file, on this thread after the join: the end of a compressed file (the trailer or the central
    // directory), the close and the move from tmpDir. After an error of the file thread the files close as they are.
    if (file_.isOpen() || timeFile_.isOpen()) {
        Error closeError;

        if (!closeFiles(closed, closeError) && closed) {
            error = closeError;
            closed = false;
        }
    }

    // FileWriterImpl.close runs the retention once more.
    if (split_ != 0 && storageLimited_) {
        splitFiles_.deleteOldFiles(wallClock_(), storageTime_, storageSize_);
    }

    compressor_.release();
    timeCompressor_.release();
    freeBuffers();
    freePaths();
    std::free(tmpDir_);
    tmpDir_ = nullptr;
    active_ = nullptr;
    used_ = 0;
    return closed;
}

void FileSink::abandon() {
    if (!open_) {
        return;
    }

    open_ = false;

    {
        const Lock lock(mutex_);
        stop_ = true;
        condition_.notifyAll();
    }

    thread_.join();
    compressor_.release();
    timeCompressor_.release();
    abandonFiles();
    freeBuffers();
    std::free(tmpDir_);
    tmpDir_ = nullptr;
    active_ = nullptr;
    used_ = 0;
}

#ifdef DXFG_TAPE_PROBE
void FileSink::printProbe() const {
    if (encoder_ == nullptr || probe_.records == 0 || probe_.sampled == 0) {
        return;
    }

    // The cost of one read of the clock, which each timed interval holds once.
    constexpr int CLOCK_READS = 10000;
    const std::int64_t clockStart = monotonicNanos();

    for (int i = 0; i < CLOCK_READS - 1; i++) {
        monotonicNanos();
    }

    const double clock = static_cast<double>(monotonicNanos() - clockStart) / CLOCK_READS;

    // Per record, in nanoseconds; the sampled stages scaled to all the records, the rest is the frame loop, the carry
    // and the frames that are not records.
    const double records = static_cast<double>(probe_.records);
    const double sampled = static_cast<double>(probe_.sampled);
    const double total = static_cast<double>(probe_.total) / records;
    const double write = (static_cast<double>(probe_.write) - clock * static_cast<double>(probe_.writes)) / records;
    const double emit = static_cast<double>(probe_.emit) / records;
    const double decode = static_cast<double>(probe_.decode) / sampled - clock;
    const double encode = static_cast<double>(probe_.encode) / sampled - clock;
    std::fprintf(stderr,
                 "probe: %llu records, %llu sampled, %llu writes, clock %.1f ns; ns/record: total %.1f, decode %.1f, "
                 "encode %.1f, emit %.1f, write %.1f, other %.1f\n",
                 static_cast<unsigned long long>(probe_.records), static_cast<unsigned long long>(probe_.sampled),
                 static_cast<unsigned long long>(probe_.writes), clock, total, decode, encode, emit, write,
                 total - decode - encode - emit - write);
}
#endif

} // namespace dxfg::tape
