// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The network part of the writer (net_part.hpp) against a fake peer: a small QD endpoint of the test, a NetSocket that
// speaks the messages of qtp_session.hpp (the peer's description, its records and its subscriptions) and reads what the
// part sends with the framing of QD and the parser of qtp_session.hpp. The times of the part are shortened through its
// timing seam, and every wait is a wait until a condition with a deadline.

#include <doctest.h>

#include "encoding.hpp"
#include "net_part.hpp"
#include "net_socket.hpp"
#include "qtp_session.hpp"
#include "scheme.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace dxfg::tape::test {

namespace {

namespace enc = encoding;

using Bytes = std::vector<unsigned char>;
using Clock = std::chrono::steady_clock;

constexpr int WAIT_MILLIS = 10000;
// The peer ids of the records, as the fake peer numbers them (not the numbers of the local scheme).
constexpr int PEER_QUOTE = 7;

std::int64_t nowMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

// Calls the condition until it holds or the time is out; true when it held.
bool waitUntil(const std::function<bool()> &condition, int millis = WAIT_MILLIS) {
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
NetPartTiming fastTiming() {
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

void addCompact(Bytes &bytes, std::int64_t value) {
    unsigned char buffer[enc::MAX_COMPACT_LONG];
    bytes.insert(bytes.end(), buffer, enc::putCompactLong(buffer, value));
}

void addText(Bytes &bytes, const std::string &text) {
    addCompact(bytes, static_cast<std::int64_t>(text.size()));
    bytes.insert(bytes.end(), text.begin(), text.end());
}

Bytes frame(std::int64_t type, const Bytes &payload) {
    Bytes body;
    addCompact(body, type);
    body.insert(body.end(), payload.begin(), payload.end());
    Bytes message;
    addCompact(message, static_cast<std::int64_t>(body.size()));
    message.insert(message.end(), body.begin(), body.end());
    return message;
}

using MessageList = std::vector<std::pair<int, const char *>>;

Bytes describeProtocol(const char *opt, const MessageList &sends, const MessageList &receives) {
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
Bytes distributor(const char *opt = "hs") {
    return describeProtocol(opt, {{11, "TICKER_ADD_SUBSCRIPTION"}, {12, "TICKER_REMOVE_SUBSCRIPTION"}},
                            {{10, "TICKER_DATA"}, {15, "STREAM_DATA"}, {20, "HISTORY_DATA"}, {5, "RAW_DATA"}});
}

// A peer that receives no RAW_DATA.
Bytes pickyDistributor() {
    return describeProtocol("hs", {{11, "TICKER_ADD_SUBSCRIPTION"}}, {{10, "TICKER_DATA"}});
}

Bytes describeRecords() {
    Bytes payload;
    addCompact(payload, PEER_QUOTE);
    addText(payload, "Quote");
    addCompact(payload, 0);
    return frame(qtp::MESSAGE_DESCRIBE_RECORDS, payload);
}

Bytes tickerSubscription(const std::vector<std::string> &symbols, bool add = true) {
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
Bytes stringSubscription(const std::vector<std::string> &symbols) {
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
std::string longSymbol(int number, std::size_t size = 300) {
    std::string symbol = "LONG/" + std::to_string(number) + "/";
    symbol.resize(size, 'X');
    return symbol;
}

std::int32_t quoteIndex() {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, "Quote") == 0) {
            return i;
        }
    }

    FAIL("No record Quote");
    return -1;
}

// A Quote for the part whose fields are one byte each, zero but the last, which holds the sequence (0 to 63): the fake
// peer reads the sequence back to tell the records apart.
struct QuoteSource {
    Bytes fields;
    EncodedRecord record;

    QuoteSource(const std::string &symbol, int sequence, std::int32_t eventFlags = 0, std::size_t extraBytes = 0) {
        const std::int32_t index = quoteIndex();
        fields.assign(static_cast<std::size_t>(scheme::RECORDS[index].fieldCount) + extraBytes, 0);
        fields[static_cast<std::size_t>(scheme::RECORDS[index].fieldCount) - 1] = static_cast<unsigned char>(sequence & 0x3F);
        record.record = index;
        record.eventFlags = eventFlags;
        record.cipher = enc::pentaCipher(symbol.data(), symbol.size());
        REQUIRE(record.cipher != 0);
        record.fields = fields.data();
        record.fieldsSize = fields.size();
    }
};

void pushQuote(NetPart &part, const std::string &symbol, int sequence, std::int32_t eventFlags = 0) {
    const QuoteSource source(symbol, sequence, eventFlags);
    part.push(source.record);
}

// ---- the peer ----

struct Received {
    std::string symbol;
    int sequence = 0;
    bool hasFlags = false;
    std::int32_t flags = 0;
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

    // The records of a data message: the symbol (with the flags in front), the record, and the one byte fields.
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
            REQUIRE(end - p >= record.fieldCount);
            Received item;
            item.symbol = last;
            item.sequence = p[record.fieldCount - 1];
            item.hasFlags = token.hasEventFlags;
            item.flags = token.eventFlags;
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

    // Waits until every record pushed through the rig is counted as sent or filtered: the sender counts after it writes.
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
        REQUIRE(waitUntil([&] { return part.state() == NetPartState::STREAMING; }));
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
        REQUIRE(wire.waitFor([&] { return !wire.received.empty() && wire.received.back().sequence == 63; }));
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

// Every record that push() took is counted once: sent, filtered, or dropped for one reason or the other.
std::uint64_t countedRecords(const NetPartCounters &counters) {
    return counters.sent + counters.filtered + counters.droppedNoConnection + counters.droppedPressure;
}

// Subscribes the peer to every symbol of the Quote.
void subscribeToEverything(Wire &wire) {
    Bytes payload;
    unsigned char buffer[enc::MAX_PENTA];
    payload.insert(payload.end(), buffer, enc::putPenta(buffer, enc::wildcardCipher()));
    addCompact(payload, PEER_QUOTE);
    wire.send(frame(qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION, payload));
}

} // namespace

// ---- the frame of the ring ----

TEST_CASE("part: the frame of a record in the ring is read back") {
    const QuoteSource quote("AAPL", 5, 4);
    unsigned char buffer[256];
    const std::size_t size = NetPart::writeFrame(quote.record, buffer);
    CHECK(size == NetPart::frameSize(quote.record));
    EncodedRecord back;
    REQUIRE(NetPart::readFrame(buffer, size, back));
    CHECK(back.record == quote.record.record);
    CHECK(back.eventFlags == 4);
    CHECK(back.cipher == quote.record.cipher);
    CHECK(back.symbolSize == 0);
    REQUIRE(back.fieldsSize == quote.fields.size());
    CHECK(std::memcmp(back.fields, quote.fields.data(), back.fieldsSize) == 0);

    // A symbol that has no cipher, and a time sequence.
    const unsigned char text[] = {0xFD, 0x05, 'h', 'e', 'l', 'l', 'o'};
    EncodedRecord named;
    named.record = 3;
    named.eventTimeSequence = 0x123456789ABLL;
    named.symbol = text;
    named.symbolSize = sizeof(text);
    named.fields = quote.fields.data();
    named.fieldsSize = quote.fields.size();
    const std::size_t namedSize = NetPart::writeFrame(named, buffer);
    REQUIRE(NetPart::readFrame(buffer, namedSize, back));
    CHECK(back.record == 3);
    CHECK(back.eventTimeSequence == 0x123456789ABLL);
    CHECK(back.cipher == 0);
    REQUIRE(back.symbolSize == sizeof(text));
    CHECK(std::memcmp(back.symbol, text, sizeof(text)) == 0);

    // A frame of another length is not valid.
    CHECK_FALSE(NetPart::readFrame(buffer, namedSize - 1, back));
    CHECK_FALSE(NetPart::readFrame(buffer, NetPart::FRAME_HEADER_SIZE - 1, back));
}

// ---- open and close ----

TEST_CASE("part: open fails for a bad address or buffer, and close is safe to repeat") {
    NetPart part;
    part.close(); // without open
    Error error;
    NetPartConfig config;
    config.address = "no-port-here";
    CHECK_FALSE(part.open(config, error));
    CHECK(error.message[0] != '\0');

    config.address = "127.0.0.1:9";
    config.bufferSize = 10;
    error.clear();
    CHECK_FALSE(part.open(config, error));
    CHECK(std::strstr(error.message, "buffer size") != nullptr);

    config.address = nullptr;
    config.bufferSize = NetPartConfig::DEFAULT_BUFFER_SIZE;
    CHECK_FALSE(part.open(config, error));

    config.address = ":0";
    config.timing = fastTiming();
    REQUIRE(part.open(config, error));
    CHECK(part.isListening());
    CHECK(part.port() > 0);
    // A part that is open cannot be opened again.
    CHECK_FALSE(part.open(config, error));
    part.close();
    part.close();
    CHECK(part.state() == NetPartState::NO_CONNECTION);
}

TEST_CASE("part: writing with no connection never blocks and counts the drops") {
    // Nothing listens on the port: the part keeps trying to connect.
    NetSocket probe;
    Error error;
    REQUIRE(probe.listen("127.0.0.1:0", error));
    const std::string address = "127.0.0.1:" + std::to_string(probe.port());
    probe.close();
    NetPart part;
    NetPartConfig config;
    config.address = address.c_str();
    config.timing = fastTiming();
    REQUIRE(part.open(config, error));
    const QuoteSource quote("AAPL", 1);
    const std::int64_t start = nowMillis();
    constexpr int COUNT = 200000;

    for (int i = 0; i < COUNT; i++) {
        part.push(quote.record);

        if (i % 100 == 0) {
            part.endBatch();
        }
    }

    CHECK(nowMillis() - start < 3000);
    const NetPartCounters counters = part.counters();
    CHECK(counters.droppedNoConnection == COUNT);
    CHECK(counters.droppedPressure == 0);
    CHECK(counters.sent == 0);
    CHECK(part.state() == NetPartState::NO_CONNECTION);
    part.close();
}

// ---- AE5: a connecting part, the subscription, the filter ----

TEST_CASE("part: a connecting part sends the subscribed records and filters the rest") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    // The header comes first: DESCRIBE_PROTOCOL of the part, a qtp endpoint that sends RAW_DATA and receives the
    // subscriptions.
    REQUIRE(rig.wire.waitFor([&] { return !rig.wire.messageTypes.empty() && rig.wire.inbound.peer().described; }));
    CHECK(rig.wire.messageTypes[0] == qtp::MESSAGE_DESCRIBE_PROTOCOL);
    CHECK(std::strcmp(rig.wire.inbound.peer().typeText(), "qtp") == 0);
    CHECK(std::strcmp(rig.wire.inbound.peer().optText(), "hs") == 0);
    CHECK(rig.wire.inbound.peer().sendsMessage(qtp::MESSAGE_RAW_DATA));
    CHECK(rig.wire.inbound.peer().receivesMessage(qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION));
    CHECK(rig.wire.inbound.peer().receivesMessage(qtp::MESSAGE_HISTORY_REMOVE_SUBSCRIPTION));

    rig.subscribe({"AAPL", "IBM"});
    const NetPartCounters before = rig.part.counters();

    // Quotes of five symbols, the event flags of two of them.
    const char *symbols[] = {"AAPL", "MSFT", "IBM", "GOOG", "AAPL", "TSLA", "IBM"};
    const std::int32_t flags[] = {0, 0, 4, 0, 4, 0, 0};

    for (int i = 0; i < 7; i++) {
        rig.push(symbols[i], i + 1, flags[i]);
    }

    rig.part.endBatch();
    REQUIRE(rig.wire.waitFor([&] { return rig.wire.received.size() >= 4; }));
    // Nothing else follows.
    rig.wire.waitFor([&] { return false; }, 100);
    REQUIRE(rig.wire.received.size() == 4);
    CHECK(rig.wire.received[0].symbol == "AAPL");
    CHECK(rig.wire.received[0].sequence == 1);
    CHECK_FALSE(rig.wire.received[0].hasFlags);
    CHECK(rig.wire.received[1].symbol == "IBM");
    CHECK(rig.wire.received[1].sequence == 3);
    CHECK(rig.wire.received[1].hasFlags);
    CHECK(rig.wire.received[1].flags == 4);
    CHECK(rig.wire.received[2].symbol == "AAPL");
    CHECK(rig.wire.received[2].sequence == 5);
    CHECK(rig.wire.received[2].flags == 4);
    CHECK(rig.wire.received[3].symbol == "IBM");
    CHECK(rig.wire.received[3].sequence == 7);
    CHECK(rig.wire.recordDescriptions == 1);
    CHECK_FALSE(rig.wire.protocolFailed);

    const NetPartCounters after = rig.part.counters();
    CHECK(after.sent - before.sent == 4);
    CHECK(after.filtered - before.filtered == 3);
    CHECK(after.droppedNoConnection == before.droppedNoConnection);
    CHECK(after.droppedPressure == 0);
    CHECK(after.conflated == 0);
    CHECK(after.conflationTableSize == 0);

    // A removed subscription stops the records of its symbol.
    rig.wire.send(tickerSubscription({"AAPL"}, false));
    pushQuote(rig.part, "IBM", 9);
    REQUIRE(rig.wire.waitFor([&] {
        pushQuote(rig.part, "AAPL", 10);
        pushQuote(rig.part, "IBM", 11);
        rig.part.endBatch();
        return !rig.wire.received.empty() && rig.wire.received.back().sequence == 11;
    }));
}

TEST_CASE("part: a wildcard subscription passes every symbol") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    // The symbol "*" of the record: the penta of the wildcard.
    Bytes payload;
    const std::int32_t wildcard = enc::wildcardCipher();
    unsigned char buffer[enc::MAX_PENTA];
    payload.insert(payload.end(), buffer, enc::putPenta(buffer, wildcard));
    addCompact(payload, PEER_QUOTE);
    rig.wire.send(frame(qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION, payload));
    REQUIRE(rig.wire.waitFor([&] {
        pushQuote(rig.part, "ZZZ", 1);
        rig.part.endBatch();
        return rig.wire.hasSymbol("ZZZ");
    }));
    pushQuote(rig.part, "QQQ", 2);
    rig.part.endBatch();
    CHECK(rig.wire.waitFor([&] { return rig.wire.hasSymbol("QQQ"); }));
}

TEST_CASE("part: the event flags follow the opt of the peer") {
    for (const bool withFlags : {true, false}) {
        HubRig rig;
        REQUIRE(rig.accept());
        rig.greet(withFlags ? "hs" : "");
        rig.subscribe({"AAPL"});
        pushQuote(rig.part, "AAPL", 3, 4);
        rig.part.endBatch();
        REQUIRE(rig.wire.waitFor([&] { return !rig.wire.received.empty(); }));
        CHECK(rig.wire.received[0].hasFlags == withFlags);
        CHECK(std::strcmp(rig.wire.inbound.peer().optText(), withFlags ? "hs" : "") == 0);
    }
}

// ---- AE4: a listening part ----

TEST_CASE("part: a listening part refuses a second consumer and keeps the first") {
    ListeningRig rig;
    Wire first;
    REQUIRE(rig.connect(first.socket));
    first.send(distributor());
    first.send(describeRecords());
    REQUIRE(waitUntil([&] { return rig.part.state() == NetPartState::STREAMING; }));
    first.send(tickerSubscription({"AAPL"}));
    int sequence = 0;
    REQUIRE(first.waitFor([&] {
        pushQuote(rig.part, "AAPL", (sequence++) & 0x3F);
        rig.part.endBatch();
        return !first.received.empty();
    }));

    // The second consumer is accepted and closed at once.
    Wire second;
    REQUIRE(rig.connect(second.socket));
    CHECK(second.waitClosed(5000));
    CHECK(second.messageTypes.empty());

    // The first one is not disturbed: it still receives, and the state did not change.
    CHECK(rig.part.state() == NetPartState::STREAMING);
    first.received.clear();
    pushQuote(rig.part, "AAPL", 50);
    rig.part.endBatch();
    CHECK(first.waitFor([&] { return !first.received.empty(); }));
    CHECK_FALSE(first.closed);
    CHECK(rig.part.counters().reconnects == 0);

    // When the first leaves, the next consumer is served, with a handshake of its own.
    first.socket.close();
    REQUIRE(waitUntil([&] { return rig.part.state() != NetPartState::STREAMING; }));
    Wire third;
    REQUIRE(rig.connect(third.socket));
    third.send(distributor());
    third.send(describeRecords());
    REQUIRE(waitUntil([&] { return rig.part.state() == NetPartState::STREAMING; }));
    third.send(tickerSubscription({"IBM"}));
    REQUIRE(third.waitFor([&] {
        pushQuote(rig.part, "IBM", 7);
        rig.part.endBatch();
        return third.hasSymbol("IBM");
    }));
    REQUIRE_FALSE(third.messageTypes.empty());
    CHECK(third.messageTypes[0] == qtp::MESSAGE_DESCRIBE_PROTOCOL);
    CHECK(rig.part.counters().reconnects == 1);
}

// ---- AE3: the peer goes away and comes back ----

TEST_CASE("part: a peer that goes away is counted as dropped and a reconnect starts anew") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    rig.subscribe({"AAPL", "IBM"});
    pushQuote(rig.part, "AAPL", 1);
    rig.part.endBatch();
    REQUIRE(rig.wire.waitFor([&] { return rig.wire.hasSymbol("AAPL"); }));

    // The hub goes down.
    rig.wire.reset();
    REQUIRE(waitUntil([&] { return rig.part.state() != NetPartState::STREAMING; }));
    const std::uint64_t droppedBefore = rig.part.counters().droppedNoConnection;
    const std::int64_t start = nowMillis();

    for (int i = 0; i < 1000; i++) {
        pushQuote(rig.part, "AAPL", 2);
    }

    CHECK(nowMillis() - start < 2000);
    // The part is not streaming in this moment, or it reconnected into a handshake that the peer does not answer: both
    // count as no connection.
    CHECK(rig.part.counters().droppedNoConnection - droppedBefore == 1000);
    CHECK(rig.part.state() != NetPartState::STREAMING);

    // The hub comes back: a new connection, a new handshake, a new subscription.
    REQUIRE(rig.accept());
    rig.greet();
    CHECK(rig.part.counters().reconnects == 1);
    // A key whose subscription has not come again delivers nothing.
    pushQuote(rig.part, "AAPL", 3);
    rig.part.endBatch();
    rig.wire.waitFor([&] { return false; }, 100);
    CHECK(rig.wire.received.empty());

    rig.wire.send(tickerSubscription({"AAPL", "IBM"}));
    REQUIRE(rig.wire.waitFor([&] {
        pushQuote(rig.part, "AAPL", 4);
        pushQuote(rig.part, "IBM", 5);
        rig.part.endBatch();
        return rig.wire.hasSymbol("AAPL") && rig.wire.hasSymbol("IBM");
    }));
    REQUIRE_FALSE(rig.wire.messageTypes.empty());
    CHECK(rig.wire.messageTypes[0] == qtp::MESSAGE_DESCRIBE_PROTOCOL);
    // The records are described again on the new connection.
    CHECK(rig.wire.recordDescriptions == 1);
}

// ---- A peer that does not accept data ----

TEST_CASE("part: a peer that does not list RAW_DATA is a state, with a growing wait between the attempts") {
    NetPartConfig config;
    HubRig rig(config);
    std::vector<std::int64_t> attempts;
    bool sawState = false;

    for (int i = 0; i < 5; i++) {
        REQUIRE(rig.accept());
        attempts.push_back(nowMillis());
        rig.wire.send(pickyDistributor());
        rig.wire.send(describeRecords());
        sawState = waitUntil([&] { return rig.part.state() == NetPartState::PEER_REJECTS; }) || sawState;
        // The part closes the connection, and has sent it nothing.
        CHECK(rig.wire.waitClosed(5000));
        CHECK(rig.wire.messageTypes.empty());
        CHECK(rig.wire.dataMessages() == 0);
    }

    CHECK(sawState);
    CHECK(rig.part.state() == NetPartState::PEER_REJECTS);
    // The wait between the attempts doubles up to the largest (120 ms, with 30 ms at first), by the clock of the tests.
    const std::int64_t firstGap = attempts[1] - attempts[0];
    const std::int64_t lastGap = attempts[4] - attempts[3];
    CHECK(lastGap > firstGap);
    CHECK(lastGap >= 90);

    // Records count as dropped for no connection.
    const std::uint64_t before = rig.part.counters().droppedNoConnection;
    pushQuote(rig.part, "AAPL", 1);
    CHECK(rig.part.counters().droppedNoConnection == before + 1);
    CHECK(rig.part.counters().sent == 0);
}

// ---- the heartbeats and the silence ----

TEST_CASE("part: the heartbeats of the part reach the peer while no record is written") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    CHECK(rig.wire.waitFor([&] { return rig.wire.heartbeats >= 4; }, 3000));
    CHECK(rig.part.state() == NetPartState::STREAMING);
}

TEST_CASE("part: a silent peer is closed after the timeout, a peer that sends heartbeats is kept") {
    NetPartConfig config;
    HubRig rig(config, false);
    Error error;
    NetPartConfig quick = config;
    quick.address = rig.address.c_str();
    quick.timing = fastTiming();
    quick.timing.silenceTimeoutMillis = 300;
    REQUIRE(rig.part.open(quick, error));

    // The silent peer: it describes itself and then says nothing.
    REQUIRE(rig.accept());
    rig.greet();
    const std::int64_t start = nowMillis();
    REQUIRE(rig.wire.waitClosed(5000));
    const std::int64_t silentFor = nowMillis() - start;
    CHECK(silentFor >= 250);
    CHECK(silentFor < 3000);

    // The part reconnects. This peer sends nothing but heartbeats, for much longer than the timeout.
    REQUIRE(rig.accept());
    rig.greet();
    const std::int64_t end = nowMillis() + 1200;

    while (nowMillis() < end) {
        rig.wire.send(Bytes{0});
        rig.wire.pump(50);
        REQUIRE_FALSE(rig.wire.closed);
    }

    CHECK(rig.part.state() == NetPartState::STREAMING);
    // And when it stops, the connection is closed.
    CHECK(rig.wire.waitClosed(5000));
}

// ---- the latency ----

TEST_CASE("part: single records with no batch end leave within the sleep bound") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    rig.subscribe({"AAPL"});
    std::int64_t worst = 0;

    for (int i = 0; i < 10; i++) {
        rig.wire.received.clear();
        const std::int64_t start = nowMillis();
        pushQuote(rig.part, "AAPL", i);
        REQUIRE(rig.wire.waitFor([&] { return !rig.wire.received.empty(); }, 3000));
        worst = std::max(worst, nowMillis() - start);
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }

    // 1 ms of sleep bound, a timer tick and the scheduling of a loaded machine.
    CHECK(worst < 250);
}

// ---- pressure and close ----

TEST_CASE("part: a full ring drops and counts without blocking, and close does not wait for a peer that stops reading") {
    NetPartConfig config;
    config.bufferSize = std::size_t{256} << 10;
    HubRig rig(config, false);
    Error error;
    // The part has a longer linger: the time that close() may take is the point.
    NetPartConfig slow = config;
    slow.address = rig.address.c_str();
    slow.timing = fastTiming();
    slow.timing.lingerMillis = 1000;
    REQUIRE(rig.part.open(slow, error));
    REQUIRE(rig.accept());
    rig.greet();
    // The wildcard subscription, so that every record counts.
    Bytes payload;
    unsigned char buffer[enc::MAX_PENTA];
    payload.insert(payload.end(), buffer, enc::putPenta(buffer, enc::wildcardCipher()));
    addCompact(payload, PEER_QUOTE);
    rig.wire.send(frame(qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION, payload));
    // From here on the peer reads nothing, so the sender fills the buffers of the connection and then blocks in its write.
    // The caller goes on until the sender is stuck: the counter of what it sent stays put while records are dropped.
    const QuoteSource big("AAPL", 1, 0, 8000);
    std::int64_t slowest = 0;
    std::uint64_t lastSent = 0;
    std::int64_t lastChange = nowMillis();
    const std::int64_t giveUp = nowMillis() + 30000;
    int pushed = 0;

    while (nowMillis() < giveUp) {
        const std::int64_t start = nowMillis();
        rig.part.push(big.record);
        slowest = std::max(slowest, nowMillis() - start);
        pushed++;

        if (pushed % 64 == 0) {
            rig.part.endBatch();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
            const NetPartCounters counters = rig.part.counters();

            if (counters.sent != lastSent) {
                lastSent = counters.sent;
                lastChange = nowMillis();
            } else if (nowMillis() - lastChange > 500 && counters.droppedPressure > 0) {
                break;
            }
        }
    }

    CHECK(rig.part.counters().droppedPressure > 0);
    // No push waited for the network (a push is a copy; this is the bound of a loaded machine).
    CHECK(slowest < 500);
    const std::int64_t start = nowMillis();
    rig.part.close();
    const std::int64_t took = nowMillis() - start;
    // The sender is stuck in its write, so close() waits the linger (1 s) and then shuts the connection down.
    CHECK(took >= 800);
    CHECK(took < 3500);
    CHECK(rig.part.state() == NetPartState::NO_CONNECTION);
    // What the ring held is counted as dropped.
    CHECK(rig.part.counters().droppedNoConnection > 0);
    // After close the records are counted, not queued.
    const std::uint64_t dropped = rig.part.counters().droppedNoConnection;
    rig.part.push(big.record);
    CHECK(rig.part.counters().droppedNoConnection == dropped + 1);
}

TEST_CASE("part: close sends what the ring holds while the peer reads") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    rig.subscribe({"AAPL"});

    for (int i = 0; i < 50; i++) {
        pushQuote(rig.part, "AAPL", i);
    }

    // A thread of the test keeps reading while close() lingers.
    std::thread reader([&] { rig.wire.waitFor([&] { return rig.wire.received.size() >= 50; }, 5000); });
    rig.part.close();
    reader.join();
    CHECK(rig.wire.received.size() == 50);
    CHECK(rig.part.counters().sent >= 50);
}

// ---- protocol errors and limits ----

TEST_CASE("part: a corrupt message closes the connection and the part reconnects") {
    HubRig rig;
    REQUIRE(rig.accept());
    rig.greet();
    // A message longer than QD allows.
    Bytes corrupt;
    addCompact(corrupt, 0x20000);
    corrupt.push_back(qtp::MESSAGE_RAW_DATA);
    rig.wire.send(corrupt);
    REQUIRE(rig.wire.waitClosed(5000));
    REQUIRE(waitUntil([&] { return rig.part.state() != NetPartState::STREAMING; }));
    Error error;
    CHECK(rig.part.lastError(error));

    REQUIRE(rig.accept());
    rig.greet();
    CHECK(rig.part.counters().reconnects == 1);
    rig.subscribe({"AAPL"});
    pushQuote(rig.part, "AAPL", 2);
    rig.part.endBatch();
    CHECK(rig.wire.waitFor([&] { return rig.wire.hasSymbol("AAPL"); }));
}

TEST_CASE("part: a peer that subscribes beyond the limit is closed") {
    NetPartConfig config;
    config.maxSubscriptions = 2;
    HubRig rig(config);
    REQUIRE(rig.accept());
    rig.greet();
    rig.wire.send(tickerSubscription({"AAPL", "IBM", "MSFT"}));
    CHECK(rig.wire.waitClosed(5000));
    Error error;
    REQUIRE(rig.part.lastError(error));
    CHECK(std::strstr(error.message, "subscribed to more than") != nullptr);
    // Within the limit it is served.
    REQUIRE(rig.accept());
    rig.greet();
    rig.subscribe({"AAPL", "IBM"});
}

TEST_CASE("part: a part that listens on a busy port fails to open") {
    ListeningRig rig;
    NetPart other;
    NetPartConfig config;
    const std::string address = ":" + std::to_string(rig.part.port());
    config.address = address.c_str();
    Error error;
    CHECK_FALSE(other.open(config, error));
    CHECK(error.message[0] != '\0');
}

// ---- deadlines, the count of the records, and the memory of a peer ----

namespace {

// Pushes the record and ends batches until the sender is stuck in a write to a peer that reads nothing: the counter of
// what it sent stays put while records are dropped for pressure. False when that did not happen in time.
bool pushUntilStuck(NetPart &part, const EncodedRecord &record) {
    std::uint64_t lastSent = 0;
    std::int64_t lastChange = nowMillis();
    const std::int64_t giveUp = nowMillis() + 30000;
    int pushed = 0;

    while (nowMillis() < giveUp) {
        part.push(record);
        pushed++;

        if (pushed % 64 == 0) {
            part.endBatch();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
            const NetPartCounters counters = part.counters();

            if (counters.sent != lastSent) {
                lastSent = counters.sent;
                lastChange = nowMillis();
            } else if (nowMillis() - lastChange > 500 && counters.droppedPressure > 0) {
                return true;
            }
        }
    }

    return false;
}

} // namespace

TEST_CASE("part: a peer that sends heartbeats but reads nothing is closed after the write timeout, each record counted "
          "once") {
    NetPartConfig config;
    config.bufferSize = std::size_t{256} << 10;
    NetPartTiming timing = fastTiming();
    timing.silenceTimeoutMillis = 1000;
    HubRig rig(config, true, timing);
    REQUIRE(rig.accept());
    rig.greet();
    // AAPL is subscribed and IBM is not, so that the rounds filter records too.
    rig.subscribe({"AAPL"});
    const QuoteSource subscribed("AAPL", 1, 0, 8000);
    const QuoteSource other("IBM", 2, 0, 8000);
    std::uint64_t pushed = rig.pushed;
    std::int64_t lastBeat = 0;
    const std::int64_t giveUp = nowMillis() + 15000;
    const unsigned char beat = 0;

    // From here on the peer reads nothing; its heartbeats keep the silence timeout of the part away, so only the time
    // limit of the write can end the connection.
    while (rig.part.state() == NetPartState::STREAMING && nowMillis() < giveUp) {
        rig.part.push(subscribed.record);
        rig.part.push(other.record);
        rig.part.endBatch();
        pushed += 2;

        if (nowMillis() - lastBeat >= 50) {
            Error ignored; // the part may have shut the connection down meanwhile
            rig.wire.socket.send(&beat, 1, 1000, ignored);
            lastBeat = nowMillis();
        }

        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }

    REQUIRE(rig.part.state() != NetPartState::STREAMING);
    Error error;
    REQUIRE(rig.part.lastError(error));
    CHECK_MESSAGE(std::strstr(error.message, "took no data") != nullptr, error.message);
    // The records of the write that failed and those filtered in its round are counted as well.
    CHECK(waitUntil([&] { return countedRecords(rig.part.counters()) == pushed; }));
    const NetPartCounters counters = rig.part.counters();
    CHECK(countedRecords(counters) == pushed);
    CHECK(counters.filtered > 0);
}

TEST_CASE("part: a peer that never describes itself is closed after the handshake timeout, and the next one is served") {
    NetPartTiming timing = fastTiming();
    timing.handshakeTimeoutMillis = 300;
    ListeningRig rig(NetPartConfig(), timing);
    Wire mute;
    REQUIRE(rig.connect(mute.socket));
    const unsigned char beat = 0;
    const std::int64_t start = nowMillis();

    // Heartbeats only: bytes that keep the silence timeout away, but no description.
    while (!mute.closed && nowMillis() - start < 5000) {
        Error ignored;
        mute.socket.send(&beat, 1, 1000, ignored);
        mute.pump(50);
    }

    const std::int64_t took = nowMillis() - start;
    REQUIRE(mute.closed);
    CHECK(took >= 250);
    CHECK(took < 3000);
    Error error;
    REQUIRE(rig.part.lastError(error));
    CHECK_MESSAGE(std::strstr(error.message, "did not describe") != nullptr, error.message);

    // The place is free for the next consumer, once the part has let the mute one go (a consumer that comes before is
    // refused as a second one, and tries again).
    bool served = false;

    for (int attempt = 0; attempt < 20 && !served; attempt++) {
        Wire next;
        REQUIRE(rig.connect(next.socket));
        const Bytes greeting = distributor();
        const Bytes records = describeRecords();
        Error ignored;
        next.socket.send(greeting.data(), greeting.size(), 1000, ignored);
        next.socket.send(records.data(), records.size(), 1000, ignored);
        served = waitUntil([&] { return rig.part.state() == NetPartState::STREAMING; }, 500);
    }

    CHECK(served);
}

TEST_CASE("part: close stops lingering when the connection ends") {
    NetPartConfig config;
    config.bufferSize = std::size_t{256} << 10;
    NetPartTiming timing = fastTiming();
    timing.lingerMillis = 4000;
    HubRig rig(config, true, timing);
    REQUIRE(rig.accept());
    rig.greet();
    subscribeToEverything(rig.wire);
    const QuoteSource big("AAPL", 1, 0, 8000);
    REQUIRE(pushUntilStuck(rig.part, big.record));

    // close() lingers for the stuck sender; the peer goes away meanwhile (its unread bytes make it a reset).
    std::thread peer([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        rig.wire.socket.close();
    });
    const std::int64_t start = nowMillis();
    rig.part.close();
    const std::int64_t took = nowMillis() - start;
    peer.join();
    CHECK(took >= 200);
    CHECK(took < 2500);
    CHECK(rig.part.state() == NetPartState::NO_CONNECTION);
}

TEST_CASE("part: a peer whose waiting subscriptions take more bytes than the limit is closed") {
    NetPartConfig config;
    config.maxPendingBytes = 4096;
    HubRig rig(config);
    REQUIRE(rig.accept());
    rig.greet();
    std::vector<std::string> symbols;

    for (int i = 0; i < 20; i++) {
        symbols.push_back(longSymbol(i));
    }

    // 20 changes are far below the limit of the count, but their symbols take some 6000 bytes.
    rig.wire.send(stringSubscription(symbols));
    CHECK(rig.wire.waitClosed(5000));
    Error error;
    REQUIRE(rig.part.lastError(error));
    CHECK_MESSAGE(std::strstr(error.message, "bytes of symbols wait") != nullptr, error.message);
}

TEST_CASE("part: a peer whose subscribed symbols take more bytes than the limit is closed") {
    NetPartConfig config;
    config.maxSubscriptionBytes = 4096;
    HubRig rig(config);
    REQUIRE(rig.accept());
    rig.greet();
    std::vector<std::string> first;
    std::vector<std::string> second;

    for (int i = 0; i < 10; i++) {
        first.push_back(longSymbol(i));
        second.push_back(longSymbol(100 + i));
    }

    // Some 3000 bytes each: the first fits, the second does not.
    rig.wire.send(stringSubscription(first));
    rig.wire.send(stringSubscription(second));
    CHECK(rig.wire.waitClosed(5000));
    Error error;
    REQUIRE(rig.part.lastError(error));
    CHECK_MESSAGE(std::strstr(error.message, "take more than 4096 bytes") != nullptr, error.message);

    // Within the limit it is served.
    REQUIRE(rig.accept());
    rig.greet();
    rig.wire.send(stringSubscription(first));
    rig.wire.waitFor([] { return false; }, 300);
    CHECK_FALSE(rig.wire.closed);
    CHECK(rig.part.state() == NetPartState::STREAMING);
}

} // namespace dxfg::tape::test
