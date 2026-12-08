// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "file_sink.hpp"

#include "dxfg_v4_tape.h"
#include "scheme.hpp"
#include "text_frames.hpp"

#include <cstdarg>
#include <cstdlib>
#include <cstring>

#ifdef DXFG_TAPE_PROBE
#    include <cstdio>
#endif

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

    // The time file first: when it cannot be created, an existing tape at the path is not truncated yet.
    if (config.timePath != nullptr && !timeFile_.create(config.timePath, error)) {
        return false;
    }

    if (!file_.create(path, error)) {
        Error ignored;
        timeFile_.close(ignored);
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

    if (allocated && config.timePath != nullptr) {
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
    } else if (config.compression.kind != Compression::NONE &&
               !compressor_.open(config.compression, reallocate_, &FileSink::writeFileOf, this, error)) {
        // The error of the compressor; it writes nothing before data comes.
    } else if (config.timePath != nullptr && config.timeCompression.kind != Compression::NONE &&
               !timeCompressor_.open(config.timeCompression, reallocate_, &FileSink::writeTimeFileOf, this, error)) {
        // The error of the compressor of the time file.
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
    Error ignored;
    file_.close(ignored);
    timeFile_.close(ignored);
    return false;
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

void FileSink::endBatch() {
    if ((used_ == 0 && markCount_ == 0) || failed()) {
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
    if (used_ == 0 && markCount_ == 0) {
        return;
    }

    {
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
        condition_.notifyAll();
    }

    // The file thread is done with the other buffer: it cleared pending_ after writing it.
    const bool first = active_ == buffers_[0];
    active_ = first ? buffers_[1] : buffers_[0];
    activeMarks_ = first ? marks_[1] : marks_[0];
    used_ = 0;
    markCount_ = 0;
    lastHandOver_ = monotonicMillis();
}

void FileSink::run(void *self) {
    static_cast<FileSink *>(self)->runFileThread();
}

void FileSink::runFileThread() {
    mutex_.lock();

    for (;;) {
        // Idle: waits for a buffer, or for the time of the sync flush of the compressed bytes.
        while (pending_ == nullptr && !stop_) {
            if (flushDeadline_ < 0) {
                condition_.wait(mutex_);
                continue;
            }

            const std::int64_t left = flushDeadline_ - monotonicMillis();

            if (left <= 0) {
                break;
            }

            condition_.waitFor(mutex_, left);
        }

        if (pending_ == nullptr && !stop_) {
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
            break; // stopped, and everything is written; close() ends a compressed file
        }

        const unsigned char *data = pending_;
        const std::size_t size = pendingSize_;
        const TimeMark *marks = pendingMarks_;
        const std::size_t markCount = pendingMarkCount_;
        const bool skip = loadRelaxed(&failed_) != 0; // after an error the rest is dropped
        mutex_.unlock();

        Error error;
        bool written = true;

        if (!skip) {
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
        }

        mutex_.lock();

        if (!written) {
            failThread(error);
        }

        pending_ = nullptr;
        condition_.notifyAll();
    }

    mutex_.unlock();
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
    } else if (compressor_.isActive() && !compressor_.finish(error)) {
        // The end of the compressed file, on this thread after the join: the trailer or the central directory.
        closed = false;
    } else if (timeCompressor_.isActive() && !timeCompressor_.finish(error)) {
        // The end of the compressed time file.
        closed = false;
    }

    compressor_.release();
    timeCompressor_.release();
    Error closeError;

    if (!file_.close(closeError) && closed) {
        error = closeError;
        closed = false;
    }

    if (!timeFile_.close(closeError) && closed) {
        error = closeError;
        closed = false;
    }

    freeBuffers();
    active_ = nullptr;
    used_ = 0;
    return closed;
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
