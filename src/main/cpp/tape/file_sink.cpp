// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "file_sink.hpp"

#include "dxfg_v4_tape.h"
#include "qd_constants.hpp"
#include "scheme.hpp"
#include "text_frames.hpp"

#include <cstdarg>
#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

// endBatch() hands a buffer over once this many bytes have gathered in it...
constexpr std::size_t FLUSH_SIZE = std::size_t{64} << 10;
// ...or once this many milliseconds have passed since the last hand-over.
constexpr std::int64_t FLUSH_INTERVAL_MILLIS = 100;

// The first room of the carry buffer.
constexpr std::size_t MIN_CARRY_CAPACITY = 256;

} // namespace

FileSink::~FileSink() {
    Error ignored;
    close(ignored);
}

bool FileSink::open(const char *path, std::size_t bufferSize, const WriteHook &hook, TextEncoder *encoder,
                    Reallocate allocator, Error &error) {
    bufferSize_ = bufferSize != 0 ? bufferSize : DEFAULT_BUFFER_SIZE;
    flushSize_ = bufferSize_ < FLUSH_SIZE ? bufferSize_ : FLUSH_SIZE;
    hook_ = hook;
    encoder_ = encoder;
    reallocate_ = allocator;

    if (!file_.create(path, error)) {
        return false;
    }

    buffers_[0] = static_cast<unsigned char *>(std::malloc(bufferSize_));
    buffers_[1] = static_cast<unsigned char *>(std::malloc(bufferSize_));
    bool allocated = buffers_[0] != nullptr && buffers_[1] != nullptr;

    if (allocated && encoder_ != nullptr) {
        // The text mode: the output buffer and the values of the largest record.
        for (std::int32_t r = 0; r < scheme::RECORD_COUNT; r++) {
            const auto count = static_cast<std::size_t>(scheme::RECORDS[r].fieldCount);
            maxFieldCount_ = count > maxFieldCount_ ? count : maxFieldCount_;
        }

        formatted_ = static_cast<unsigned char *>(reallocate(reallocate_, nullptr, bufferSize_));
        values_ = static_cast<std::int64_t *>(reallocate(reallocate_, nullptr, (maxFieldCount_ + 1) * sizeof(*values_)));
        stringOffsets_ = static_cast<std::size_t *>(
            reallocate(reallocate_, nullptr, (maxFieldCount_ + 1) * sizeof(*stringOffsets_)));
        stringSizes_ =
            static_cast<std::size_t *>(reallocate(reallocate_, nullptr, (maxFieldCount_ + 1) * sizeof(*stringSizes_)));
        allocated = formatted_ != nullptr && values_ != nullptr && stringOffsets_ != nullptr && stringSizes_ != nullptr;
    }

    if (!allocated) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the buffers of the file (%d x %zu bytes)",
                  encoder_ != nullptr ? 3 : 2, bufferSize_);
    } else if (thread_.start(&FileSink::run, this, error)) {
        active_ = buffers_[0];
        used_ = 0;
        lastHandOver_ = monotonicMillis();
        open_ = true;
        return true;
    }

    freeBuffers();
    Error ignored;
    file_.close(ignored);
    return false;
}

void FileSink::freeBuffers() {
    std::free(buffers_[0]);
    std::free(buffers_[1]);
    std::free(formatted_);
    std::free(carry_);
    std::free(values_);
    std::free(stringOffsets_);
    std::free(stringSizes_);
    buffers_[0] = nullptr;
    buffers_[1] = nullptr;
    formatted_ = nullptr;
    carry_ = nullptr;
    carryCapacity_ = 0;
    carrySize_ = 0;
    values_ = nullptr;
    stringOffsets_ = nullptr;
    stringSizes_ = nullptr;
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

void FileSink::endBatch() {
    if (used_ == 0 || failed()) {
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
    if (used_ == 0) {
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
        condition_.notifyAll();
    }

    // The file thread is done with the other buffer: it cleared pending_ after writing it.
    active_ = active_ == buffers_[0] ? buffers_[1] : buffers_[0];
    used_ = 0;
    lastHandOver_ = monotonicMillis();
}

void FileSink::run(void *self) {
    static_cast<FileSink *>(self)->runFileThread();
}

void FileSink::runFileThread() {
    mutex_.lock();

    for (;;) {
        while (pending_ == nullptr && !stop_) {
            condition_.wait(mutex_);
        }

        if (pending_ == nullptr) {
            break; // stopped, and everything is written
        }

        const unsigned char *data = pending_;
        const std::size_t size = pendingSize_;
        const bool skip = loadRelaxed(&failed_) != 0; // after an error the rest is dropped
        mutex_.unlock();

        Error error;
        bool written = true;

        if (!skip) {
            written = encoder_ != nullptr ? format(data, size, error) : writeOut(data, size, error);
        }

        mutex_.lock();

        if (!written) {
            threadError_ = error;
            storeRelease(&failed_, 1);
        }

        pending_ = nullptr;
        condition_.notifyAll();
    }

    mutex_.unlock();
}

bool FileSink::writeOut(const unsigned char *data, std::size_t size, Error &error) {
    if (hook_.beforeWrite != nullptr && !hook_.beforeWrite(hook_.context, data, size, error)) {
        return false;
    }

    return file_.write(data, size, error);
}

bool FileSink::format(const unsigned char *data, std::size_t size, Error &error) {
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

    if (formatFailed_) {
        error = formatError_;
        return false;
    }

    return true;
}

bool FileSink::formatFrame(const unsigned char *frame) {
    switch (frame[0]) {
    case frames::RECORD: {
        TextRecord record;
        record.record = frames::load<std::int32_t>(frame + frames::RECORD_AT);
        record.eventFlags = frames::load<std::int32_t>(frame + frames::EVENT_FLAGS_AT);
        record.eventTimeSequence = frames::load<std::int64_t>(frame + frames::TIME_SEQUENCE_AT);
        record.symbolSize = static_cast<std::size_t>(frames::load<std::uint64_t>(frame + frames::SYMBOL_SIZE_AT));
        record.symbol = reinterpret_cast<const char *>(frame + frames::RECORD_HEADER);
        const scheme::Record &desc = scheme::RECORDS[record.record];
        const auto fieldCount = static_cast<std::size_t>(desc.fieldCount);
        const unsigned char *const slots = frame + frames::slotsAt(record.symbolSize);
        std::memcpy(values_, slots, fieldCount * frames::SLOT_SIZE);
        record.values = values_;
        record.strings = slots + fieldCount * frames::SLOT_SIZE;
        record.stringOffsets = stringOffsets_;
        record.stringSizes = stringSizes_;
        std::size_t offset = 0;

        for (std::size_t i = 0; i < fieldCount; i++) {
            if (desc.fields[i].serialType == qd::UTF_CHAR_ARRAY) {
                const auto stringSize = static_cast<std::uint64_t>(values_[i]);

                if (stringSize == frames::NULL_STRING) {
                    stringOffsets_[i] = TextRecord::NULL_STRING;
                } else {
                    stringOffsets_[i] = offset;
                    stringSizes_[i] = static_cast<std::size_t>(stringSize);
                    offset += static_cast<std::size_t>(stringSize);
                }
            }
        }

        if (!encoder_->writeRecord(record)) {
            failFormat(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory to format a record of %s", desc.name);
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
    bool closed = true;

    if (loadRelaxed(&failed_) != 0) {
        error = threadError_;
        closed = false;
    }

    Error closeError;

    if (!file_.close(closeError) && closed) {
        error = closeError;
        closed = false;
    }

    freeBuffers();
    active_ = nullptr;
    used_ = 0;
    return closed;
}

} // namespace dxfg::tape
