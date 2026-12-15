// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "net_socket.hpp"

#include "dxfg_v4_tape.h"
#include "platform.hpp"

// The socket headers come first: winsock2.h must precede windows.h.
#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <winsock2.h>
#    include <ws2tcpip.h>
#    include <windows.h>
#elif !defined(DXFG_TAPE_NO_NETWORK)
#    include <arpa/inet.h>
#    include <fcntl.h>
#    include <netdb.h>
#    include <netinet/in.h>
#    include <netinet/tcp.h>
#    include <poll.h>
#    include <pthread.h>
#    include <sys/socket.h>
#    include <sys/types.h>
#    include <unistd.h>
#endif

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_MSC_VER)
// The library of Winsock, so that every link of the writer finds it.
#    pragma comment(lib, "ws2_32.lib")
#endif

namespace dxfg::tape {

namespace {

#ifdef DXFG_TAPE_NO_NETWORK

bool unsupported(Error &error) {
    error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Network parts are not supported on iOS");
    return false;
}

#else

// How long a wait of a blocked call lasts at most before it looks at the flag of shutdown() again: the system wakes a
// call at once on a connection, but not always on a listener.
constexpr std::int64_t WAIT_SLICE_MILLIS = 100;
constexpr std::int64_t NO_DEADLINE = INT64_MAX;
// The largest number of bytes of one call of send or recv. Winsock takes an int, and it accepts a whole big buffer of a
// non-blocking send at once when nothing is queued, which would make a stalled peer invisible to the time limit.
constexpr std::size_t MAX_CHUNK = 256u * 1024;

std::int64_t deadlineAfter(std::int32_t timeoutMillis) {
    return timeoutMillis < 0 ? NO_DEADLINE : monotonicMillis() + timeoutMillis;
}

#    ifdef _WIN32

using Native = SOCKET;
constexpr Native NO_SOCKET = INVALID_SOCKET;
using Length = int;

int lastError() {
    return WSAGetLastError();
}

bool isWouldBlock(int code) {
    return code == WSAEWOULDBLOCK;
}

// An interrupted call is made again.
bool isInterrupted(int code) {
    return code == WSAEINTR;
}

// A connection that went away before accept() took it: accept() goes on with the next one.
bool isAcceptRetryable(int code) {
    return code == WSAEINTR || code == WSAECONNRESET || code == WSAECONNABORTED;
}

// The system has no descriptors or buffers for the new connection now; it stays queued.
bool isAcceptResourceShortage(int code) {
    return code == WSAEMFILE || code == WSAENOBUFS;
}

bool isConnectPending(int code) {
    return code == WSAEWOULDBLOCK || code == WSAEINPROGRESS || code == WSAEINTR;
}

void closeNative(Native socket) {
    closesocket(socket);
}

// WSAStartup runs once for the process, from the first call that needs it; nothing calls WSACleanup, because a
// destructor of the library may run after the other users of Winsock are done, and the system frees it at the exit. The
// state is 0 before, 1 while a thread runs WSAStartup, 2 after (a plain flag with interlocked steps, so that no static
// constructor or destructor is involved).
volatile long startupState = 0;
int startupCode = 0;

void describe(int code, char *buffer, std::size_t size);

bool startup(Error &error) {
    if (_InterlockedCompareExchange(&startupState, 1, 0) == 0) {
        WSADATA data;
        startupCode = WSAStartup(MAKEWORD(2, 2), &data);
        _InterlockedExchange(&startupState, 2);
    } else {
        while (_InterlockedCompareExchange(&startupState, 2, 2) != 2) {
            Sleep(1);
        }
    }

    if (startupCode != 0) {
        char reason[256];
        describe(startupCode, reason, sizeof(reason));
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot start Winsock: %s (%d)", reason, startupCode);
        return false;
    }

    return true;
}

// The text of a Winsock error, in English where the system has it, else in the language of the system.
void describe(int code, char *buffer, std::size_t size) {
    buffer[0] = '\0';
    DWORD length = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                  static_cast<DWORD>(code), MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), buffer,
                                  static_cast<DWORD>(size), nullptr);

    if (length == 0) {
        length = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                static_cast<DWORD>(code), 0, buffer, static_cast<DWORD>(size), nullptr);
    }

    while (length > 0 && (buffer[length - 1] == '\r' || buffer[length - 1] == '\n' || buffer[length - 1] == ' ' ||
                          buffer[length - 1] == '.')) {
        buffer[--length] = '\0';
    }

    if (length == 0) {
        std::snprintf(buffer, size, "error %d", code);
    }
}

std::ptrdiff_t sendSome(Native socket, const char *data, std::size_t size) {
    return ::send(socket, data, static_cast<int>(size), 0);
}

std::ptrdiff_t receiveSome(Native socket, char *data, std::size_t size) {
    return ::recv(socket, data, static_cast<int>(size), 0);
}

bool makeNonBlocking(Native socket) {
    u_long enabled = 1;
    return ioctlsocket(socket, FIONBIO, &enabled) == 0;
}

void shutdownBoth(Native socket) {
    ::shutdown(socket, SD_BOTH);
}

void pauseMillis(std::int64_t millis) {
    Sleep(static_cast<DWORD>(millis));
}

// 0 when the socket is ready (or has an error: the call that follows reports it), -1 on a time out, else the error.
int waitSlice(Native socket, bool forWrite, std::int64_t millis) {
    fd_set readSet;
    fd_set writeSet;
    fd_set errorSet;
    FD_ZERO(&readSet);
    FD_ZERO(&writeSet);
    FD_ZERO(&errorSet);
    FD_SET(socket, forWrite ? &writeSet : &readSet);
    FD_SET(socket, &errorSet);
    timeval timeout;
    timeout.tv_sec = static_cast<long>(millis / 1000);
    timeout.tv_usec = static_cast<long>(millis % 1000 * 1000);
    const int count = select(0, &readSet, &writeSet, &errorSet, &timeout);

    if (count > 0) {
        return 0;
    }

    return count == 0 ? -1 : WSAGetLastError();
}

#    else

using Native = int;
constexpr Native NO_SOCKET = -1;
using Length = socklen_t;

int lastError() {
    return errno;
}

bool isWouldBlock(int code) {
    return code == EAGAIN || code == EWOULDBLOCK;
}

bool isInterrupted(int code) {
    return code == EINTR;
}

// A connection that went away before accept() took it, or a network error of the new connection that Linux passes
// through accept() (accept(2): the errors of the network protocols, to be treated like EAGAIN or ECONNABORTED).
bool isAcceptRetryable(int code) {
    switch (code) {
    case EINTR:
    case ECONNABORTED:
    case ENETDOWN:
    case EPROTO:
    case ENOPROTOOPT:
    case EHOSTDOWN:
#        ifdef ENONET
    case ENONET:
#        endif
    case EHOSTUNREACH:
    case EOPNOTSUPP:
    case ENETUNREACH:
        return true;
    default:
        return false;
    }
}

// The system has no descriptors, memory or buffers for the new connection now; Linux keeps it queued, macOS drops it.
bool isAcceptResourceShortage(int code) {
    return code == EMFILE || code == ENFILE || code == ENOBUFS || code == ENOMEM;
}

bool isConnectPending(int code) {
    return code == EINPROGRESS || code == EINTR;
}

void closeNative(Native socket) {
    ::close(socket);
}

bool startup(Error &) {
    return true;
}

// strerror_r is the GNU one (returns the text) or the POSIX one (returns a status), by the library of the system.
[[maybe_unused]] inline const char *reasonText(int status, const char *buffer) {
    return status == 0 ? buffer : "unknown error";
}

[[maybe_unused]] inline const char *reasonText(const char *text, const char *) {
    return text;
}

void describe(int code, char *buffer, std::size_t size) {
    buffer[0] = '\0';
    const char *text = reasonText(strerror_r(code, buffer, size), buffer);
    std::snprintf(buffer, size, "%s", text);
}

std::ptrdiff_t sendSome(Native socket, const char *data, std::size_t size) {
    int flags = 0;
#        ifdef MSG_NOSIGNAL
    // A write to a closed peer is an error, not a SIGPIPE of the host process.
    flags = MSG_NOSIGNAL;
#        endif
    return ::send(socket, data, size, flags);
}

std::ptrdiff_t receiveSome(Native socket, char *data, std::size_t size) {
    return ::recv(socket, data, size, 0);
}

bool makeNonBlocking(Native socket) {
    const int flags = fcntl(socket, F_GETFL, 0);
    return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}

void shutdownBoth(Native socket) {
    ::shutdown(socket, SHUT_RDWR);
}

// poll() with no descriptor is a sleep; a signal ends it early, which the callers take as a wake-up like any other.
void pauseMillis(std::int64_t millis) {
    poll(nullptr, 0, static_cast<int>(millis));
}

int waitSlice(Native socket, bool forWrite, std::int64_t millis) {
    pollfd entry;
    entry.fd = socket;
    entry.events = forWrite ? POLLOUT : POLLIN;
    entry.revents = 0;
    const int count = poll(&entry, 1, static_cast<int>(millis));

    if (count > 0) {
        return 0;
    }

    if (count == 0) {
        return -1;
    }

    // An interrupted wait is a wait that ended without a result: the caller loops.
    return errno == EINTR ? -1 : errno;
}

#    endif

Native native(std::intptr_t handle) {
    return static_cast<Native>(handle);
}

// Makes a new socket usable: non-blocking, not inherited by a child process, with no SIGPIPE where the system sets it
// per socket.
bool prepare(Native socket) {
    if (!makeNonBlocking(socket)) {
        return false;
    }

#    ifdef _WIN32
    SetHandleInformation(reinterpret_cast<HANDLE>(socket), HANDLE_FLAG_INHERIT, 0);
#    else
    fcntl(socket, F_SETFD, FD_CLOEXEC);
#        ifdef SO_NOSIGPIPE
    const int enabled = 1;
    setsockopt(socket, SOL_SOCKET, SO_NOSIGPIPE, reinterpret_cast<const char *>(&enabled), sizeof(enabled));
#        endif
#    endif
    return true;
}

void setNoDelay(Native socket) {
    const int enabled = 1;
    setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&enabled), sizeof(enabled));
}

// One address that listen() may bind to.
struct Candidate {
    int family = 0;
    int protocol = 0;
    sockaddr_storage address{};
    Length length = 0;
    // An IPv6 socket that takes IPv4 clients too.
    bool dualStack = false;
};

#    ifndef _WIN32
// The port of the address of a candidate, 0 when the system is to pick it.
int portOf(const Candidate &candidate) {
    if (candidate.address.ss_family == AF_INET6) {
        return ntohs(reinterpret_cast<const sockaddr_in6 *>(&candidate.address)->sin6_port);
    }

    return ntohs(reinterpret_cast<const sockaddr_in *>(&candidate.address)->sin_port);
}
#    endif

// Creates a listening socket for a candidate; NO_SOCKET with the system error otherwise.
Native listenOn(const Candidate &candidate, int &code) {
    const Native socket = ::socket(candidate.family, SOCK_STREAM, candidate.protocol);

    if (socket == NO_SOCKET) {
        code = lastError();
        return NO_SOCKET;
    }

    bool done = prepare(socket);
    int failure = done ? 0 : lastError();

    if (done && candidate.dualStack) {
        const int off = 0;
        done = setsockopt(socket, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char *>(&off), sizeof(off)) == 0;
        failure = done ? 0 : lastError();
    }

    if (done) {
        const int on = 1;
#    ifdef _WIN32
        // No other socket may bind the port, which Windows allows by default (SO_REUSEADDR there means the opposite of
        // what it means elsewhere, so it is not set).
        setsockopt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&on), sizeof(on));
#    else
        // A restart of a listener on its port does not wait for the connections of the old one in TIME_WAIT. A port
        // that the system picks (port 0) needs no such wait, and there the option would do harm: with it, macOS checks
        // a picked port only against the sockets of the same address, so a wildcard listener may get a port that
        // another socket holds on 127.0.0.1, and the clients of 127.0.0.1 then reach that socket instead.
        if (portOf(candidate) != 0) {
            setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
        }
#    endif
    }

    if (done) {
        done = ::bind(socket, reinterpret_cast<const sockaddr *>(&candidate.address), candidate.length) == 0;
        failure = done ? 0 : lastError();
    }

    if (done) {
        done = ::listen(socket, 128) == 0;
        failure = done ? 0 : lastError();
    }

    if (!done) {
        code = failure;
        closeNative(socket);
        return NO_SOCKET;
    }

    return socket;
}

#endif // DXFG_TAPE_NO_NETWORK

bool isDigit(char symbol) {
    return symbol >= '0' && symbol <= '9';
}

} // namespace

bool NetAddress::parse(const char *address, bool forConnect, NetAddress &result, Error &error) {
    result.host[0] = '\0';
    result.port = 0;

    if (address == nullptr) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address must not be NULL");
        return false;
    }

    const char *form = forConnect ? "host:port" : "host:port or :port";
    const char *hostStart = address;
    std::size_t hostLength = 0;
    const char *portStart = nullptr;

    if (*address == '[') {
        // An IPv6 address in square brackets, followed by the port.
        const char *close = std::strchr(address, ']');

        if (close == nullptr || close[1] != ':') {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address \"%.100s\" is not of the form [IPv6 address]:port",
                      address);
            return false;
        }

        hostStart = address + 1;
        hostLength = static_cast<std::size_t>(close - hostStart);
        portStart = close + 2;

        if (hostLength == 0 || std::memchr(hostStart, ':', hostLength) == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address \"%.100s\" has no IPv6 address in brackets",
                      address);
            return false;
        }
    } else {
        const char *colon = std::strrchr(address, ':');

        if (colon == nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address \"%.100s\" has no port: use %s", address, form);
            return false;
        }

        hostLength = static_cast<std::size_t>(colon - address);
        portStart = colon + 1;

        if (std::memchr(address, ':', hostLength) != nullptr) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "The address \"%.100s\" has more than one colon: put an IPv6 address in square brackets", address);
            return false;
        }
    }

    if (forConnect && hostLength == 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address \"%.100s\" has no host: use %s", address, form);
        return false;
    }

    if (hostLength >= static_cast<std::size_t>(HOST_SIZE)) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The host of the address \"%.100s\" is longer than %d bytes",
                  address, HOST_SIZE - 1);
        return false;
    }

    if (*portStart == '\0') {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address \"%.100s\" has no port after the colon", address);
        return false;
    }

    std::int32_t port = 0;

    for (const char *symbol = portStart; *symbol != '\0'; ++symbol) {
        if (!isDigit(*symbol) || port > 65535) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The port of the address \"%.100s\" is not a number from %d to 65535",
                      address, forConnect ? 1 : 0);
            return false;
        }

        port = port * 10 + (*symbol - '0');
    }

    if (port > 65535 || (forConnect && port == 0)) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The port of the address \"%.100s\" is not a number from %d to 65535",
                  address, forConnect ? 1 : 0);
        return false;
    }

    std::memcpy(result.host, hostStart, hostLength);
    result.host[hostLength] = '\0';
    result.port = port;
    return true;
}

#ifdef DXFG_TAPE_NO_NETWORK

NetSocket::~NetSocket() = default;

bool NetSocket::connect(const char *, std::int32_t, Error &error) {
    return unsupported(error);
}

bool NetSocket::listen(const char *, Error &error) {
    return unsupported(error);
}

NetResult NetSocket::accept(NetSocket &, std::int32_t, Error &error) {
    unsupported(error);
    return NetResult::FAILED;
}

NetResult NetSocket::send(const void *, std::size_t, std::int32_t, Error &error) {
    unsupported(error);
    return NetResult::FAILED;
}

NetResult NetSocket::receive(void *, std::size_t, std::size_t &received, std::int32_t, Error &error) {
    received = 0;
    unsupported(error);
    return NetResult::FAILED;
}

void NetSocket::shutdown() {}

void NetSocket::releaseHandle() {}

bool NetSocket::isOpen() const {
    return false;
}

void NetSocket::close() {}

#else

namespace {

// The handle is written by connect() and listen() and read by shutdown() of another thread, so it goes through these.
std::intptr_t loadHandle(const std::intptr_t *handle) {
#    ifdef _MSC_VER
    return reinterpret_cast<std::intptr_t>(_InterlockedCompareExchangePointer(
        reinterpret_cast<void *volatile *>(const_cast<std::intptr_t *>(handle)), nullptr, nullptr));
#    else
    return __atomic_load_n(handle, __ATOMIC_ACQUIRE);
#    endif
}

void fullFence() {
#    ifdef _MSC_VER
    volatile long ignored = 0;
    _InterlockedExchange(&ignored, 1);
#    else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#    endif
}

void publishHandle(std::intptr_t *handle, std::intptr_t value) {
#    ifdef _MSC_VER
    _InterlockedExchangePointer(reinterpret_cast<void *volatile *>(handle), reinterpret_cast<void *>(value));
#    else
    __atomic_store_n(handle, value, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#    endif
}

} // namespace

namespace net_detail {

std::int64_t connectSliceMillis(std::int64_t remainingMillis, std::int32_t addressesLeft) {
    if (remainingMillis <= 0) {
        return 0;
    }

    if (addressesLeft <= 1) {
        return remainingMillis;
    }

    const std::int64_t share = remainingMillis / addressesLeft;

    if (share >= MIN_CONNECT_SLICE_MILLIS) {
        return share;
    }

    return MIN_CONNECT_SLICE_MILLIS < remainingMillis ? MIN_CONNECT_SLICE_MILLIS : remainingMillis;
}

AcceptFailure classifyAcceptError(std::int32_t code) {
    if (isAcceptRetryable(code)) {
        return AcceptFailure::RETRY;
    }

    return isAcceptResourceShortage(code) ? AcceptFailure::WAIT : AcceptFailure::BROKEN;
}

namespace {
std::int32_t lookupDelayMillis = 0;
} // namespace

void setLookupDelayMillis(std::int32_t millis) {
    lookupDelayMillis = millis;
}

} // namespace net_detail

NetSocket::~NetSocket() {
    close();
}

bool NetSocket::isOpen() const {
    return loadHandle(&handle_) != INVALID;
}

bool NetSocket::isShutDown() const {
    return loadRelaxed(&shutDown_) != 0;
}

// Waits until the socket can be read (or written) or has an error, the deadline passes, or shutdown() is called. The
// wait goes in slices that look at the flag of shutdown() in between, which covers the sockets that the system does not
// wake by itself.
NetSocket::Wait NetSocket::waitFor(bool forWrite, std::int64_t deadline, Error &error) {
    for (;;) {
        if (isShutDown()) {
            return Wait::SHUT;
        }

        std::int64_t slice = WAIT_SLICE_MILLIS;

        if (deadline != NO_DEADLINE) {
            const std::int64_t remaining = deadline - monotonicMillis();

            if (remaining <= 0) {
                return Wait::TIMEOUT;
            }

            if (remaining < slice) {
                slice = remaining;
            }
        }

        const int status = waitSlice(native(handle_), forWrite, slice);

        if (status == 0) {
            return Wait::READY;
        }

        if (status > 0) {
            char reason[256];
            describe(status, reason, sizeof(reason));
            error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot wait for the socket: %s (%d)", reason, status);
            return Wait::FAILED;
        }
    }
}

namespace {

// A lookup of a name that the caller may give up: getaddrinfo() has no time limit and nothing interrupts it, so a name
// that is not an address is resolved by a thread of its own, which the caller leaves when its time is up or its socket
// is shut down. The caller and the thread share the block; the one that is done last frees it with what it still holds.
struct Lookup {
    char host[NetAddress::HOST_SIZE];
    char service[16];
    addrinfo hints;
    addrinfo *list;
    int status;
    std::int32_t delayMillis;
    std::int32_t done;
    std::int32_t released;
};

std::int32_t loadAcquire(const std::int32_t *value) {
#    ifdef _MSC_VER
    return _InterlockedCompareExchange(reinterpret_cast<volatile long *>(const_cast<std::int32_t *>(value)), 0, 0);
#    else
    return __atomic_load_n(value, __ATOMIC_ACQUIRE);
#    endif
}

// Marks the side of the caller or of the thread as done; true for the one that is done last.
bool releaseLookup(Lookup *lookup) {
#    ifdef _MSC_VER
    return _InterlockedExchange(reinterpret_cast<volatile long *>(&lookup->released), 1) == 1;
#    else
    return __atomic_exchange_n(&lookup->released, 1, __ATOMIC_ACQ_REL) == 1;
#    endif
}

void freeLookup(Lookup *lookup) {
    if (releaseLookup(lookup)) {
        if (lookup->list != nullptr) {
            freeaddrinfo(lookup->list);
        }

        std::free(lookup);
    }
}

void runLookup(Lookup *lookup) {
    if (lookup->delayMillis > 0) {
        pauseMillis(lookup->delayMillis);
    }

    lookup->status = getaddrinfo(lookup->host, lookup->service, &lookup->hints, &lookup->list);
    storeRelease(&lookup->done, 1);
    freeLookup(lookup);
}

#    ifdef _WIN32
unsigned long __stdcall lookupMain(void *argument) {
    runLookup(static_cast<Lookup *>(argument));
    return 0;
}

bool startLookup(Lookup *lookup) {
    const HANDLE handle = CreateThread(nullptr, 0, &lookupMain, lookup, 0, nullptr);

    if (handle == nullptr) {
        return false;
    }

    CloseHandle(handle); // the thread ends by itself
    return true;
}
#    else
void *lookupMain(void *argument) {
    runLookup(static_cast<Lookup *>(argument));
    return nullptr;
}

bool startLookup(Lookup *lookup) {
    pthread_t thread;

    if (pthread_create(&thread, nullptr, &lookupMain, lookup) != 0) {
        return false;
    }

    pthread_detach(thread); // the thread ends by itself
    return true;
}
#    endif

// The longest pause between two looks at a lookup of another thread.
constexpr std::int64_t LOOKUP_SLICE_MILLIS = 20;

// Resolves the host of the address into list, or tells why not: 0 with the list, else the code of getaddrinfo(), or
// EAI_AGAIN with timedOut or shut set when the caller gave the lookup up. An address resolves at once; a name is looked
// up by a thread of its own until the deadline or until isShutDown() says so.
template <typename ShutDown>
int resolve(const NetAddress &parsed, std::int64_t deadline, addrinfo *&list, bool &timedOut, bool &shut,
            ShutDown isShutDown) {
    char service[16];
    std::snprintf(service, sizeof(service), "%d", static_cast<int>(parsed.port));
    addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    list = nullptr;
    timedOut = false;
    shut = false;

    addrinfo numeric = hints;
    numeric.ai_flags = AI_NUMERICHOST;

    if (getaddrinfo(parsed.host, service, &numeric, &list) == 0) {
        return 0;
    }

    list = nullptr;
    auto *lookup = static_cast<Lookup *>(std::calloc(1, sizeof(Lookup)));

    if (lookup == nullptr) {
        return getaddrinfo(parsed.host, service, &hints, &list); // no memory for a thread: resolved here
    }

    std::snprintf(lookup->host, sizeof(lookup->host), "%s", parsed.host);
    std::snprintf(lookup->service, sizeof(lookup->service), "%s", service);
    lookup->hints = hints;
    lookup->delayMillis = net_detail::lookupDelayMillis;

    if (!startLookup(lookup)) {
        std::free(lookup);
        return getaddrinfo(parsed.host, service, &hints, &list); // no thread: resolved here
    }

    std::int64_t slice = 1;

    while (loadAcquire(&lookup->done) == 0) {
        if (isShutDown()) {
            shut = true;
            break;
        }

        const std::int64_t now = monotonicMillis();

        if (now >= deadline) {
            timedOut = true;
            break;
        }

        pauseMillis(deadline - now < slice ? deadline - now : slice);
        slice = slice * 2 < LOOKUP_SLICE_MILLIS ? slice * 2 : LOOKUP_SLICE_MILLIS;
    }

    int status = EAI_AGAIN;

    if (!shut && !timedOut) {
        status = lookup->status;
        list = lookup->list;
        lookup->list = nullptr; // the caller's now
    }

    freeLookup(lookup);
    return status;
}

} // namespace

bool NetSocket::connect(const char *address, std::int32_t timeoutMillis, Error &error) {
    if (isOpen()) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_STATE, "The socket is already open");
        return false;
    }

    if (isShutDown()) {
        // A request that came before the call: nothing is tried.
        error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
        return false;
    }

    NetAddress parsed;

    if (!NetAddress::parse(address, true, parsed, error) || !startup(error)) {
        return false;
    }

    const std::int64_t deadline = deadlineAfter(timeoutMillis);
    addrinfo *list = nullptr;
    bool lookupTimedOut = false;
    bool lookupShut = false;
    const int resolved = resolve(parsed, deadline, list, lookupTimedOut, lookupShut, [this] { return isShutDown(); });

    if (lookupShut) {
        error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
        return false;
    }

    if (lookupTimedOut) {
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot resolve the host \"%s\" in %d ms", parsed.host,
                  static_cast<int>(timeoutMillis));
        return false;
    }

    if (resolved != 0) {
#    ifdef _WIN32
        char reason[256];
        describe(resolved, reason, sizeof(reason));
#    else
        const char *reason = gai_strerror(resolved);
#    endif
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot resolve the host \"%s\": %s", parsed.host, reason);
        return false;
    }

    char reason[256];
    std::snprintf(reason, sizeof(reason), "no address to connect to");
    bool connected = false;
    // A request of shutdown() ends the call: no other address is tried, and the request stays for the owner.
    bool shut = false;
    std::int32_t addressesLeft = 0;

    for (const addrinfo *entry = list; entry != nullptr; entry = entry->ai_next) {
        addressesLeft++;
    }

    for (const addrinfo *entry = list; entry != nullptr && !connected; entry = entry->ai_next, addressesLeft--) {
        if (isShutDown()) {
            shut = true;
            break;
        }

        // Each address gets a share of what is left, so that one that does not answer (a filter that drops the attempts)
        // does not take the time of the others; the last address gets all that is left.
        std::int64_t attemptDeadline = NO_DEADLINE;

        if (deadline != NO_DEADLINE) {
            const std::int64_t now = monotonicMillis();

            if (entry != list && now >= deadline) {
                break; // the time is up
            }

            attemptDeadline = now + net_detail::connectSliceMillis(deadline - now, addressesLeft);
        }

        const Native socket = ::socket(entry->ai_family, entry->ai_socktype, entry->ai_protocol);

        if (socket == NO_SOCKET) {
            describe(lastError(), reason, sizeof(reason));
            continue;
        }

        if (!prepare(socket)) {
            describe(lastError(), reason, sizeof(reason));
            closeNative(socket);
            continue;
        }

        // Published for shutdown() of another thread; the flag is read after the handle is visible, so that a request
        // that came before sees either the handle or its flag here.
        publishHandle(&handle_, static_cast<std::intptr_t>(socket));

        if (isShutDown()) {
            releaseHandle();
            shut = true;
            break;
        }

        int code = 0;

        if (::connect(socket, entry->ai_addr, static_cast<Length>(entry->ai_addrlen)) != 0) {
            code = lastError();

            if (isConnectPending(code)) {
                code = 0;
                Error ignored;
                const Wait waited = waitFor(true, attemptDeadline, ignored);

                if (waited == Wait::READY) {
                    int status = 0;
                    Length size = static_cast<Length>(sizeof(status));
                    getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&status), &size);
                    code = status;
                } else if (waited == Wait::TIMEOUT) {
                    std::snprintf(reason, sizeof(reason), "timed out");
                    releaseHandle();
                    // The share of this address is used up; the next one has its own, until the whole time is.
                    continue;
                } else if (waited == Wait::SHUT) {
                    releaseHandle();
                    shut = true;
                    break;
                } else {
                    code = -1;
                    std::snprintf(reason, sizeof(reason), "cannot wait for the connection");
                }
            }
        }

        if (code == 0) {
            connected = true;
        } else {
            if (code > 0) {
                describe(code, reason, sizeof(reason));
            }

            releaseHandle();
        }
    }

    freeaddrinfo(list);

    if (!connected && isShutDown()) {
        // On Linux shutdown() aborts a pending connect, which then ends as an ordinary error such as ECONNRESET.
        shut = true;
    }

    if (connected && isShutDown()) {
        // The request came while the connection was made: the owner asked to stop.
        releaseHandle();
        connected = false;
        shut = true;
    }

    if (shut) {
        error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
        return false;
    }

    if (!connected) {
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot connect to %s:%d: %s", parsed.host, static_cast<int>(parsed.port),
                  reason);
        return false;
    }

    setNoDelay(native(handle_));
    return true;
}

bool NetSocket::listen(const char *address, Error &error) {
    if (isOpen()) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_STATE, "The socket is already open");
        return false;
    }

    NetAddress parsed;

    if (!NetAddress::parse(address, false, parsed, error) || !startup(error)) {
        return false;
    }

    Native socket = NO_SOCKET;
    int code = 0;
    char reason[256];
    std::snprintf(reason, sizeof(reason), "no address to listen on");

    if (parsed.host[0] == '\0') {
        // All the interfaces: IPv6 that takes IPv4 clients too, else plain IPv4.
        Candidate six;
        six.family = AF_INET6;
        six.protocol = IPPROTO_TCP;
        six.dualStack = true;
        sockaddr_in6 sixAddress;
        std::memset(&sixAddress, 0, sizeof(sixAddress));
        sixAddress.sin6_family = AF_INET6;
        sixAddress.sin6_addr = in6addr_any;
        sixAddress.sin6_port = htons(static_cast<unsigned short>(parsed.port));
        std::memcpy(&six.address, &sixAddress, sizeof(sixAddress));
        six.length = static_cast<Length>(sizeof(sixAddress));
        socket = listenOn(six, code);

        if (socket == NO_SOCKET) {
            Candidate four;
            four.family = AF_INET;
            four.protocol = IPPROTO_TCP;
            sockaddr_in fourAddress;
            std::memset(&fourAddress, 0, sizeof(fourAddress));
            fourAddress.sin_family = AF_INET;
            fourAddress.sin_addr.s_addr = htonl(INADDR_ANY);
            fourAddress.sin_port = htons(static_cast<unsigned short>(parsed.port));
            std::memcpy(&four.address, &fourAddress, sizeof(fourAddress));
            four.length = static_cast<Length>(sizeof(fourAddress));
            socket = listenOn(four, code);
        }

        if (socket == NO_SOCKET) {
            describe(code, reason, sizeof(reason));
        }
    } else {
        char service[16];
        std::snprintf(service, sizeof(service), "%d", static_cast<int>(parsed.port));
        addrinfo hints;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_protocol = IPPROTO_TCP;
        hints.ai_flags = AI_PASSIVE;
        addrinfo *list = nullptr;
        const int resolved = getaddrinfo(parsed.host, service, &hints, &list);

        if (resolved != 0) {
#    ifdef _WIN32
            describe(resolved, reason, sizeof(reason));
#    else
            std::snprintf(reason, sizeof(reason), "%s", gai_strerror(resolved));
#    endif
            error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot resolve the host \"%s\": %s", parsed.host, reason);
            return false;
        }

        for (const addrinfo *entry = list; entry != nullptr && socket == NO_SOCKET; entry = entry->ai_next) {
            Candidate candidate;
            candidate.family = entry->ai_family;
            candidate.protocol = entry->ai_protocol;

            if (entry->ai_addrlen > sizeof(candidate.address)) {
                continue;
            }

            std::memcpy(&candidate.address, entry->ai_addr, entry->ai_addrlen);
            candidate.length = static_cast<Length>(entry->ai_addrlen);
            socket = listenOn(candidate, code);
        }

        freeaddrinfo(list);

        if (socket == NO_SOCKET) {
            describe(code, reason, sizeof(reason));
        }
    }

    if (socket == NO_SOCKET) {
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot listen on %s:%d: %s", parsed.host, static_cast<int>(parsed.port),
                  reason);
        return false;
    }

    // The port the system chose for port 0.
    sockaddr_storage bound;
    Length boundLength = static_cast<Length>(sizeof(bound));
    std::int32_t boundPort = parsed.port;

    if (getsockname(socket, reinterpret_cast<sockaddr *>(&bound), &boundLength) == 0) {
        if (bound.ss_family == AF_INET6) {
            boundPort = ntohs(reinterpret_cast<const sockaddr_in6 *>(&bound)->sin6_port);
        } else if (bound.ss_family == AF_INET) {
            boundPort = ntohs(reinterpret_cast<const sockaddr_in *>(&bound)->sin_port);
        }
    }

    // A shutdown() request made before this point stays: only close() clears it.
    port_ = boundPort;
    publishHandle(&handle_, static_cast<std::intptr_t>(socket));
    return true;
}

NetResult NetSocket::accept(NetSocket &accepted, std::int32_t timeoutMillis, Error &error) {
    if (!isOpen() || accepted.isOpen()) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_STATE, isOpen() ? "The socket to accept into is already open"
                                                              : "The socket is not open");
        return NetResult::FAILED;
    }

    const std::int64_t deadline = deadlineAfter(timeoutMillis);

    for (;;) {
        if (isShutDown()) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
            return NetResult::CLOSED;
        }

        const Native socket = ::accept(native(handle_), nullptr, nullptr);

        if (socket != NO_SOCKET) {
            if (!prepare(socket)) {
                char reason[256];
                describe(lastError(), reason, sizeof(reason));
                closeNative(socket);
                error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot set up the accepted connection: %s", reason);
                return NetResult::FAILED;
            }

            setNoDelay(socket);
            accepted.port_ = 0;
            publishHandle(&accepted.handle_, static_cast<std::intptr_t>(socket));
            return NetResult::OK;
        }

        const int code = lastError();

        if (isWouldBlock(code)) {
            const Wait waited = waitFor(false, deadline, error);

            if (waited == Wait::TIMEOUT) {
                error.set(DXFG_V4_TAPE_ERROR_IO, "No connection came in time");
                return NetResult::TIMEOUT;
            }

            if (waited == Wait::FAILED) {
                return NetResult::FAILED;
            }

            continue;
        }

        const net_detail::AcceptFailure failure = net_detail::classifyAcceptError(code);

        if (failure == net_detail::AcceptFailure::RETRY) {
            continue;
        }

        if (isShutDown()) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
            return NetResult::CLOSED;
        }

        char reason[256];
        describe(code, reason, sizeof(reason));

        if (failure == net_detail::AcceptFailure::WAIT) {
            // A connection that stays queued would make a poll of the listener return at once: pause for a slice
            // instead, and try again until the time limit (the top of the loop looks at the request of shutdown()).
            std::int64_t slice = WAIT_SLICE_MILLIS;

            if (deadline != NO_DEADLINE) {
                const std::int64_t remaining = deadline - monotonicMillis();

                if (remaining <= 0) {
                    error.set(DXFG_V4_TAPE_ERROR_IO, "No connection could be accepted in time: %s (%d)", reason, code);
                    return NetResult::TIMEOUT;
                }

                if (remaining < slice) {
                    slice = remaining;
                }
            }

            pauseMillis(slice);
            continue;
        }

        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot accept a connection: %s (%d)", reason, code);
        return NetResult::FAILED;
    }
}

NetResult NetSocket::send(const void *data, std::size_t size, std::int32_t timeoutMillis, Error &error) {
    if (!isOpen()) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_STATE, "The socket is not open");
        return NetResult::FAILED;
    }

    const std::int64_t deadline = deadlineAfter(timeoutMillis);
    const char *bytes = static_cast<const char *>(data);

    while (size > 0) {
        if (isShutDown()) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
            return NetResult::CLOSED;
        }

        const std::ptrdiff_t written = sendSome(native(handle_), bytes, size < MAX_CHUNK ? size : MAX_CHUNK);

        if (written > 0) {
            bytes += written;
            size -= static_cast<std::size_t>(written);
            continue;
        }

        const int code = written == 0 ? 0 : lastError();

        if (written == 0 || isWouldBlock(code)) {
            const Wait waited = waitFor(true, deadline, error);

            if (waited == Wait::TIMEOUT) {
                error.set(DXFG_V4_TAPE_ERROR_IO, "The send did not finish in time");
                return NetResult::TIMEOUT;
            }

            if (waited == Wait::SHUT) {
                error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
                return NetResult::CLOSED;
            }

            if (waited == Wait::FAILED) {
                return NetResult::FAILED;
            }

            continue;
        }

        if (isInterrupted(code)) {
            continue;
        }

        if (isShutDown()) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
            return NetResult::CLOSED;
        }

        char reason[256];
        describe(code, reason, sizeof(reason));
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot send: %s (%d)", reason, code);
        return NetResult::FAILED;
    }

    return NetResult::OK;
}

NetResult NetSocket::receive(void *data, std::size_t capacity, std::size_t &received, std::int32_t timeoutMillis,
                             Error &error) {
    received = 0;

    if (!isOpen()) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_STATE, "The socket is not open");
        return NetResult::FAILED;
    }

    if (capacity == 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The receive buffer is empty");
        return NetResult::FAILED;
    }

    const std::int64_t deadline = deadlineAfter(timeoutMillis);
    char *bytes = static_cast<char *>(data);

    for (;;) {
        if (isShutDown()) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
            return NetResult::CLOSED;
        }

        const std::ptrdiff_t count = receiveSome(native(handle_), bytes, capacity < MAX_CHUNK ? capacity : MAX_CHUNK);

        if (count > 0) {
            received = static_cast<std::size_t>(count);
            return NetResult::OK;
        }

        if (count == 0) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The peer closed the connection");
            return NetResult::CLOSED;
        }

        const int code = lastError();

        if (isWouldBlock(code)) {
            const Wait waited = waitFor(false, deadline, error);

            if (waited == Wait::TIMEOUT) {
                error.set(DXFG_V4_TAPE_ERROR_IO, "No data came in time");
                return NetResult::TIMEOUT;
            }

            if (waited == Wait::SHUT) {
                error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
                return NetResult::CLOSED;
            }

            if (waited == Wait::FAILED) {
                return NetResult::FAILED;
            }

            continue;
        }

        if (isInterrupted(code)) {
            continue;
        }

        if (isShutDown()) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The socket is shut down");
            return NetResult::CLOSED;
        }

        char reason[256];
        describe(code, reason, sizeof(reason));
        error.set(DXFG_V4_TAPE_ERROR_IO, "Cannot receive: %s (%d)", reason, code);
        return NetResult::FAILED;
    }
}

void NetSocket::shutdown() {
    // The flag first, for the waits that the system does not wake; then the system wakes the rest.
    storeRelease(&shutDown_, 1);
    fullFence();
    const std::intptr_t handle = loadHandle(&handle_);

    if (handle != INVALID) {
        shutdownBoth(native(handle));
    }
}

void NetSocket::releaseHandle() {
    const std::intptr_t handle = handle_;

    if (handle != INVALID) {
        publishHandle(&handle_, INVALID);
        closeNative(native(handle));
    }
}

void NetSocket::close() {
    releaseHandle();
    port_ = 0;
    storeRelease(&shutDown_, 0);
}

#endif // DXFG_TAPE_NO_NETWORK

} // namespace dxfg::tape
