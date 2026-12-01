// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "file_sink.hpp"

#include "dxfg_v4_tape.h"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

// endBatch() hands a buffer over once this many bytes have gathered in it...
constexpr std::size_t FLUSH_SIZE = std::size_t{64} << 10;
// ...or once this many milliseconds have passed since the last hand-over.
constexpr std::int64_t FLUSH_INTERVAL_MILLIS = 100;

} // namespace

FileSink::~FileSink() {
    Error ignored;
    close(ignored);
}

bool FileSink::open(const char *path, std::size_t bufferSize, const WriteHook &hook, Error &error) {
    bufferSize_ = bufferSize != 0 ? bufferSize : DEFAULT_BUFFER_SIZE;
    flushSize_ = bufferSize_ < FLUSH_SIZE ? bufferSize_ : FLUSH_SIZE;
    hook_ = hook;

    if (!file_.create(path, error)) {
        return false;
    }

    buffers_[0] = static_cast<unsigned char *>(std::malloc(bufferSize_));
    buffers_[1] = static_cast<unsigned char *>(std::malloc(bufferSize_));

    if (buffers_[0] == nullptr || buffers_[1] == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the buffers of the file (2 x %zu bytes)",
                  bufferSize_);
    } else if (thread_.start(&FileSink::run, this, error)) {
        active_ = buffers_[0];
        used_ = 0;
        lastHandOver_ = monotonicMillis();
        open_ = true;
        return true;
    }

    std::free(buffers_[0]);
    std::free(buffers_[1]);
    buffers_[0] = nullptr;
    buffers_[1] = nullptr;
    Error ignored;
    file_.close(ignored);
    return false;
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
            if (hook_.beforeWrite != nullptr) {
                written = hook_.beforeWrite(hook_.context, data, size, error);
            }

            written = written && file_.write(data, size, error);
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

    std::free(buffers_[0]);
    std::free(buffers_[1]);
    buffers_[0] = nullptr;
    buffers_[1] = nullptr;
    active_ = nullptr;
    used_ = 0;
    return closed;
}

} // namespace dxfg::tape
