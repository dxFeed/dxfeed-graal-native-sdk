// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_NET_SOCKET_HPP
#define DXFG_TAPE_NET_SOCKET_HPP

#include "error.hpp"

#include <cstddef>
#include <cstdint>

#ifdef __APPLE__
#    include <TargetConditionals.h>
#    if TARGET_OS_IPHONE
/// Defined where the system allows no network part of the writer (iOS): NetSocket is then a stub that fails.
#        define DXFG_TAPE_NO_NETWORK 1
#    endif
#endif

/// A TCP socket over the system API (Winsock or the BSD sockets), for the network parts of the writer. Like the rest of
/// the writer it uses nothing of the C++ runtime library, and it reports an error by a status and an Error, never by an
/// exception.
///
/// On iOS no network part is supported: every call fails with a message that says so (see DXFG_TAPE_NO_NETWORK).
namespace dxfg::tape {

/// The outcome of a blocking call of a NetSocket.
enum class NetResult : std::int32_t {
    /// The call did what it was asked for.
    OK = 0,
    /// The time ran out; the socket stays usable (but see NetSocket::send: part of the bytes may be sent).
    TIMEOUT = 1,
    /// The peer closed the connection, or shutdown() ended it: there is nothing more to read or write. The Error holds
    /// the reason.
    CLOSED = 2,
    /// The system reported an error, or the call was invalid. The Error holds the reason.
    FAILED = 3,
};

/// The two forms of an address, `host:port` (a name, an IPv4 address, or an IPv6 address in square brackets) and
/// `:port`, with the host empty: all the interfaces for listen().
struct NetAddress {
    static constexpr int HOST_SIZE = 256;

    char host[HOST_SIZE] = {};
    /// 0 to 65535; 0 asks listen() for a free port, and is invalid for connect().
    std::int32_t port = 0;

    /// Splits an address; false with the error (DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT and the reason) when it has another
    /// form. A host is required when forConnect is true.
    static bool parse(const char *address, bool forConnect, NetAddress &result, Error &error);
};

/// A TCP socket: a connection, or a listener.
///
/// A socket is non-blocking inside, and every wait has a time limit that the caller gives in milliseconds: 0 does not
/// wait, a negative number waits without a limit.
///
/// Threads. One thread at a time may call connect(), listen(), accept(), send(), receive() and close(); a sending
/// thread and a receiving thread may work at the same time on a connected socket. shutdown() may be called by any
/// other thread while connect(), accept(), send() or receive() runs, and while they are blocked: they return at once
/// (accept(), send() and receive() with CLOSED, connect() with false and the error "The socket is shut down"). The
/// life of the handle follows from that:
/// - shutdown() wakes the blocked calls but keeps the handle, so that the system cannot give it to another socket
///   while a blocked thread still uses it; the handle that connect() makes is published to shutdown() safely, so a
///   request that comes at any moment of connect() is seen by it (an attempt that connect() has just abandoned may be
///   shut down by a request in that instant: a request must not race with a socket that another thread opens);
/// - a shutdown request is terminal for connect(): it tries no further address, and it fails also when the request
///   came before the call; the request stays until close();
/// - close() releases the handle and clears the request, so call it only after every thread that used the socket is
///   out of its call (join them), and never concurrently with any other call, shutdown() included;
/// - connect() and listen() must not run concurrently with another call but shutdown().
class NetSocket {
  public:
    NetSocket() = default;
    NetSocket(const NetSocket &) = delete;
    NetSocket &operator=(const NetSocket &) = delete;

    /// Closes the handle of a socket that is still open (the destructor is a close(), see its rules).
    ~NetSocket();

    /// Connects to `host:port` within timeoutMillis (in total, the lookup of the name and all its addresses). A name that
    /// is not an address is looked up by a thread of its own, which the call leaves behind when the time is up or
    /// shutdown() comes (the system resolver has no time limit and nothing interrupts it). On success the socket is
    /// open, with TCP_NODELAY set. Fails when the socket is already open.
    bool connect(const char *address, std::int32_t timeoutMillis, Error &error);

    /// Listens on `host:port`, or on all the interfaces for `:port` (IPv6 with IPv4 mapped where the system allows it,
    /// else IPv4). With port 0 the system chooses a free port; port() tells which. Fails when the socket is already
    /// open.
    bool listen(const char *address, Error &error);

    /// The local port of a listener, 0 for any other socket.
    std::int32_t port() const {
        return port_;
    }

    /// Accepts a connection into `accepted`, which must be closed, with TCP_NODELAY set. TIMEOUT when none came in
    /// time, CLOSED after shutdown() of the listener.
    ///
    /// A connection that went away before the call took it is skipped, and so is a network error of one that the
    /// system passes through. When the system has no resources to take the connection (no descriptors, memory or
    /// buffers) the call waits a slice of up to 100 ms, then tries again, until the time limit (Linux keeps the
    /// connection queued meanwhile, macOS drops it): TIMEOUT then, with the reason in the Error. So FAILED means a
    /// listener that is broken for good (it is not a listener, or the system reports an error that no waiting cures): a
    /// caller that loops on accept() stops on it, and may loop on TIMEOUT.
    NetResult accept(NetSocket &accepted, std::int32_t timeoutMillis, Error &error);

    /// Sends all the bytes, in as many writes as the system needs. The time limit is for the whole call: after TIMEOUT
    /// an unknown part of the bytes is sent, so the stream cannot go on and the socket should be closed. CLOSED when
    /// shutdown() was called; FAILED, with the reason of the system, for a peer that went away (a reset, a broken
    /// pipe); never a signal.
    NetResult send(const void *data, std::size_t size, std::int32_t timeoutMillis, Error &error);

    /// Reads at least 1 and at most `capacity` bytes into `data`, and tells how many in `received` (0 unless OK). TIMEOUT
    /// when no byte came in time (the socket stays usable), CLOSED when the peer closed its side in order (end of
    /// stream) or shutdown() was called.
    NetResult receive(void *data, std::size_t capacity, std::size_t &received, std::int32_t timeoutMillis,
                      Error &error);

    /// Ends the connection in both directions and wakes the threads blocked in connect(), send(), receive() or accept()
    /// of this socket; they return CLOSED (connect() false). May be called from any thread, any number of times, but
    /// not with close() (see the class). Does not release the handle.
    void shutdown();

    /// Releases the handle (if open) and clears a shutdown request; the socket may then be used again. See the class
    /// for when it is allowed.
    void close();

    bool isOpen() const;

  private:
    static constexpr std::intptr_t INVALID = -1;

    enum class Wait { READY, TIMEOUT, SHUT, FAILED };

    Wait waitFor(bool forWrite, std::int64_t deadline, Error &error);
    bool configure(Error &error);
    bool isShutDown() const;
    /// Closes the handle but keeps a shutdown request.
    void releaseHandle();

    // Read by shutdown() of another thread while connect() writes it: only through the atomic helpers of the .cpp.
    std::intptr_t handle_ = INVALID;
    std::int32_t port_ = 0;
    // 1 after shutdown(): a flag read without a lock, see loadRelaxed().
    std::int32_t shutDown_ = 0;
};

/// Pieces of the socket code that tests reach directly, because the system calls that they decide about cannot be made to
/// fail on demand.
namespace net_detail {

/// The time that connect() gives to one address of the several that a name resolves to: an even share of what is left
/// (remainingMillis) between the addresses that are left (addressesLeft, this one included), but not less than
/// MIN_CONNECT_SLICE_MILLIS (or what is left, if that is less), and all that is left for the last address. An address
/// that does not answer (a packet filter that drops the connection attempts) then costs its share, not the whole
/// time limit.
inline constexpr std::int64_t MIN_CONNECT_SLICE_MILLIS = 250;
std::int64_t connectSliceMillis(std::int64_t remainingMillis, std::int32_t addressesLeft);

/// What accept() does about a system error of the call.
enum class AcceptFailure : std::int32_t {
    /// The connection that failed is gone (it was reset or aborted before the call took it, or the network error that
    /// Linux passes through from the new connection): try again at once.
    RETRY,
    /// The system has no resource for the new connection now (no descriptors, memory or buffers): wait a slice and try
    /// again, until the time limit.
    WAIT,
    /// The listener is broken for good.
    BROKEN,
};

/// Sorts a system error code (errno, or WSAGetLastError() on Windows) of a failed accept(), other than "no connection
/// yet".
AcceptFailure classifyAcceptError(std::int32_t code);

/// A pause that each lookup of a name by connect() makes before it asks the resolver, 0 (none) by default: a slow
/// resolver for the tests, which cannot get one from the system on demand. Set it only while no connect() runs.
void setLookupDelayMillis(std::int32_t millis);

} // namespace net_detail

} // namespace dxfg::tape

#endif // DXFG_TAPE_NET_SOCKET_HPP
