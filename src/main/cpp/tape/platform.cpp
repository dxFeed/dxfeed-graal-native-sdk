// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "platform.hpp"

#include "dxfg_v4_tape.h"

#include <cstdlib>
#include <ctime>

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#else
#    include <cerrno>
#    include <cstring>
#    include <fcntl.h>
#    include <unistd.h>
#endif

namespace dxfg::tape {

#ifdef _WIN32

namespace {

HANDLE toHandle(std::intptr_t handle) {
    return reinterpret_cast<HANDLE>(handle);
}

// The message of a Win32 error as UTF-8, or its number when the system has no text for it.
void setSystemError(Error &error, const char *what, const char *path, DWORD code) {
    wchar_t *text = nullptr;
    const DWORD length =
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, code, 0, reinterpret_cast<wchar_t *>(&text), 0, nullptr);
    char utf8[256] = {};

    if (length > 0 && text != nullptr) {
        int end = WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length), utf8, sizeof(utf8) - 1, nullptr,
                                      nullptr);

        // FormatMessage ends the text with a period and a line break.
        while (end > 0 && (utf8[end - 1] == '\n' || utf8[end - 1] == '\r' || utf8[end - 1] == '.')) {
            end--;
        }

        utf8[end < 0 ? 0 : end] = '\0';
    }

    if (text != nullptr) {
        LocalFree(text);
    }

    if (utf8[0] != '\0') {
        error.set(DXFG_V4_TAPE_ERROR_IO, "%s %s: %s (error %lu)", what, path, utf8, static_cast<unsigned long>(code));
    } else {
        error.set(DXFG_V4_TAPE_ERROR_IO, "%s %s: error %lu", what, path, static_cast<unsigned long>(code));
    }
}

} // namespace

File::~File() {
    if (isOpen()) {
        CloseHandle(toHandle(handle_));
    }
}

bool File::create(const char *path, Error &error) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);

    if (length <= 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The file name is not valid UTF-8: %s", path);
        return false;
    }

    auto *widePath = static_cast<wchar_t *>(std::malloc(sizeof(wchar_t) * static_cast<std::size_t>(length)));

    if (widePath == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the file name %s", path);
        return false;
    }

    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, widePath, length);
    const HANDLE handle = CreateFileW(widePath, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    const DWORD code = GetLastError();
    std::free(widePath);

    if (handle == INVALID_HANDLE_VALUE) {
        setSystemError(error, "Cannot create the file", path, code);
        return false;
    }

    handle_ = reinterpret_cast<std::intptr_t>(handle);
    return true;
}

bool File::write(const void *data, std::size_t size, Error &error) {
    const auto *bytes = static_cast<const unsigned char *>(data);

    while (size > 0) {
        const DWORD chunk = size > 0x40000000 ? 0x40000000 : static_cast<DWORD>(size);
        DWORD written = 0;

        if (!WriteFile(toHandle(handle_), bytes, chunk, &written, nullptr)) {
            setSystemError(error, "Cannot write", "the file", GetLastError());
            return false;
        }

        bytes += written;
        size -= written;
    }

    return true;
}

bool File::close(Error &error) {
    if (!isOpen()) {
        return true;
    }

    const HANDLE handle = toHandle(handle_);
    handle_ = INVALID;

    if (!CloseHandle(handle)) {
        setSystemError(error, "Cannot close", "the file", GetLastError());
        return false;
    }

    return true;
}

static_assert(sizeof(SRWLOCK) == sizeof(void *), "SRWLOCK is one pointer");
static_assert(sizeof(CONDITION_VARIABLE) == sizeof(void *), "CONDITION_VARIABLE is one pointer");

Mutex::~Mutex() = default; // an SRWLOCK needs no cleanup

void Mutex::lock() {
    AcquireSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&lock_));
}

void Mutex::unlock() {
    ReleaseSRWLockExclusive(reinterpret_cast<PSRWLOCK>(&lock_));
}

Condition::Condition() = default;

Condition::~Condition() = default; // a CONDITION_VARIABLE needs no cleanup

void Condition::wait(Mutex &mutex) {
    SleepConditionVariableSRW(reinterpret_cast<PCONDITION_VARIABLE>(&condition_),
                              reinterpret_cast<PSRWLOCK>(&mutex.lock_), INFINITE, 0);
}

void Condition::waitFor(Mutex &mutex, std::int64_t millis) {
    // The timeout is relative, by the interrupt time of the system, which its clock does not move; below INFINITE.
    const std::int64_t bounded = millis < 0 ? 0 : millis > 0x7FFFFFFF ? 0x7FFFFFFF : millis;
    SleepConditionVariableSRW(reinterpret_cast<PCONDITION_VARIABLE>(&condition_),
                              reinterpret_cast<PSRWLOCK>(&mutex.lock_), static_cast<DWORD>(bounded), 0);
}

void Condition::notifyAll() {
    WakeAllConditionVariable(reinterpret_cast<PCONDITION_VARIABLE>(&condition_));
}

unsigned long __stdcall Thread::run(void *self) {
    auto *thread = static_cast<Thread *>(self);
    thread->function_(thread->argument_);
    return 0;
}

bool Thread::start(Function function, void *argument, Error &error) {
    function_ = function;
    argument_ = argument;
    const HANDLE handle = CreateThread(nullptr, 0, &Thread::run, this, 0, nullptr);

    if (handle == nullptr) {
        setSystemError(error, "Cannot start", "the file thread", GetLastError());
        return false;
    }

    handle_ = handle;
    started_ = true;
    return true;
}

void Thread::join() {
    if (!started_) {
        return;
    }

    WaitForSingleObject(static_cast<HANDLE>(handle_), INFINITE);
    CloseHandle(static_cast<HANDLE>(handle_));
    handle_ = nullptr;
    started_ = false;
}

std::int64_t wallClockMillis() {
    FILETIME time;
    GetSystemTimePreciseAsFileTime(&time);
    const auto ticks = static_cast<std::int64_t>(static_cast<std::uint64_t>(time.dwHighDateTime) << 32 |
                                                 time.dwLowDateTime);
    // FILETIME counts 100 ns from 1601-01-01; the epoch is 11644473600 seconds later.
    return (ticks - 116444736000000000LL) / 10000;
}

std::int64_t monotonicMillis() {
    return static_cast<std::int64_t>(GetTickCount64());
}

#ifdef DXFG_TAPE_PROBE
std::int64_t monotonicNanos() {
    LARGE_INTEGER counter;
    LARGE_INTEGER frequency;
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    const std::int64_t f = frequency.QuadPart;
    return counter.QuadPart / f * 1000000000 + counter.QuadPart % f * 1000000000 / f;
}
#endif

#else

namespace {

// strerror_r is the XSI one (int) or the GNU one (char *), depending on the C library.
[[maybe_unused]] const char *errorText(int result, const char *buffer) {
    return result == 0 ? buffer : "unknown error";
}

[[maybe_unused]] const char *errorText(const char *result, const char *) {
    return result;
}

void setSystemError(Error &error, const char *what, const char *path, int code) {
    char buffer[256] = {};
    error.set(DXFG_V4_TAPE_ERROR_IO, "%s %s: %s (errno %d)", what, path,
              errorText(strerror_r(code, buffer, sizeof(buffer)), buffer), code);
}

} // namespace

File::~File() {
    if (isOpen()) {
        ::close(static_cast<int>(handle_));
    }
}

bool File::create(const char *path, Error &error) {
    int fd;

    do {
        fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    } while (fd < 0 && errno == EINTR);

    if (fd < 0) {
        setSystemError(error, "Cannot create the file", path, errno);
        return false;
    }

    handle_ = fd;
    return true;
}

bool File::write(const void *data, std::size_t size, Error &error) {
    const auto *bytes = static_cast<const unsigned char *>(data);

    while (size > 0) {
        const ssize_t written = ::write(static_cast<int>(handle_), bytes, size);

        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }

            setSystemError(error, "Cannot write", "the file", errno);
            return false;
        }

        bytes += written;
        size -= static_cast<std::size_t>(written);
    }

    return true;
}

bool File::close(Error &error) {
    if (!isOpen()) {
        return true;
    }

    const int fd = static_cast<int>(handle_);
    handle_ = INVALID;

    // The descriptor is released even when close fails (Linux, macOS): it is not retried.
    if (::close(fd) != 0 && errno != EINTR) {
        setSystemError(error, "Cannot close", "the file", errno);
        return false;
    }

    return true;
}

Mutex::~Mutex() {
    pthread_mutex_destroy(&mutex_);
}

void Mutex::lock() {
    pthread_mutex_lock(&mutex_);
}

void Mutex::unlock() {
    pthread_mutex_unlock(&mutex_);
}

#ifdef __APPLE__
Condition::Condition() = default;
#else
Condition::Condition() {
    // CLOCK_MONOTONIC for pthread_cond_timedwait: the clock of the system does not move the deadline.
    pthread_condattr_t attributes;
    pthread_condattr_init(&attributes);
    pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
    pthread_cond_init(&condition_, &attributes);
    pthread_condattr_destroy(&attributes);
}
#endif

Condition::~Condition() {
    pthread_cond_destroy(&condition_);
}

void Condition::wait(Mutex &mutex) {
    pthread_cond_wait(&condition_, &mutex.mutex_);
}

void Condition::waitFor(Mutex &mutex, std::int64_t millis) {
    const std::int64_t bounded = millis < 0 ? 0 : millis > 0x7FFFFFFF ? 0x7FFFFFFF : millis;
    timespec time{};
#ifdef __APPLE__
    time.tv_sec = static_cast<time_t>(bounded / 1000);
    time.tv_nsec = static_cast<long>(bounded % 1000 * 1000000);
    pthread_cond_timedwait_relative_np(&condition_, &mutex.mutex_, &time);
#else
    clock_gettime(CLOCK_MONOTONIC, &time);
    time.tv_sec += static_cast<time_t>(bounded / 1000);
    time.tv_nsec += static_cast<long>(bounded % 1000 * 1000000);

    if (time.tv_nsec >= 1000000000) {
        time.tv_sec++;
        time.tv_nsec -= 1000000000;
    }

    pthread_cond_timedwait(&condition_, &mutex.mutex_, &time);
#endif
}

void Condition::notifyAll() {
    pthread_cond_broadcast(&condition_);
}

void *Thread::run(void *self) {
    auto *thread = static_cast<Thread *>(self);
    thread->function_(thread->argument_);
    return nullptr;
}

bool Thread::start(Function function, void *argument, Error &error) {
    function_ = function;
    argument_ = argument;
    const int result = pthread_create(&thread_, nullptr, &Thread::run, this);

    if (result != 0) {
        setSystemError(error, "Cannot start", "the file thread", result);
        return false;
    }

    started_ = true;
    return true;
}

void Thread::join() {
    if (!started_) {
        return;
    }

    pthread_join(thread_, nullptr);
    started_ = false;
}

std::int64_t wallClockMillis() {
    timespec time{};
    clock_gettime(CLOCK_REALTIME, &time);
    return static_cast<std::int64_t>(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
}

std::int64_t monotonicMillis() {
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return static_cast<std::int64_t>(time.tv_sec) * 1000 + time.tv_nsec / 1000000;
}

#ifdef DXFG_TAPE_PROBE
std::int64_t monotonicNanos() {
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return static_cast<std::int64_t>(time.tv_sec) * 1000000000 + time.tv_nsec;
}
#endif

#endif

namespace {

// The number of days from 1970-01-01 to a date of the proleptic Gregorian calendar.
std::int64_t daysFromCivil(std::int64_t year, std::int64_t month, std::int64_t day) {
    year -= month <= 2 ? 1 : 0;
    const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
    const std::int64_t yearOfEra = year - era * 400;
    const std::int64_t dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const std::int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
    return era * 146097 + dayOfEra - 719468;
}

} // namespace

void loadTimeZone() {
#ifdef _WIN32
    _tzset();
#else
    tzset();
#endif
}

bool localOffsetSeconds(std::int64_t utcSeconds, std::int32_t &offset) {
    const auto time = static_cast<std::time_t>(utcSeconds);

    if (static_cast<std::int64_t>(time) != utcSeconds) {
        return false;
    }

    std::tm local{};

#ifdef _WIN32
    if (localtime_s(&local, &time) != 0) {
        return false;
    }
#else
    if (localtime_r(&time, &local) == nullptr) {
        return false;
    }
#endif

    const std::int64_t seconds = daysFromCivil(local.tm_year + std::int64_t{1900}, local.tm_mon + 1, local.tm_mday) *
                                     86400 +
                                 local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
    offset = static_cast<std::int32_t>(seconds - utcSeconds);
    return true;
}

} // namespace dxfg::tape
