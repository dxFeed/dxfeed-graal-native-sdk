// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "net_part.hpp"

#include "dxfg_v4_tape.h"
#include "qtp_session.hpp"

#include <cstring>
#include <utility>

namespace dxfg::tape {

namespace {

// The counters have several writers (the caller and the sender both count drops) and any thread reads them.
inline void addCounter(std::uint64_t *cell, std::uint64_t amount) {
#if defined(_MSC_VER)
    auto *target = reinterpret_cast<volatile long long *>(cell);
    long long seen = _InterlockedCompareExchange64(target, 0, 0);

    for (;;) {
        const long long previous = _InterlockedCompareExchange64(target, seen + static_cast<long long>(amount), seen);

        if (previous == seen) {
            return;
        }

        seen = previous;
    }
#else
    __atomic_fetch_add(cell, amount, __ATOMIC_RELAXED);
#endif
}

inline std::uint64_t loadCounter(const std::uint64_t *cell) {
#if defined(_MSC_VER)
    return static_cast<std::uint64_t>(_InterlockedCompareExchange64(
        reinterpret_cast<volatile long long *>(const_cast<std::uint64_t *>(cell)), 0, 0));
#else
    return __atomic_load_n(cell, __ATOMIC_RELAXED);
#endif
}

// The frame of a record in the ring, see NetPart::FRAME_HEADER_SIZE.
template <typename T>
inline unsigned char *putValue(unsigned char *out, T value) {
    std::memcpy(out, &value, sizeof(value));
    return out + sizeof(value);
}

template <typename T>
inline const unsigned char *getValue(const unsigned char *in, T &value) {
    std::memcpy(&value, in, sizeof(value));
    return in + sizeof(value);
}

// The frames that fit the stack of the caller, which is most records; a larger one goes through a buffer of the part.
constexpr std::size_t STACK_FRAME_SIZE = 1024;

} // namespace

std::size_t NetPart::writeFrame(const EncodedRecord &record, unsigned char *out) {
    unsigned char *p = out;
    p = putValue(p, record.record);
    p = putValue(p, record.eventFlags);
    p = putValue(p, record.eventTimeSequence);
    p = putValue(p, record.cipher);
    p = putValue(p, static_cast<std::uint32_t>(record.symbolSize));
    p = putValue(p, static_cast<std::uint32_t>(record.fieldsSize));
    // The other form of the fields: 0xFFFFFFFF for none (an empty form is valid).
    p = putValue(p, record.removedFields != nullptr ? static_cast<std::uint32_t>(record.removedFieldsSize)
                                                    : NO_REMOVED_FIELDS);

    if (record.symbolSize > 0) {
        std::memcpy(p, record.symbol, record.symbolSize);
        p += record.symbolSize;
    }

    if (record.fieldsSize > 0) {
        std::memcpy(p, record.fields, record.fieldsSize);
        p += record.fieldsSize;
    }

    if (record.removedFields != nullptr && record.removedFieldsSize > 0) {
        std::memcpy(p, record.removedFields, record.removedFieldsSize);
        p += record.removedFieldsSize;
    }

    return static_cast<std::size_t>(p - out);
}

bool NetPart::readFrame(const unsigned char *frame, std::size_t size, EncodedRecord &record) {
    if (size < FRAME_HEADER_SIZE) {
        return false;
    }

    const unsigned char *p = frame;
    std::uint32_t symbolSize = 0;
    std::uint32_t fieldsSize = 0;
    std::uint32_t removedSize = 0;
    p = getValue(p, record.record);
    p = getValue(p, record.eventFlags);
    p = getValue(p, record.eventTimeSequence);
    p = getValue(p, record.cipher);
    p = getValue(p, symbolSize);
    p = getValue(p, fieldsSize);
    p = getValue(p, removedSize);
    const bool removed = removedSize != NO_REMOVED_FIELDS;

    if (size - FRAME_HEADER_SIZE != std::size_t{symbolSize} + fieldsSize + (removed ? removedSize : 0)) {
        return false;
    }

    record.symbol = p;
    record.symbolSize = symbolSize;
    record.fields = p + symbolSize;
    record.fieldsSize = fieldsSize;
    record.removedFields = removed ? p + symbolSize + fieldsSize : nullptr;
    record.removedFieldsSize = removed ? removedSize : 0;
    return true;
}

NetPart::~NetPart() {
    close();
}

NetPartState NetPart::state() const {
    return static_cast<NetPartState>(loadRelaxed(&state_));
}

void NetPart::setState(NetPartState state) {
    storeRelease(&state_, static_cast<std::int32_t>(state));
}

bool NetPart::stopping() const {
    return loadRelaxed(&stopping_) != 0;
}

NetPartCounters NetPart::counters() const {
    NetPartCounters counters;
    counters.sent = loadCounter(&sent_);
    counters.droppedNoConnection = loadCounter(&droppedNoConnection_);
    counters.droppedPressure = loadCounter(&droppedPressure_);
    counters.filtered = loadCounter(&filtered_);
    counters.reconnects = loadCounter(&reconnects_);
    counters.conflated = loadCounter(&conflated_);
    counters.conflationTableSize = loadCounter(&conflationTableSize_);
    return counters;
}

bool NetPart::underPressure() const {
    return loadRelaxed(&pressure_) != 0;
}

bool NetPart::lastError(Error &error) const {
    Lock lock(mutex_);

    if (lastError_.code == 0) {
        return false;
    }

    error = lastError_;
    return true;
}

void NetPart::setError(const Error &error) {
    Lock lock(mutex_);
    lastError_ = error;
}

void NetPart::wake() {
    // Either the sender sees the records before it sleeps or this sees the sender asleep: each side has a full barrier
    // between its store and its load (the sender's after it sets sleeping_). A sender that does not sleep costs no lock
    // and no system call. A sleeping one is woken under mutex_, which it holds from its check of the ring to its wait,
    // so that the wake-up cannot fall between the two; no thread holds the mutex while it waits for the network.
    fullFence();

    if (loadRelaxed(&sleeping_) != 0) {
        Lock lock(mutex_);
        condition_.notifyAll();
    }
}

void NetPart::endBatch() {
    wake();
}

void NetPart::push(const EncodedRecord &record) {
    if (loadRelaxed(&accepting_) == 0 || state() != NetPartState::STREAMING) {
        addCounter(&droppedNoConnection_, 1);
        return;
    }

    const std::size_t size = frameSize(record);
    unsigned char stack[STACK_FRAME_SIZE];
    unsigned char *frame = stack;

    if (size > sizeof(stack)) {
        if (size > ring_.maxRecordSize() || !frameScratch_.reserve(size)) {
            addCounter(&droppedPressure_, 1);
            return;
        }

        frame = frameScratch_.data();
    }

    writeFrame(record, frame);

    // Under pressure a conflatable record goes to the table even when the ring has room, so that it does not overtake
    // an older value of its key in the table. The flag is read without the lock: only this thread sets it.
    if (loadRelaxed(&pressure_) != 0 && config_.records[record.record].conflatable &&
        conflate(record, frame, size, false)) {
        return;
    }

    const RingPush pushed = ring_.push(frame, size);

    if (pushed == RingPush::OK) {
        if (ring_.isPastHalf()) {
            wake();
        }

        return;
    }

    if (pushed == RingPush::FULL && config_.records[record.record].conflatable) {
        conflate(record, frame, size, true);
        return;
    }

    addCounter(&droppedPressure_, 1);
}

bool NetPart::conflate(const EncodedRecord &record, const unsigned char *frame, std::size_t size, bool start) {
    NetConflation::Put put = NetConflation::Put::NO_MEMORY;

    {
        Lock lock(conflationMutex_);

        // The sender ends a connection by the state first and the table then, under this lock: a record that sees the
        // state STREAMING here is in the table before the sender drops it.
        if (state() != NetPartState::STREAMING) {
            addCounter(&droppedNoConnection_, 1);
            return true;
        }

        if (!start && pressure_ == 0) {
            // The sender has just ended the pressure: the record goes to the ring after all.
            return false;
        }

        if (pressure_ == 0) {
            // The table is sent after the records that the ring holds now, the older values of their keys.
            pressureStart_ = ring_.pushedCount();
            storeRelease(&pressure_, 1);
        }

        put = conflation_.put(record.record, record.cipher, record.symbol, record.symbolSize, frame, size);

        // Counted under the lock: the sender takes the entry out and subtracts it only after this, so the size that a
        // status reads never goes below zero.
        if (put == NetConflation::Put::ADDED) {
            addCounter(&conflationTableSize_, 1);
        } else if (put == NetConflation::Put::REPLACED) {
            addCounter(&conflated_, 1);
        } else {
            addCounter(&droppedPressure_, 1);
        }
    }

    if (start) {
        wake();
    }

    return true;
}

#ifdef DXFG_TAPE_NO_NETWORK

bool NetPart::open(const NetPartConfig &config, Error &error) {
    (void)config;
    error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "Network parts are not supported on iOS");
    return false;
}

void NetPart::close() {}

void NetPart::close(std::int64_t lingerDeadline) {
    (void)lingerDeadline;
}

#else

namespace {

// The longest time that a wait of a thread lasts without a look at the flags: a thread that is woken (a connection
// shut down, a notification) does not wait for it.
constexpr std::int64_t WAIT_SLICE_MILLIS = 100;
// How long the receiver waits for a byte before it looks at its deadline again.
constexpr std::int64_t RECEIVE_SLICE_MILLIS = 1000;
constexpr std::size_t RECEIVE_BUFFER_SIZE = std::size_t{64} << 10;
// The records of one round of the sender, so that the heartbeats and the subscriptions do not wait for a long ring.
constexpr std::size_t MAX_ROUND_RECORDS = 4096;
// The composed bytes at which the sender sends before the round ends.
constexpr std::size_t SEND_THRESHOLD = std::size_t{64} << 10;

// The bytes that the encoder composes, which the sender sends.
struct SendBuffer {
    RawArray<unsigned char> bytes;
    bool failed = false;

    static void write(void *context, const unsigned char *data, std::size_t size) {
        auto *buffer = static_cast<SendBuffer *>(context);

        if (!buffer->bytes.append(data, size)) {
            buffer->failed = true;
        }
    }
};

inline std::int64_t atLeastOne(std::int64_t value) {
    return value < 1 ? 1 : value;
}

// A time of the part as the timeout of a call of a socket.
inline std::int32_t socketTimeout(std::int64_t millis) {
    return static_cast<std::int32_t>(millis > 0x7FFFFFFF ? 0x7FFFFFFF : millis);
}

inline std::int64_t atLeast(std::int64_t value, std::int64_t least) {
    return value < least ? least : value;
}

} // namespace

void NetPart::senderEntry(void *part) {
    static_cast<NetPart *>(part)->senderMain();
}

void NetPart::receiverEntry(void *part) {
    static_cast<NetPart *>(part)->receiverMain();
}

void NetPart::acceptorEntry(void *part) {
    static_cast<NetPart *>(part)->acceptorMain();
}

bool NetPart::open(const NetPartConfig &config, Error &error) {
    if (opened_) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_STATE, "The network part is open already");
        return false;
    }

    NetAddress address;

    if (!NetAddress::parse(config.address, false, address, error)) {
        return false;
    }

    if (std::strlen(config.address) >= sizeof(address_)) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address of the network part is too long");
        return false;
    }

    if (config.records == nullptr || config.recordCount <= 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The network part has no records");
        return false;
    }

    config_ = config;
    NetPartTiming &timing = config_.timing;
    timing.heartbeatFirstMillis = atLeastOne(timing.heartbeatFirstMillis);
    timing.heartbeatMaxMillis = atLeast(timing.heartbeatMaxMillis, timing.heartbeatFirstMillis);
    timing.silenceTimeoutMillis = atLeastOne(timing.silenceTimeoutMillis);
    timing.handshakeTimeoutMillis = atLeastOne(timing.handshakeTimeoutMillis);
    timing.reconnectFirstMillis = atLeastOne(timing.reconnectFirstMillis);
    timing.reconnectMaxMillis = atLeast(timing.reconnectMaxMillis, timing.reconnectFirstMillis);
    timing.connectTimeoutMillis = atLeastOne(timing.connectTimeoutMillis);
    timing.senderSleepMillis = atLeastOne(timing.senderSleepMillis);
    timing.lingerMillis = timing.lingerMillis < 0 ? 0 : timing.lingerMillis;
    std::snprintf(address_, sizeof(address_), "%s", config.address);
    listening_ = address.host[0] == '\0';

    if (!ring_.init(config.bufferSize)) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                  "The buffer size of the network part must be from %zu to %zu bytes (and fit the memory)",
                  NetRing::MIN_CAPACITY, NetRing::MAX_CAPACITY);
        return false;
    }

    if (listening_ && !listener_.listen(address_, error)) {
        ring_.release();
        return false;
    }

    storeRelease(&stopping_, 0);
    storeRelease(&sleeping_, 0);
    storeRelease(&state_, static_cast<std::int32_t>(NetPartState::NO_CONNECTION));
    storeRelease(&accepting_, 1);
    closing_ = false;
    lingerDone_ = false;
    busy_ = false;
    offered_ = nullptr;
    active_ = nullptr;
    acceptSlot_ = 0;
    lastError_.clear();
    sent_ = 0;
    droppedNoConnection_ = 0;
    droppedPressure_ = 0;
    filtered_ = 0;
    reconnects_ = 0;
    conflated_ = 0;
    conflationTableSize_ = 0;
    storeRelease(&pressure_, 0);
    pressureStart_ = 0;
    opened_ = true;

    if (!sender_.start(&NetPart::senderEntry, this, error) ||
        (listening_ && !acceptor_.start(&NetPart::acceptorEntry, this, error))) {
        // The threads that did start end first, then the part is closed as after close().
        storeRelease(&accepting_, 0);
        stopThreads();
        ring_.release();
        listener_.close();
        opened_ = false;
        return false;
    }

    return true;
}

void NetPart::stopThreads() {
    {
        Lock lock(mutex_);
        storeRelease(&stopping_, 1);

        if (active_ != nullptr) {
            active_->shutdown();
        }

        condition_.notifyAll();
    }

    if (listening_) {
        listener_.shutdown();
    }

    acceptor_.join();
    sender_.join();
}

std::size_t NetPart::discardRing() {
    const std::size_t count = ring_.discard();

    if (count > 0) {
        addCounter(&droppedNoConnection_, count);
    }

    return count;
}

void NetPart::dropConflation() {
    // The sender's table is empty between its rounds; this is the end of a connection or of the part. The caller's
    // table is swapped out under the lock and cleared outside it, so that a large one does not hold up a caller.
    std::size_t count = draining_.size();
    draining_.clear();

    {
        Lock lock(conflationMutex_);
        count += conflation_.size();
        conflation_.swap(draining_);
        storeRelease(&pressure_, 0);
    }

    draining_.clear();

    if (count > 0) {
        addCounter(&droppedNoConnection_, count);
        addCounter(&conflationTableSize_, std::uint64_t{0} - count);
    }
}

void NetPart::close() {
    if (opened_) {
        close(monotonicMillis() + config_.timing.lingerMillis);
    }
}

void NetPart::close(std::int64_t lingerDeadline) {
    if (!opened_) {
        return;
    }

    storeRelease(&accepting_, 0);

    if (state() == NetPartState::STREAMING) {
        // The linger: the sender sends what the ring holds, and says when it is empty or the connection has ended. A
        // connection whose peer does not read keeps the sender in its write, and the time ends it.
        const std::int64_t deadline = lingerDeadline;
        Lock lock(mutex_);
        closing_ = true;
        condition_.notifyAll();

        while (!lingerDone_ && state() == NetPartState::STREAMING) {
            const std::int64_t left = deadline - monotonicMillis();

            if (left <= 0) {
                break;
            }

            condition_.waitFor(mutex_, left < WAIT_SLICE_MILLIS ? left : WAIT_SLICE_MILLIS);
        }
    }

    stopThreads();
    // The threads are gone: the caller takes the consumer's side of the ring for what is left.
    discardRing();
    dropConflation();
    ring_.release();
    conflation_.release();
    draining_.release();
    listener_.close();
    slots_[0].close();
    slots_[1].close();
    connection_.socket.close();
    connection_.changes.clear();
    setState(NetPartState::NO_CONNECTION);
    opened_ = false;
}

bool NetPart::sleepFor(std::int64_t millis) {
    const std::int64_t deadline = monotonicMillis() + millis;
    Lock lock(mutex_);

    while (!stopping()) {
        const std::int64_t left = deadline - monotonicMillis();

        if (left <= 0) {
            return true;
        }

        condition_.waitFor(mutex_, left);
    }

    return false;
}

void NetPart::senderMain() {
    const NetPartTiming &timing = config_.timing;
    std::int64_t delay = timing.reconnectFirstMillis;
    bool everConnected = false;

    while (!stopping()) {
        NetSocket *socket = listening_ ? waitForConsumer() : connectOnce();
        bool streamed = false;

        if (socket != nullptr) {
            if (everConnected) {
                addCounter(&reconnects_, 1);
            }

            everConnected = true;
            streamed = serve(*socket);
            release(*socket);
        }

        if (listening_ || stopping()) {
            continue;
        }

        // A connection that streamed starts the backoff over.
        if (streamed) {
            delay = timing.reconnectFirstMillis;
        }

        if (!sleepFor(delay)) {
            break;
        }

        delay = delay * 2 > timing.reconnectMaxMillis ? timing.reconnectMaxMillis : delay * 2;
    }
}

NetSocket *NetPart::connectOnce() {
    NetSocket &socket = connection_.socket;

    {
        Lock lock(mutex_);

        if (stopping()) {
            return nullptr;
        }

        active_ = &socket;
    }

    // close() may shut the socket down from now on, which ends the attempt.
    Error error;
    if (socket.connect(address_, socketTimeout(config_.timing.connectTimeoutMillis), error)) {
        return &socket;
    }

    Lock lock(mutex_);
    active_ = nullptr;
    socket.close();

    if (!stopping()) {
        lastError_ = error;
    }

    return nullptr;
}

NetSocket *NetPart::waitForConsumer() {
    Lock lock(mutex_);

    while (offered_ == nullptr) {
        if (stopping()) {
            return nullptr;
        }

        condition_.waitFor(mutex_, WAIT_SLICE_MILLIS);
    }

    NetSocket *socket = offered_;
    offered_ = nullptr;
    return socket;
}

void NetPart::release(NetSocket &socket) {
    Lock lock(mutex_);
    active_ = nullptr;
    socket.close();
    busy_ = false;
    condition_.notifyAll();
}

void NetPart::acceptorMain() {
    while (!stopping()) {
        NetSocket &slot = slots_[acceptSlot_];
        Error error;
        const NetResult result = listener_.accept(slot, WAIT_SLICE_MILLIS, error);

        if (result == NetResult::TIMEOUT) {
            continue;
        }

        if (result != NetResult::OK) {
            // CLOSED is the end of the part. FAILED is a listener that is broken for good: no consumer will come, and
            // the part keeps its state and its error.
            if (!stopping()) {
                setError(error);
            }

            return;
        }

        Lock lock(mutex_);

        if (stopping() || busy_) {
            // A second consumer is refused: it is accepted and closed at once, and the first one is not disturbed.
            slot.close();
            continue;
        }

        busy_ = true;
        offered_ = &slot;
        active_ = &slot;
        acceptSlot_ = 1 - acceptSlot_;
        condition_.notifyAll();
    }
}

bool NetPart::serve(NetSocket &socket) {
    Outcome outcome;

    {
        Lock lock(mutex_);
        connection_.described = false;
        connection_.acceptsData = false;
        connection_.hasEventFlags = false;
        connection_.receiverDone = false;
        connection_.changes.clear();
        connection_.current = &socket;
        lingerDone_ = false;
    }

    setState(NetPartState::HANDSHAKE);
    // A record that raced with the end of the last connection (the caller saw the state STREAMING) is not for this one.
    discardRing();
    dropConflation();
    Error error;

    if (connection_.receiver.start(&NetPart::receiverEntry, this, error)) {
        session(socket, outcome);
    } else {
        setError(error);
    }

    // The state goes first, then what the ring holds is dropped, so that nothing new gets in after the discard.
    setState(outcome.rejected ? NetPartState::PEER_REJECTS : NetPartState::NO_CONNECTION);

    {
        // A close() that lingers waits no more: the connection is gone.
        Lock lock(mutex_);
        lingerDone_ = true;
        condition_.notifyAll();
    }

    socket.shutdown();
    connection_.receiver.join();
    discardRing();
    dropConflation();
    return outcome.streamed;
}

void NetPart::session(NetSocket &socket, Outcome &outcome) {
    bool acceptsData = false;
    bool hasEventFlags = false;

    {
        // The bytes of the peer keep the silence timeout of the receiver away, so the handshake has a deadline of its
        // own: a peer that sends heartbeats and never describes itself does not hold the connection.
        const std::int64_t deadline = monotonicMillis() + config_.timing.handshakeTimeoutMillis;
        Lock lock(mutex_);

        while (!stopping() && !connection_.described && !connection_.receiverDone) {
            const std::int64_t left = deadline - monotonicMillis();

            if (left <= 0) {
                Error error;
                error.set(DXFG_V4_TAPE_ERROR_IO, "The peer did not describe itself in %lld ms",
                          static_cast<long long>(config_.timing.handshakeTimeoutMillis));
                lastError_ = error;
                return;
            }

            condition_.waitFor(mutex_, left < WAIT_SLICE_MILLIS ? left : WAIT_SLICE_MILLIS);
        }

        if (stopping() || !connection_.described) {
            return;
        }

        acceptsData = connection_.acceptsData;
        hasEventFlags = connection_.hasEventFlags;
    }

    if (!acceptsData) {
        // QD closes a connection whose peer sends it data that it does not receive, so there is nothing to try.
        outcome.rejected = true;
        Error error;
        error.set(DXFG_V4_TAPE_ERROR_IO, "The peer does not receive RAW_DATA, so the part sends it nothing");
        setError(error);
        return;
    }

    outcome.streamed = true;
    stream(socket, hasEventFlags ? "hs" : "");
}

void NetPart::stream(NetSocket &socket, const char *opt) {
    const NetPartTiming &timing = config_.timing;
    SendBuffer out;
    BinaryEncoder encoder;
    BinaryEncoder::Config encoderConfig;
    encoderConfig.network = true;
    encoderConfig.opt = opt;
    encoderConfig.records = config_.records;
    encoderConfig.recordCount = config_.recordCount;
    encoderConfig.output.context = &out;
    encoderConfig.output.write = &SendBuffer::write;
    Error error;
    QtpSubscriptions table(config_.maxSubscriptions);
    table.setByteLimit(config_.maxSubscriptionBytes);
    SubscriptionBatch changes;

    // The records that the sender took from the ring and has not counted yet: those in a write to come, and those that
    // it filtered in the round. Whatever ends the connection counts them, so that every record that push() took is
    // counted once.
    struct Uncounted {
        NetPart &part;
        std::uint64_t unflushed = 0;
        std::uint64_t filtered = 0;

        void countFiltered() {
            if (filtered > 0) {
                addCounter(&part.filtered_, filtered);
                filtered = 0;
            }
        }

        ~Uncounted() {
            countFiltered();

            if (unflushed > 0) {
                addCounter(&part.droppedNoConnection_, unflushed);
            }
        }
    } uncounted{*this};

    std::uint64_t &unflushedRecords = uncounted.unflushed;
    std::int64_t lastSend = 0;
    std::int64_t period = timing.heartbeatFirstMillis;

    // Sends what the encoder composed; the data of the part leaves as soon as it is composed, one write for a round.
    const auto flush = [&]() -> bool {
        if (out.failed) {
            error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the data of the network part");
            return false;
        }

        if (out.bytes.empty()) {
            return true;
        }

        // A peer that does not read (its window stays full) gets the time that a silent peer gets.
        const NetResult result = socket.send(out.bytes.data(), out.bytes.size(),
                                             socketTimeout(timing.silenceTimeoutMillis), error);
        out.bytes.clear();

        if (result == NetResult::TIMEOUT) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The peer took no data for %lld ms",
                      static_cast<long long>(timing.silenceTimeoutMillis));
        }

        if (result != NetResult::OK) {
            return false;
        }

        lastSend = monotonicMillis();
        period = timing.heartbeatFirstMillis;

        if (unflushedRecords > 0) {
            addCounter(&sent_, unflushedRecords);
            unflushedRecords = 0;
        }

        return true;
    };

    // A failure: the error is the reason, unless the part is closing (the shutdown of the socket is the reason then).
    const auto fail = [&]() {
        if (!stopping() && error.code != 0) {
            setError(error);
        }
    };

    if (!encoder.init(encoderConfig, error)) {
        fail();
        return;
    }

    // The header goes first, so that the peer learns what the part receives and sends its subscriptions.
    encoder.writeNetworkHeader();

    if (!flush()) {
        fail();
        return;
    }

    setState(NetPartState::STREAMING);

    for (;;) {
        if (stopping()) {
            return;
        }

        bool closing = false;
        bool lost = false;

        {
            Lock lock(mutex_);
            closing = closing_;
            lost = connection_.receiverDone;

            if (!connection_.changes.empty()) {
                changes = std::move(connection_.changes);
            }
        }

        if (!changes.empty()) {
            if (!table.apply(changes)) {
                if (table.failure() == QtpSubscriptions::Failure::LIMIT) {
                    error.set(DXFG_V4_TAPE_ERROR_IO, "The peer subscribed to more than %zu symbols",
                              config_.maxSubscriptions);
                } else if (table.failure() == QtpSubscriptions::Failure::BYTE_LIMIT) {
                    error.set(DXFG_V4_TAPE_ERROR_IO, "The symbols that the peer subscribed to take more than %zu bytes",
                              config_.maxSubscriptionBytes);
                } else {
                    error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the subscriptions of the peer");
                }

                fail();
                return;
            }

            changes.clear();
        }

        if (lost) {
            // The receiver says why in lastError().
            return;
        }

        // Drain the ring: filter, encode, send.
        for (std::size_t count = 0; count < MAX_ROUND_RECORDS; count++) {
            std::size_t size = 0;
            const unsigned char *frame = ring_.peek(size);

            if (frame == nullptr) {
                break;
            }

            EncodedRecord record;

            if (readFrame(frame, size, record)) {
                if (!table.isSubscribed(record.record, record.cipher, record.symbol, record.symbolSize)) {
                    uncounted.filtered++;
                } else if (encoder.writeRecord(record)) {
                    unflushedRecords++;
                } else {
                    error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a record of the network part");
                    fail();
                    return;
                }
            }

            ring_.pop();

            if (out.bytes.size() >= SEND_THRESHOLD && !flush()) {
                fail();
                return;
            }
        }

        // The table of the pressure: once the sender has taken the records that the ring held when the pressure started
        // (the older values of the keys of the table), it takes the table and sends it after them. The ring takes only
        // records that are not conflatable after that, so a ring that they keep busy does not hold the table back.
        if (loadRelaxed(&pressure_) != 0) {
            {
                Lock lock(conflationMutex_);

                if (pressure_ != 0 && ring_.poppedCount() >= pressureStart_) {
                    if (!conflation_.empty()) {
                        conflation_.swap(draining_);
                    } else if (!ring_.isPastHalf()) {
                        storeRelease(&pressure_, 0);
                    }
                }
            }

            const std::size_t total = draining_.size();
            std::size_t taken = 0;
            bool failed = false;
            std::size_t cursor = 0;
            NetConflation::Entry entry;

            while (!failed && draining_.next(cursor, entry)) {
                EncodedRecord record;

                if (readFrame(entry.value, entry.valueSize, record)) {
                    if (!table.isSubscribed(record.record, record.cipher, record.symbol, record.symbolSize)) {
                        uncounted.filtered++;
                    } else if (encoder.writeRecord(record)) {
                        unflushedRecords++;
                    } else {
                        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for a record of the network part");
                        failed = true;
                        break;
                    }
                }

                taken++;
                failed = out.bytes.size() >= SEND_THRESHOLD && !flush();
            }

            if (total > 0) {
                draining_.clear();
                addCounter(&conflationTableSize_, std::uint64_t{0} - total);
            }

            if (failed) {
                // What the sender did not take is dropped with the connection; what it took is counted by `uncounted`.
                if (total > taken) {
                    addCounter(&droppedNoConnection_, total - taken);
                }

                fail();
                return;
            }
        }

        uncounted.countFiltered();
        encoder.endBatch();

        if (!flush()) {
            fail();
            return;
        }

        // The sender has more to do while the ring holds records or the pressure lasts: it ends the pressure itself.
        const bool ringEmpty = ring_.usedBytes() == 0;
        const bool idle = ringEmpty && loadRelaxed(&pressure_) == 0;

        if (closing && idle) {
            Lock lock(mutex_);
            lingerDone_ = true;
            condition_.notifyAll();
        }

        // The heartbeat: an empty message, sent when nothing else went out for a period (QD's own are timed, which the
        // peer needs no more than to see bytes).
        std::int64_t now = monotonicMillis();

        if (now - lastSend >= period) {
            const unsigned char heartbeat = 0;
            const std::int64_t lengthened = period * 2 > timing.heartbeatMaxMillis ? timing.heartbeatMaxMillis : period * 2;

            if (!out.bytes.append(&heartbeat, 1) || !flush()) {
                fail();
                return;
            }

            // flush() starts the period over, as it does for data; a heartbeat lengthens it, as QD's do.
            period = lengthened;
        }

        if (!idle) {
            continue;
        }

        now = monotonicMillis();
        const std::int64_t untilHeartbeat = lastSend + period - now;
        const std::int64_t wait = atLeastOne(untilHeartbeat < timing.senderSleepMillis ? untilHeartbeat
                                                                                         : timing.senderSleepMillis);
        Lock lock(mutex_);
        storeRelease(&sleeping_, 1);
        fullFence();

        // The caller wakes a sleeper at the end of a batch (wake()): the records written before it are seen by this
        // check, or the caller sees sleeping_ and wakes the wait under the mutex. A close() that came after the read of
        // closing_ above is seen here too: its linger is answered first.
        if (ring_.usedBytes() == 0 && loadRelaxed(&pressure_) == 0 && !connection_.receiverDone &&
            connection_.changes.empty() && !(closing_ && !lingerDone_) && !stopping()) {
            condition_.waitFor(mutex_, wait);
        }

        storeRelease(&sleeping_, 0);
    }
}

void NetPart::receiverMain() {
    NetSocket &socket = *connection_.current;
    const std::int64_t silence = config_.timing.silenceTimeoutMillis;
    QtpInbound inbound(config_.records, config_.recordCount, qtp::DEFAULT_MAX_MESSAGE_SIZE,
                       NetPartConfig::MAX_CHANGES_PER_READ);
    QtpEvents events;
    RawArray<unsigned char> buffer;
    Error error;
    bool report = false;

    if (!buffer.resize(RECEIVE_BUFFER_SIZE)) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory to read from the peer");
        report = true;
    }

    std::int64_t lastReceive = monotonicMillis();

    while (!report) {
        const std::int64_t left = silence - (monotonicMillis() - lastReceive);

        if (left <= 0) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The peer was silent for %lld ms", static_cast<long long>(silence));
            report = true;
            break;
        }

        std::size_t received = 0;
        const NetResult result = socket.receive(buffer.data(), buffer.size(), received,
                                                static_cast<std::int32_t>(left < RECEIVE_SLICE_MILLIS ? left
                                                                                                      : RECEIVE_SLICE_MILLIS),
                                                error);

        if (result == NetResult::TIMEOUT) {
            continue;
        }

        if (result != NetResult::OK) {
            // The peer closed the connection, or the sender shut it down: the part says nothing more of it. A failure
            // of the system is the reason to report.
            report = result == NetResult::FAILED;
            break;
        }

        lastReceive = monotonicMillis();
        events.clear();

        if (!inbound.feed(buffer.data(), received, events, error)) {
            report = true;
            break;
        }

        if (!events.protocolChanged && events.changes.empty()) {
            continue;
        }

        Lock lock(mutex_);

        if (events.protocolChanged && !connection_.described) {
            connection_.described = true;
            connection_.acceptsData = inbound.peer().acceptsData;
            connection_.hasEventFlags = inbound.peer().hasEventFlags;
        }

        if (connection_.changes.size() + events.changes.size() > config_.maxPendingChanges) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The peer subscribed faster than the part took the subscriptions (more than "
                                             "%zu changes wait)",
                      config_.maxPendingChanges);
            report = true;
            break;
        }

        if (connection_.changes.byteSize() + events.changes.byteSize() > config_.maxPendingBytes) {
            error.set(DXFG_V4_TAPE_ERROR_IO, "The peer subscribed faster than the part took the subscriptions (more than "
                                             "%zu bytes of symbols wait)",
                      config_.maxPendingBytes);
            report = true;
            break;
        }

        if (connection_.changes.empty()) {
            connection_.changes = std::move(events.changes);
        } else {
            for (std::size_t i = 0; i < events.changes.size(); i++) {
                const SubscriptionChange &change = events.changes[i];

                if (!connection_.changes.add(change.record, change.contract, change.add, change.cipher,
                                             events.changes.symbolOf(change), change.symbolSize)) {
                    error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the subscriptions of the peer");
                    report = true;
                    break;
                }
            }

            if (report) {
                break;
            }
        }

        condition_.notifyAll();
    }

    {
        Lock lock(mutex_);
        connection_.receiverDone = true;

        if (report && !stopping()) {
            lastError_ = error;
        }

        condition_.notifyAll();
    }

    // The sender may be in a write to a peer that has gone: this wakes it.
    socket.shutdown();
}

#endif // DXFG_TAPE_NO_NETWORK

} // namespace dxfg::tape
