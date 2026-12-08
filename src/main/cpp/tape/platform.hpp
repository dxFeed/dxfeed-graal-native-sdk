// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_PLATFORM_HPP
#define DXFG_TAPE_PLATFORM_HPP

#include "error.hpp"

#include <cstddef>
#include <cstdint>

#ifdef _WIN32
#    include <intrin.h>
#else
#    include <pthread.h>
#endif

/// The parts of the writer over the API of the system (Win32 or POSIX): the file, the file thread, its lock and its
/// condition variable, the clocks, the local time zone and the atomic flag. The writer uses no part of the C++ runtime library (on Windows
/// nothing of msvcp, see BuildTapeWriter.java), so they live here instead of std::thread, std::mutex and std::chrono.
namespace dxfg::tape {

/// The file of a tape.
class File {
  public:
    File() = default;
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File();

    /// Creates the file or truncates an existing one; the path is UTF-8 (a wide path on Windows).
    bool create(const char *path, Error &error);

    /// Writes all the bytes, retrying short writes and interrupted calls.
    bool write(const void *data, std::size_t size, Error &error);

    /// Closes the file; a closed file stays closed.
    bool close(Error &error);

    bool isOpen() const {
        return handle_ != INVALID;
    }

  private:
    static constexpr std::intptr_t INVALID = -1;

    std::intptr_t handle_ = INVALID;
};

class Condition;

/// A lock that is not recursive.
class Mutex {
  public:
    Mutex() = default;
    Mutex(const Mutex &) = delete;
    Mutex &operator=(const Mutex &) = delete;
    ~Mutex();

    void lock();
    void unlock();

  private:
    friend class Condition;

#ifdef _WIN32
    // An SRWLOCK: one pointer, zero when unlocked (SRWLOCK_INIT).
    void *lock_ = nullptr;
#else
    pthread_mutex_t mutex_ = PTHREAD_MUTEX_INITIALIZER;
#endif
};

/// Locks a mutex for a scope.
class Lock {
  public:
    explicit Lock(Mutex &mutex) : mutex_(mutex) {
        mutex_.lock();
    }

    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;

    ~Lock() {
        mutex_.unlock();
    }

  private:
    Mutex &mutex_;
};

/// A condition variable for a Mutex.
class Condition {
  public:
    Condition();
    Condition(const Condition &) = delete;
    Condition &operator=(const Condition &) = delete;
    ~Condition();

    /// Waits until notified (or a spurious wake-up): the caller holds the mutex and checks its condition in a loop.
    void wait(Mutex &mutex);

    /// The same, for at most about that many milliseconds by a clock that only goes forward (monotonicMillis()).
    void waitFor(Mutex &mutex, std::int64_t millis);

    void notifyAll();

  private:
#ifdef _WIN32
    // A CONDITION_VARIABLE: one pointer, zero initially (CONDITION_VARIABLE_INIT).
    void *condition_ = nullptr;
#elif defined(__APPLE__)
    // Waits by a relative time (pthread_cond_timedwait_relative_np), which the clock of the system does not move.
    pthread_cond_t condition_ = PTHREAD_COND_INITIALIZER;
#else
    // Initialized by the constructor to wait by CLOCK_MONOTONIC.
    pthread_cond_t condition_{};
#endif
};

/// A thread of the system that runs a function.
class Thread {
  public:
    using Function = void (*)(void *argument);

    Thread() = default;
    Thread(const Thread &) = delete;
    Thread &operator=(const Thread &) = delete;

    /// Starts the thread; false with the error when the system cannot start it.
    bool start(Function function, void *argument, Error &error);

    /// Waits for the end of a started thread; does nothing for a thread that is not started or already joined.
    void join();

    bool isStarted() const {
        return started_;
    }

  private:
    Function function_ = nullptr;
    void *argument_ = nullptr;
    bool started_ = false;
#ifdef _WIN32
    void *handle_ = nullptr;
#else
    pthread_t thread_{};
#endif

#ifdef _WIN32
    static unsigned long __stdcall run(void *self);
#else
    static void *run(void *self);
#endif
};

/// The time of the system in milliseconds since the epoch (System.currentTimeMillis()).
std::int64_t wallClockMillis();

/// A clock that only goes forward, in milliseconds from an unspecified start.
std::int64_t monotonicMillis();

#ifdef DXFG_TAPE_PROBE
/// The probe build only (file_sink.cpp): a clock that only goes forward, in nanoseconds.
std::int64_t monotonicNanos();
#endif

/// Reads the local time zone of the C runtime anew (tzset: the variable TZ, else the zone of the system).
void loadTimeZone();

/// The offset of the local time zone of the C runtime from UTC at a time in seconds since the epoch, in seconds (the
/// local time is the UTC time plus the offset); false when the C runtime cannot convert the time (on Windows a time
/// before 1970 or after the year 3000).
bool localOffsetSeconds(std::int64_t utcSeconds, std::int32_t &offset);

/// A flag read without a lock: set by one thread under its mutex, read by another thread at any time.
inline std::int32_t loadRelaxed(const std::int32_t *value) {
#ifdef _MSC_VER
    return __iso_volatile_load32(reinterpret_cast<const volatile int *>(value));
#else
    return __atomic_load_n(value, __ATOMIC_RELAXED);
#endif
}

inline void storeRelease(std::int32_t *value, std::int32_t newValue) {
#ifdef _MSC_VER
    _InterlockedExchange(reinterpret_cast<volatile long *>(value), newValue);
#else
    __atomic_store_n(value, newValue, __ATOMIC_RELEASE);
#endif
}

} // namespace dxfg::tape

#endif // DXFG_TAPE_PLATFORM_HPP
