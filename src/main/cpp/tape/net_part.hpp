// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_NET_PART_HPP
#define DXFG_TAPE_NET_PART_HPP

#include "binary_encoder.hpp"
#include "error.hpp"
#include "net_conflation.hpp"
#include "net_ring.hpp"
#include "net_socket.hpp"
#include "platform.hpp"
#include "qtp_subscription.hpp"
#include "scheme.hpp"

#include <cstddef>
#include <cstdint>

/// A network part of the writer: an alternative native publisher of QD records. It speaks QTP, the binary protocol of QD,
/// over one TCP connection at a time, to a hub that subscribes to what it wants (a connecting part), or to a consumer
/// that connects to it (a listening part).
///
/// Like the rest of the writer it uses no C++ runtime library: threads, locks and sockets come from platform.hpp and
/// net_socket.hpp, memory from malloc, and nothing throws.
namespace dxfg::tape {

/// The state of a part, as the caller reads it (NetPart::state()).
enum class NetPartState : std::int32_t {
    /// No connection: a connecting part tries to connect, a listening part waits for a consumer. Records are dropped.
    NO_CONNECTION = 0,
    /// The connection is up and the part waits for the description of the peer. Records are dropped.
    HANDSHAKE = 1,
    /// The handshake is done and the peer accepts data: records go to the ring.
    STREAMING = 2,
    /// The last peer did not list RAW_DATA among the messages it receives, so the part closed the connection and waits
    /// for the next attempt (after the reconnect delay, or the next consumer). Records are dropped. A new connection
    /// moves the state to HANDSHAKE.
    PEER_REJECTS = 3,
};

/// The times of a part. The defaults are those of QD; the tests of the part shorten them. The writer has no option for
/// them.
struct NetPartTiming {
    /// The first period of the heartbeats that the part sends while it has nothing else to send, and the largest one:
    /// each heartbeat doubles the period up to the largest, any data sent starts over.
    std::int64_t heartbeatFirstMillis = 500;
    std::int64_t heartbeatMaxMillis = 10000;
    /// A connection that delivers no byte for this long is closed (the heartbeats of the peer count as bytes), and so
    /// is one whose peer takes no write of the part for this long (a peer that sends but does not read).
    std::int64_t silenceTimeoutMillis = 120000;
    /// The longest wait for the description of the peer (DESCRIBE_PROTOCOL) after the connection is up; the bytes that
    /// the peer sends meanwhile do not extend it. A listening part serves one consumer at a time, so this bounds how
    /// long a peer that never describes itself keeps the others out.
    std::int64_t handshakeTimeoutMillis = 30000;
    /// The wait before the next attempt of a connecting part after a failure or a disconnect, doubled by each attempt
    /// up to the largest, and reset by a connection that reached the state STREAMING.
    std::int64_t reconnectFirstMillis = 500;
    std::int64_t reconnectMaxMillis = 10000;
    /// The longest time of one connection attempt of a connecting part.
    std::int64_t connectTimeoutMillis = 5000;
    /// The longest time the sender sleeps while it has nothing to send: records written without the end of a batch
    /// leave within it.
    std::int64_t senderSleepMillis = 1;
    /// The longest time close() waits for the sender to send what the ring holds; it waits no longer than the
    /// connection lives.
    std::int64_t lingerMillis = 1000;
};

/// How a part is set up.
struct NetPartConfig {
    /// The default size of the ring: the records that wait for the sender (about 4 MiB hold some 30000 Quotes).
    static constexpr std::size_t DEFAULT_BUFFER_SIZE = std::size_t{4} << 20;
    /// The most (record, symbol) pairs that one connection may subscribe to, a wildcard of a record counting as one.
    /// More is a protocol error that closes the connection. A pair takes some 16 to 60 bytes of the table.
    static constexpr std::size_t DEFAULT_MAX_SUBSCRIPTIONS = 4000000;
    /// The most subscription changes that the receiver may hold for the sender, which applies them between its sends:
    /// more (a peer that subscribes faster than the sender takes the changes) closes the connection. A change takes
    /// some 48 bytes.
    static constexpr std::size_t DEFAULT_MAX_PENDING_CHANGES = 500000;
    /// The most bytes of the symbols of those changes: a symbol may be as long as a message, so the count alone does
    /// not bound the memory.
    static constexpr std::size_t DEFAULT_MAX_PENDING_BYTES = std::size_t{64} << 20;
    /// The most bytes of the string symbols that the table of the subscriptions of one connection keeps; more is a
    /// protocol error that closes the connection.
    static constexpr std::size_t DEFAULT_MAX_SUBSCRIPTION_BYTES = std::size_t{256} << 20;
    /// The most changes that one read of the connection (at most 64 KiB) may report to the parser: a limit that a real
    /// peer cannot reach (a change takes 2 bytes at least).
    static constexpr std::size_t MAX_CHANGES_PER_READ = 100000;

    /// `host:port` to connect to, or `:port` to listen on (port 0 for a free port, which NetPart::port() tells).
    const char *address = nullptr;
    /// The size of the ring in bytes; a record up to about the half of it can be sent.
    std::size_t bufferSize = DEFAULT_BUFFER_SIZE;
    /// The records of the scheme of the writer (scheme::recordsOf()), recordCount of them.
    const scheme::Record *records = scheme::RECORDS;
    std::int32_t recordCount = scheme::RECORD_COUNT;
    std::size_t maxSubscriptions = DEFAULT_MAX_SUBSCRIPTIONS;
    std::size_t maxPendingChanges = DEFAULT_MAX_PENDING_CHANGES;
    std::size_t maxPendingBytes = DEFAULT_MAX_PENDING_BYTES;
    std::size_t maxSubscriptionBytes = DEFAULT_MAX_SUBSCRIPTION_BYTES;
    NetPartTiming timing;
};

/// The counters of a part since open(); they only grow.
struct NetPartCounters {
    /// The records that the part wrote to the connection.
    std::uint64_t sent = 0;
    /// The records dropped while the part had no connection (not in the state STREAMING), those that the ring and the
    /// conflation table held when the connection ended or the part closed, those that the sender took for a write that
    /// failed, and those that came after close().
    std::uint64_t droppedNoConnection = 0;
    /// The records dropped for pressure: a record that is not conflatable when the ring was full, a record larger than
    /// the ring takes, and a conflatable one that found no memory in the conflation table.
    std::uint64_t droppedPressure = 0;
    /// The records that the peer is not subscribed to (they are counted here, not as dropped).
    std::uint64_t filtered = 0;
    /// The connections established after the first one.
    std::uint64_t reconnects = 0;
    /// The conflatable records (scheme::Record::conflatable) that a newer one of the same record and symbol
    /// replaced in the conflation table before they were sent. Once the part is closed, every record that push() was
    /// given is counted once: as sent, filtered, conflated, dropped for no connection or dropped for pressure.
    std::uint64_t conflated = 0;
    /// The keys (record and symbol) that the conflation table holds now: not a count that only grows, it returns to 0
    /// once the sender has sent the table.
    std::uint64_t conflationTableSize = 0;
};

/// A network part: it owns a ring that the caller fills, and the threads that move the records to the peer.
///
/// Threads. open(), push(), endBatch() and close() are called by one thread at a time, the thread of the writer
/// (push() is the one producer of the ring). state(), counters(), port() and lastError() may be called by any thread.
/// The part starts a sender thread, a receiver thread for each connection, and for a listening part an acceptor
/// thread; close() joins them, and none outlives the part.
///
/// The caller never waits for the network: push() copies the record into the ring or the conflation table, or counts it
/// as dropped, and makes no system call. The wake-up of a sleeping sender, at the end of a batch or when the ring is
/// more than half full, is the only one: it takes the mutex of the part, which no thread holds while it waits for the
/// network, and a sender that does not sleep costs a memory barrier only. A wake-up is never lost; the sender sleeps at
/// most NetPartTiming::senderSleepMillis, so a record that no end of a batch follows leaves in time too.
///
/// The sender owns the table of the subscriptions of the peer, and filters the ring against it (the caller pays for the
/// copy only). Every connection starts from scratch: the description of the part and of its records, the table and the
/// parser of the peer's messages. The handshake: the sender waits for the DESCRIBE_PROTOCOL of the peer, which carries
/// the options that the part answers with ("hs" lets the event flags through), and sends its own description with it; a
/// peer that does not receive RAW_DATA is the state PEER_REJECTS.
///
/// Pressure. A record that finds the ring full starts the pressure of the part. Under pressure a conflatable record
/// (scheme::Record::conflatable) goes to the conflation table, which keeps the latest value of each record and symbol,
/// even when the ring has room again, so that a newer value never overtakes an older one; any other record goes to the
/// ring when it has room and is dropped for pressure when it has not. The sender takes the table once it has taken the
/// records that the ring held when the pressure started, and sends it; it ends the pressure once the table is empty and
/// the ring is at most half full. The order of the records of different keys is not kept under pressure.
class NetPart {
  public:
    NetPart() = default;
    NetPart(const NetPart &) = delete;
    NetPart &operator=(const NetPart &) = delete;
    ~NetPart();

    /// Allocates the ring and starts the threads; a listening part has its port open when open() returns. False with
    /// the error for a bad address or ring size, a port that cannot be opened, no memory or no thread; the part is
    /// then closed. Where the system allows no network part (iOS, DXFG_TAPE_NO_NETWORK) it always fails, and the error
    /// says so. Fails when the part is open already.
    bool open(const NetPartConfig &config, Error &error);

    /// Hands a record to the sender, or counts it as dropped: for no connection when the state is not STREAMING (or
    /// the part is closing or closed), for pressure when the ring is full (or too small for the record) and the record
    /// is not conflatable. Under pressure a conflatable record goes to the conflation table. Never waits.
    void push(const EncodedRecord &record);

    /// The end of a batch of the caller: wakes a sleeping sender, so that the records leave without waiting for its
    /// sleep to end.
    void endBatch();

    /// Stops accepting records, gives the sender at most NetPartTiming::lingerMillis to send what the ring holds while the
    /// connection is up, counts the rest as dropped, closes the sockets and joins every thread. Safe to call twice, and
    /// without open().
    void close();

    /// close() with the end of the linger given as a time of monotonicMillis(), so that the parts of a writer linger
    /// together: their senders keep sending while close() waits for one of them.
    void close(std::int64_t lingerDeadline);

    /// The longest linger of close() (NetPartTiming::lingerMillis).
    std::int64_t lingerMillis() const {
        return config_.timing.lingerMillis;
    }

    NetPartState state() const;

    /// Reads the counters one by one: each is exact, the set is not a snapshot of one instant.
    NetPartCounters counters() const;

    /// Whether the part is under pressure now (see the class), for a diagnosis.
    bool underPressure() const;

    /// Whether the part listens, and the port it listens on (0 for a connecting part).
    bool isListening() const {
        return listening_;
    }

    std::int32_t port() const {
        return listener_.port();
    }

    /// The last error of the connection or the listener, for a diagnosis: false when there was none.
    bool lastError(Error &error) const;

    /// The size of the frame that push() writes into the ring for a record, and its decoder (the sender's side); the
    /// tests pin the format with them. The frame: record (int32), eventFlags (int32), eventTimeSequence (int64),
    /// cipher (int32), symbolSize (uint32), fieldsSize (uint32), removedFieldsSize (uint32, NO_REMOVED_FIELDS when the
    /// record has one form of its fields), then the symbol bytes, the field bytes and the removed form of the fields,
    /// in the byte order of the machine.
    static constexpr std::size_t FRAME_HEADER_SIZE = 32;
    static constexpr std::uint32_t NO_REMOVED_FIELDS = 0xFFFFFFFFu;
    static std::size_t frameSize(const EncodedRecord &record) {
        return FRAME_HEADER_SIZE + record.symbolSize + record.fieldsSize +
               (record.removedFields != nullptr ? record.removedFieldsSize : 0);
    }

    /// Writes the frame of a record at `out`, which has room for frameSize() bytes; returns the size.
    static std::size_t writeFrame(const EncodedRecord &record, unsigned char *out);

    /// Reads a frame back into a record that points into it; false for a frame that is not valid.
    static bool readFrame(const unsigned char *frame, std::size_t size, EncodedRecord &record);

  private:
    /// The connection that the sender serves. The socket, current and the receiver thread are the sender's (it sets them
    /// before it starts the receiver, and joins the receiver before it changes them); the rest is what the receiver
    /// reports to the sender, guarded by mutex_.
    struct Connection {
        /// The socket of a connecting part (a listening part serves the sockets of slots_).
        NetSocket socket;
        /// The socket that the receiver reads: the one that the sender serves.
        NetSocket *current = nullptr;
        Thread receiver;
        bool described = false;
        bool acceptsData = false;
        bool hasEventFlags = false;
        bool receiverDone = false;
        SubscriptionBatch changes;
    };

    /// What serve() learns about a connection.
    struct Outcome {
        bool streamed = false;
        bool rejected = false;
    };

    static void senderEntry(void *part);
    static void receiverEntry(void *part);
    static void acceptorEntry(void *part);

    void senderMain();
    void receiverMain();
    void acceptorMain();
    NetSocket *connectOnce();
    NetSocket *waitForConsumer();
    bool serve(NetSocket &socket);
    void release(NetSocket &socket);
    void session(NetSocket &socket, Outcome &outcome);
    void stream(NetSocket &socket, const char *opt);
    bool sleepFor(std::int64_t millis);
    void setState(NetPartState state);
    void setError(const Error &error);
    std::size_t discardRing();
    bool conflate(const EncodedRecord &record, const unsigned char *frame, std::size_t size, bool start);
    void dropConflation();
    void stopThreads();
    bool stopping() const;
    void wake();

    NetPartConfig config_;
    char address_[NetAddress::HOST_SIZE + 16] = {};
    bool opened_ = false;
    bool listening_ = false;

    NetRing ring_;
    NetSocket listener_;
    // The sockets of the consumers of a listening part: the acceptor takes a connection into the one that has none, and
    // keeps the other for the next connection.
    NetSocket slots_[2];
    int acceptSlot_ = 0;
    Connection connection_;
    Thread sender_;
    Thread acceptor_;
    // The caller's scratch for a frame that does not fit the stack: the producer's alone.
    RawArray<unsigned char> frameScratch_;

    // The pressure (see the class). Guarded by conflationMutex_: the table that the caller fills under pressure and the
    // count of the ring's records (NetRing::pushedCount()) when the pressure started. The caller sets pressure_ and the
    // sender clears it, both under the mutex; the caller reads it without the mutex first, so that a call without
    // pressure takes no lock. The sender sends the table it took (draining_), its own, outside the mutex.
    Mutex conflationMutex_;
    NetConflation conflation_;
    NetConflation draining_;
    std::uint64_t pressureStart_ = 0;

    mutable Mutex mutex_;
    Condition condition_;
    // Guarded by mutex_: the socket that close() shuts down (the connection that exists or is being made), the
    // connection that the acceptor offers to the sender, whether a consumer is served now (a second one is refused), the
    // last error, and the linger of close().
    NetSocket *active_ = nullptr;
    NetSocket *offered_ = nullptr;
    bool busy_ = false;
    bool closing_ = false;
    bool lingerDone_ = false;
    Error lastError_;

    // Flags read without a lock, set with storeRelease().
    std::int32_t state_ = static_cast<std::int32_t>(NetPartState::NO_CONNECTION);
    std::int32_t stopping_ = 0;
    std::int32_t accepting_ = 0;
    std::int32_t sleeping_ = 0;
    std::int32_t pressure_ = 0;

    // The counters, read and added by the atomic helpers of net_part.cpp.
    alignas(8) std::uint64_t sent_ = 0;
    alignas(8) std::uint64_t droppedNoConnection_ = 0;
    alignas(8) std::uint64_t droppedPressure_ = 0;
    alignas(8) std::uint64_t filtered_ = 0;
    alignas(8) std::uint64_t reconnects_ = 0;
    alignas(8) std::uint64_t conflated_ = 0;
    alignas(8) std::uint64_t conflationTableSize_ = 0;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_NET_PART_HPP
