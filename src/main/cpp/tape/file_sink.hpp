// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_FILE_SINK_HPP
#define DXFG_TAPE_FILE_SINK_HPP

#include "error.hpp"
#include "platform.hpp"

#include <cstddef>
#include <cstdint>

namespace dxfg::tape {

/// The seam of the tests on the file layer: called on the file thread before each write of a buffer. Returning false
/// fails that write with the error it sets (e.g. a full disk); it may also wait (a slow disk).
struct WriteHook {
    void *context = nullptr;
    bool (*beforeWrite)(void *context, const void *data, std::size_t size, Error &error) = nullptr;
};

/// The bytes of a tape on their way to its file: the caller fills one buffer while the file thread writes the other.
/// When both are full the caller waits. An error of the file thread is sticky: failed() tells it at any time, the
/// later bytes are dropped and close() returns it.
class FileSink {
  public:
    /// The size of each of the two buffers by default.
    static constexpr std::size_t DEFAULT_BUFFER_SIZE = std::size_t{1} << 20;

    FileSink() = default;
    FileSink(const FileSink &) = delete;
    FileSink &operator=(const FileSink &) = delete;
    ~FileSink();

    /// Creates the file, allocates the buffers (bufferSize 0 means the default) and starts the file thread.
    bool open(const char *path, std::size_t bufferSize, const WriteHook &hook, Error &error);

    /// Copies the bytes into the buffers, handing each full buffer to the file thread; waits while the file thread
    /// still writes the other buffer. Drops the bytes after an error of the file thread.
    void write(const void *data, std::size_t size);

    /// The end of a batch: hands the filled part of the buffer to the file thread when that thread is idle and either
    /// enough bytes have gathered or some time has passed since the last hand-over. Never waits.
    void endBatch();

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

    void runFileThread();
    void handOver(bool wait);

    File file_;
    WriteHook hook_;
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
    bool stop_ = false;
    // The error of the file thread: written under mutex_ before failed_ is set, read after it is.
    Error threadError_;
    std::int32_t failed_ = 0;
    bool open_ = false;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_FILE_SINK_HPP
