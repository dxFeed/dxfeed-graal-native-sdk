// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// A fake QD peer for the tests of the network parts (net_part_test.cpp) and of the writers that have them
// (qtp_writer_test.cpp): a small QD endpoint of the test, a NetSocket that speaks the messages of qtp_session.hpp (the
// peer's description, its records and its subscriptions) and reads what a part sends with the framing of QD and the
// parser of qtp_session.hpp. Every wait is a wait until a condition with a deadline.

#ifndef DXFG_TAPE_TEST_NET_PEER_HPP
#define DXFG_TAPE_TEST_NET_PEER_HPP

#include <doctest.h>

#include "encoding.hpp"
#include "net_part.hpp"
#include "net_socket.hpp"
#include "qd_constants.hpp"
#include "qtp_session.hpp"
#include "scheme.hpp"

#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace dxfg::tape::test::peer {

namespace enc = encoding;

using Bytes = std::vector<unsigned char>;
using Clock = std::chrono::steady_clock;

inline constexpr int WAIT_MILLIS = 10000;
// The peer ids of the records, as the fake peer numbers them (not the numbers of the local scheme).
inline constexpr int PEER_QUOTE = 7;

inline std::int64_t nowMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

// Calls the condition until it holds or the time is out; true when it held.
inline bool waitUntil(const std::function<bool()> &condition, int millis = WAIT_MILLIS) {
    const std::int64_t deadline = nowMillis() + millis;

    while (!condition()) {
        if (nowMillis() >= deadline) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return true;
}

// The times of the tests: a part that heartbeats, reconnects and gives up in tens of milliseconds.
inline NetPartTiming fastTiming() {
    NetPartTiming timing;
    timing.heartbeatFirstMillis = 20;
    timing.heartbeatMaxMillis = 80;
    timing.silenceTimeoutMillis = 20000;
    timing.reconnectFirstMillis = 30;
    timing.reconnectMaxMillis = 120;
    timing.connectTimeoutMillis = 2000;
    timing.senderSleepMillis = 1;
    timing.lingerMillis = 300;
    return timing;
}

// ---- the bytes of the peer ----

inline void addCompact(Bytes &bytes, std::int64_t value) {
    unsigned char buffer[enc::MAX_COMPACT_LONG];
    bytes.insert(bytes.end(), buffer, enc::putCompactLong(buffer, value));
}

inline void addText(Bytes &bytes, const std::string &text) {
    addCompact(bytes, static_cast<std::int64_t>(text.size()));
    bytes.insert(bytes.end(), text.begin(), text.end());
}

inline Bytes frame(std::int64_t type, const Bytes &payload) {
    Bytes body;
    addCompact(body, type);
    body.insert(body.end(), payload.begin(), payload.end());
    Bytes message;
    addCompact(message, static_cast<std::int64_t>(body.size()));
    message.insert(message.end(), body.begin(), body.end());
    return message;
}

using MessageList = std::vector<std::pair<int, const char *>>;

inline Bytes describeProtocol(const char *opt, const MessageList &sends, const MessageList &receives) {
    Bytes payload = {'D', 'X', 'P', '3'};
    addCompact(payload, 2);
    addText(payload, "type");
    addText(payload, "qtp");
    addText(payload, "opt");
    addText(payload, opt);

    for (const MessageList *list : {&sends, &receives}) {
        addCompact(payload, static_cast<std::int64_t>(list->size()));

        for (const auto &message : *list) {
            addCompact(payload, message.first);
            addText(payload, message.second);
            addCompact(payload, 0);
        }
    }

    return frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, payload);
}

// A QD distributor: it sends subscriptions and receives data, RAW_DATA included.
inline Bytes distributor(const char *opt = "hs") {
    return describeProtocol(opt, {{11, "TICKER_ADD_SUBSCRIPTION"}, {12, "TICKER_REMOVE_SUBSCRIPTION"}},
                            {{10, "TICKER_DATA"}, {15, "STREAM_DATA"}, {20, "HISTORY_DATA"}, {5, "RAW_DATA"}});
}

// A peer that receives no RAW_DATA.
inline Bytes pickyDistributor() {
    return describeProtocol("hs", {{11, "TICKER_ADD_SUBSCRIPTION"}}, {{10, "TICKER_DATA"}});
}

inline Bytes describeRecords() {
    Bytes payload;
    addCompact(payload, PEER_QUOTE);
    addText(payload, "Quote");
    addCompact(payload, 0);
    return frame(qtp::MESSAGE_DESCRIBE_RECORDS, payload);
}

inline Bytes tickerSubscription(const std::vector<std::string> &symbols, bool add = true) {
    Bytes payload;

    for (const std::string &symbol : symbols) {
        const std::int32_t cipher = enc::pentaCipher(symbol.data(), symbol.size());
        REQUIRE(cipher != 0);
        unsigned char buffer[enc::MAX_PENTA];
        payload.insert(payload.end(), buffer, enc::putPenta(buffer, cipher));
        addCompact(payload, PEER_QUOTE);
    }

    return frame(add ? qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION : qtp::MESSAGE_TICKER_REMOVE_SUBSCRIPTION, payload);
}

// A subscription to symbols in their string form (FC, the length in bytes, the UTF-8 bytes): long ones, no cipher.
inline Bytes stringSubscription(const std::vector<std::string> &symbols) {
    Bytes payload;

    for (const std::string &symbol : symbols) {
        REQUIRE(enc::pentaCipher(symbol.data(), symbol.size()) == 0);
        payload.push_back(0xFC);
        addCompact(payload, static_cast<std::int64_t>(symbol.size()));
        payload.insert(payload.end(), symbol.begin(), symbol.end());
        addCompact(payload, PEER_QUOTE);
    }

    return frame(qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION, payload);
}

// A long symbol that no cipher holds, told apart by its number.
inline std::string longSymbol(int number, std::size_t size = 300) {
    std::string symbol = "LONG/" + std::to_string(number) + "/";
    symbol.resize(size, 'X');
    return symbol;
}

inline std::int32_t quoteIndex() {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, "Quote") == 0) {
            return i;
        }
    }

    FAIL("No record Quote");
    return -1;
}

// The records of the scheme with none conflatable, as records built at run time are: a part with them drops every record
// that does not fit its ring, as it did before the conflation.
inline const scheme::Record *dropOnlyRecords() {
    static const std::vector<scheme::Record> records = [] {
        std::vector<scheme::Record> copy(scheme::RECORDS, scheme::RECORDS + scheme::RECORD_COUNT);

        for (scheme::Record &record : copy) {
            record.conflatable = false;
        }

        return copy;
    }();

    return records.data();
}

// The sequence that a Quote of the fake peer carries in its last SEQUENCE_FIELDS fields, 6 bits in each (a compact
// number of one byte): from 0 to MAX_SEQUENCE.
constexpr int SEQUENCE_FIELDS = 3;
constexpr int MAX_SEQUENCE = (1 << (6 * SEQUENCE_FIELDS)) - 1;

// A Quote for the part whose fields are one byte each, zero but the last ones, which hold the sequence: the fake peer
// reads the sequence back to tell the records apart.
struct QuoteSource {
    Bytes fields;
    EncodedRecord record;

    QuoteSource(const std::string &symbol, int sequence, std::int32_t eventFlags = 0, std::size_t extraBytes = 0) {
        const std::int32_t index = quoteIndex();
        const auto fieldCount = static_cast<std::size_t>(scheme::RECORDS[index].fieldCount);
        REQUIRE(fieldCount >= static_cast<std::size_t>(SEQUENCE_FIELDS));
        REQUIRE(sequence >= 0);
        REQUIRE(sequence <= MAX_SEQUENCE);
        fields.assign(fieldCount + extraBytes, 0);

        for (int i = 0; i < SEQUENCE_FIELDS; i++) {
            fields[fieldCount - 1 - static_cast<std::size_t>(i)] =
                static_cast<unsigned char>((sequence >> (6 * i)) & 0x3F);
        }

        record.record = index;
        record.eventFlags = eventFlags;
        record.cipher = enc::pentaCipher(symbol.data(), symbol.size());
        REQUIRE(record.cipher != 0);
        record.fields = fields.data();
        record.fieldsSize = fields.size();
    }
};

inline void pushQuote(NetPart &part, const std::string &symbol, int sequence, std::int32_t eventFlags = 0) {
    const QuoteSource source(symbol, sequence, eventFlags);
    part.push(source.record);
}

// ---- the peer ----

struct Received {
    std::string symbol;
    int sequence = 0;
    bool hasFlags = false;
    std::int32_t flags = 0;
    // The record came in the form of REMOVE_EVENT: its "Event..." fields and its time, the sequence not among them.
    bool removed = false;
};

// The connection of the fake peer: it reads what the part sends and keeps the messages.
struct Wire {
    NetSocket socket;
    QtpInbound inbound{scheme::RECORDS, scheme::RECORD_COUNT};
    QtpEvents events;
    Bytes pending;
    std::vector<Received> received;
    std::vector<std::int64_t> messageTypes;
    int heartbeats = 0;
    int recordDescriptions = 0;
    bool closed = false;
    bool protocolFailed = false;
    Error error;

    void reset() {
        socket.close();
        inbound.reset();
        pending.clear();
        received.clear();
        messageTypes.clear();
        heartbeats = 0;
        recordDescriptions = 0;
        closed = false;
        protocolFailed = false;
    }

    void send(const Bytes &bytes) {
        Error sendError;
        REQUIRE(socket.send(bytes.data(), bytes.size(), 5000, sendError) == NetResult::OK);
    }

    // Reads for at most `millis`; false once the part has closed the connection.
    bool pump(int millis) {
        if (closed) {
            return false;
        }

        unsigned char buffer[65536];
        std::size_t count = 0;
        const NetResult result = socket.receive(buffer, sizeof(buffer), count, millis, error);

        if (result == NetResult::TIMEOUT) {
            return true;
        }

        if (result != NetResult::OK) {
            closed = true;
            return false;
        }

        events.clear();

        if (!inbound.feed(buffer, count, events, error)) {
            protocolFailed = true;
        }

        pending.insert(pending.end(), buffer, buffer + count);
        parse();
        return true;
    }

    // Pumps until the condition holds, the connection closes or the time is out; whether the condition held.
    bool waitFor(const std::function<bool()> &condition, int millis = WAIT_MILLIS) {
        const std::int64_t deadline = nowMillis() + millis;

        while (!condition()) {
            if (nowMillis() >= deadline || !pump(5)) {
                return condition();
            }
        }

        return true;
    }

    bool waitClosed(int millis = WAIT_MILLIS) {
        const std::int64_t deadline = nowMillis() + millis;

        while (!closed && nowMillis() < deadline) {
            pump(5);
        }

        return closed;
    }

    bool hasSymbol(const std::string &symbol) const {
        for (const Received &item : received) {
            if (item.symbol == symbol) {
                return true;
            }
        }

        return false;
    }

    int dataMessages() const {
        int count = 0;

        for (const std::int64_t type : messageTypes) {
            count += type == qtp::MESSAGE_RAW_DATA ? 1 : 0;
        }

        return count;
    }

  private:
    void parse() {
        std::size_t offset = 0;

        while (offset < pending.size()) {
            const unsigned char *start = pending.data() + offset;
            const unsigned char *end = pending.data() + pending.size();
            const unsigned char *p = start;
            std::int64_t length = 0;

            if (!enc::getCompactLong(p, end, length) || length > end - p) {
                break;
            }

            if (length == 0) {
                heartbeats++;
                offset += static_cast<std::size_t>(p - start);
                continue;
            }

            const unsigned char *bodyEnd = p + length;
            std::int64_t type = 0;
            REQUIRE(enc::getCompactLong(p, bodyEnd, type));
            messageTypes.push_back(type);

            if (type == qtp::MESSAGE_RAW_DATA) {
                readData(p, bodyEnd);
            } else if (type == qtp::MESSAGE_DESCRIBE_RECORDS) {
                recordDescriptions++;
            }

            offset += static_cast<std::size_t>(bodyEnd - start);
        }

        pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(offset));
    }

    // The records of a data message: the symbol (with the flags in front), the record, and the one byte fields, or the
    // form of REMOVE_EVENT.
    void readData(const unsigned char *p, const unsigned char *end) {
        std::int32_t mru = enc::INITIAL_MRU_EVENT_FLAGS;
        std::string last;

        while (p < end) {
            enc::SymbolToken token;
            const char *failure = enc::getSymbol(p, end, mru, token);
            REQUIRE(failure == nullptr);

            if (token.kind == enc::SymbolKind::PENTA) {
                char chars[8];
                std::size_t size = 0;
                REQUIRE(enc::pentaToChars(token.penta, chars, size));
                last.assign(chars, size);
            } else {
                REQUIRE(token.kind == enc::SymbolKind::REPEAT);
            }

            std::int32_t qdId = 0;
            REQUIRE(enc::getCompactInt(p, end, qdId));
            const scheme::Record &record = scheme::RECORDS[quoteIndex()];
            REQUIRE(qdId == record.qdId);
            Received item;
            item.symbol = last;
            item.hasFlags = token.hasEventFlags;
            item.flags = token.eventFlags;

            if (token.hasEventFlags && (token.eventFlags & qd::REMOVE_EVENT) != 0) {
                REQUIRE(end - p >= record.eventFieldCount);
                p += record.eventFieldCount;
                std::int64_t time = 0;
                REQUIRE(enc::getCompactLong(p, end, time));
                item.removed = true;
                received.push_back(item);
                continue;
            }

            REQUIRE(end - p >= record.fieldCount);

            for (int i = SEQUENCE_FIELDS; i > 0; i--) {
                item.sequence = item.sequence << 6 | p[record.fieldCount - i];
            }

            received.push_back(item);
            p += record.fieldCount;
        }
    }
};

// A fake hub that the part connects to: it listens on loopback, the part connects, the peer accepts.
struct HubRig {
    NetSocket listener;
    std::string address;
    NetPart part;
    Wire wire;

    explicit HubRig(NetPartConfig config = NetPartConfig(), bool openPart = true,
                    const NetPartTiming &timing = fastTiming()) {
        Error error;
        REQUIRE(listener.listen("127.0.0.1:0", error));
        address = "127.0.0.1:" + std::to_string(listener.port());
        config.address = address.c_str();
        config.timing = timing;

        if (openPart) {
            REQUIRE(part.open(config, error));
        }
    }

    // The records pushed through the rig, to tell when the sender has counted all of them.
    std::uint64_t pushed = 0;

    void push(const std::string &symbol, int sequence, std::int32_t eventFlags = 0) {
        pushQuote(part, symbol, sequence, eventFlags);
        pushed++;
    }

    // Waits until every record pushed through the rig is counted as sent or filtered: the sender counts after it
    // writes.
    void settle() {
        REQUIRE(waitUntil([&] {
            const NetPartCounters counters = part.counters();
            return counters.sent + counters.filtered == pushed;
        }));
    }

    // Accepts the next connection of the part into the wire (a new wire state).
    bool accept(int millis = WAIT_MILLIS) {
        wire.reset();
        const std::int64_t deadline = nowMillis() + millis;
        Error error;

        while (nowMillis() < deadline) {
            if (listener.accept(wire.socket, 50, error) == NetResult::OK) {
                return true;
            }
        }

        return false;
    }

    // The peer speaks: its description and its records, then the part streams.
    void greet(const char *opt = "hs") {
        wire.send(distributor(opt));
        wire.send(describeRecords());
        REQUIRE(waitUntil([&] {
            return part.state() == NetPartState::STREAMING;
        }));
    }

    // Subscribes to the symbols and waits until the part applied it: records of the first symbol are pushed until one
    // comes through, then a marker behind them is awaited, so that nothing in flight is left. The records that the
    // filter held back count as filtered.
    void subscribe(const std::vector<std::string> &symbols) {
        wire.send(tickerSubscription(symbols));
        int sequence = 0;
        REQUIRE(wire.waitFor([&] {
            push(symbols[0], (sequence++) & 0x3F);
            part.endBatch();
            return !wire.received.empty();
        }));
        push(symbols[0], 63);
        part.endBatch();
        REQUIRE(wire.waitFor([&] {
            return !wire.received.empty() && wire.received.back().sequence == 63;
        }));
        settle();
        wire.received.clear();
    }
};

// A part that listens: the peer connects to it.
struct ListeningRig {
    NetPart part;
    std::string address;

    explicit ListeningRig(NetPartConfig config = NetPartConfig(), const NetPartTiming &timing = fastTiming()) {
        Error error;
        config.address = ":0";
        config.timing = timing;
        REQUIRE(part.open(config, error));
        address = "127.0.0.1:" + std::to_string(part.port());
    }

    bool connect(NetSocket &socket) {
        Error error;
        return socket.connect(address.c_str(), 5000, error);
    }
};

// Every record that push() took is counted once: sent, filtered, conflated (replaced by a newer one of its key), or
// dropped for one reason or the other.
inline std::uint64_t countedRecords(const NetPartCounters &counters) {
    return counters.sent + counters.filtered + counters.conflated + counters.droppedNoConnection +
           counters.droppedPressure;
}

// Subscribes the peer to every symbol of the Quote.
inline void subscribeToEverything(Wire &wire) {
    Bytes payload;
    unsigned char buffer[enc::MAX_PENTA];
    payload.insert(payload.end(), buffer, enc::putPenta(buffer, enc::wildcardCipher()));
    addCompact(payload, PEER_QUOTE);
    wire.send(frame(qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION, payload));
}

} // namespace dxfg::tape::test::peer

#endif // DXFG_TAPE_TEST_NET_PEER_HPP
