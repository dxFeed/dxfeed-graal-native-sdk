// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The inbound half of a QTP session (qtp_session.hpp) and the table of the subscriptions of the peer
// (qtp_subscription.hpp): the decoders of encoding.hpp, the framing, DESCRIBE_PROTOCOL, DESCRIBE_RECORDS and the
// subscription messages of the three contracts. The messages are built by hand from the byte forms of QD
// (BinaryQTPParser, PentaCodec, BufferedInput), several of them as literal bytes with their groups commented, and the
// forms that the encoder of the tape writes are used for the symbols so that both halves agree.

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "encoding.hpp"
#include "qtp_session.hpp"
#include "qtp_subscription.hpp"
#include "scheme.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace dxfg::tape::test {

namespace {

namespace enc = encoding;

using Bytes = std::vector<unsigned char>;

void add(Bytes &bytes, std::initializer_list<unsigned> values) {
    for (const unsigned value : values) {
        bytes.push_back(static_cast<unsigned char>(value));
    }
}

void addBytes(Bytes &bytes, const Bytes &more) {
    bytes.insert(bytes.end(), more.begin(), more.end());
}

void addCompact(Bytes &bytes, std::int64_t value) {
    unsigned char buffer[enc::MAX_COMPACT_LONG];
    bytes.insert(bytes.end(), buffer, enc::putCompactLong(buffer, value));
}

// A UTF string of QD: its length in bytes as a compact number, then the bytes.
void addText(Bytes &bytes, const std::string &text) {
    addCompact(bytes, static_cast<std::int64_t>(text.size()));
    bytes.insert(bytes.end(), text.begin(), text.end());
}

// A message: its length (the type and the payload), the type, the payload.
Bytes frame(std::int64_t type, const Bytes &payload) {
    Bytes body;
    addCompact(body, type);
    addBytes(body, payload);
    Bytes message;
    addCompact(message, static_cast<std::int64_t>(body.size()));
    addBytes(message, body);
    return message;
}

// A symbol as the writer holds it: the cipher, or the string form (FD, the length in UTF-16 units, the CESU-8 bytes).
struct WriterSymbol {
    std::int32_t cipher = 0;
    Bytes form;
};

WriterSymbol writerSymbol(const std::string &symbol) {
    WriterSymbol result;
    result.cipher = enc::pentaCipher(symbol.data(), symbol.size());

    if (result.cipher == 0) {
        enc::Utf16Measure measure;
        REQUIRE(enc::measureUtf8(symbol.data(), symbol.size(), measure));
        unsigned char buffer[enc::MAX_COMPACT_INT + 1];
        unsigned char *p = buffer;
        *p++ = 0xFD;
        p = enc::putCompactInt(p, static_cast<std::int32_t>(measure.units));
        result.form.assign(buffer, p);
        Bytes cesu(measure.bytes + 1);
        unsigned char *cesuEnd = enc::putCesu8(cesu.data(), symbol.data(), symbol.size());
        result.form.insert(result.form.end(), cesu.data(), cesuEnd);
    }

    return result;
}

// The wire form of a symbol as QD's writer puts it: the penta of a cipher, else the string form.
void addSymbol(Bytes &bytes, const std::string &symbol) {
    const WriterSymbol writer = writerSymbol(symbol);

    if (writer.cipher != 0) {
        unsigned char buffer[enc::MAX_PENTA];
        bytes.insert(bytes.end(), buffer, enc::putPenta(buffer, writer.cipher));
    } else {
        addBytes(bytes, writer.form);
    }
}

std::uint64_t pentaOf(const std::string &symbol) {
    std::uint64_t penta = 0;

    for (const char c : symbol) {
        const auto index = static_cast<unsigned char>(c);
        penta = (penta << enc::PENTA.bits[index]) + enc::PENTA.code[index];
    }

    return penta;
}

std::int32_t indexOf(const char *name) {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, name) == 0) {
            return i;
        }
    }

    FAIL("No record " << name);
    return -1;
}

// DESCRIBE_RECORDS of records without fields: an id and a name each.
Bytes describeRecords(std::initializer_list<std::pair<int, const char *>> records) {
    Bytes payload;

    for (const auto &record : records) {
        addCompact(payload, record.first);
        addText(payload, record.second);
        addCompact(payload, 0);
    }

    return frame(qtp::MESSAGE_DESCRIBE_RECORDS, payload);
}

struct Item {
    std::string symbol;
    int record;
    // The time of a history subscription; used for HISTORY_ADD_SUBSCRIPTION only.
    std::int64_t time = 0;
};

Bytes subscription(std::int32_t type, std::initializer_list<Item> items) {
    Bytes payload;

    for (const Item &item : items) {
        addSymbol(payload, item.symbol);
        addCompact(payload, item.record);

        if (type == qtp::MESSAGE_HISTORY_ADD_SUBSCRIPTION) {
            addCompact(payload, item.time);
        }
    }

    return frame(type, payload);
}

// A DESCRIBE_PROTOCOL: properties, then the messages that the peer sends and receives (id and name, no properties).
Bytes describeProtocol(std::initializer_list<std::pair<const char *, const char *>> properties,
                       std::initializer_list<std::pair<int, const char *>> sends,
                       std::initializer_list<std::pair<int, const char *>> receives) {
    Bytes payload;
    add(payload, {'D', 'X', 'P', '3'});
    addCompact(payload, static_cast<std::int64_t>(properties.size()));

    for (const auto &property : properties) {
        addText(payload, property.first);
        addText(payload, property.second);
    }

    for (const auto &list : {sends, receives}) {
        addCompact(payload, static_cast<std::int64_t>(list.size()));

        for (const auto &message : list) {
            addCompact(payload, message.first);
            addText(payload, message.second);
            addCompact(payload, 0);
        }
    }

    return frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, payload);
}

// A peer that is a distributor of QD: it sends the subscriptions and receives data of the contracts and RAW_DATA.
Bytes distributorProtocol(const char *opt) {
    return describeProtocol(
        {{"type", "qtp"}, {"opt", opt}},
        {{4, "PART"}, {11, "TICKER_ADD_SUBSCRIPTION"}, {12, "TICKER_REMOVE_SUBSCRIPTION"}},
        {{4, "PART"}, {10, "TICKER_DATA"}, {15, "STREAM_DATA"}, {20, "HISTORY_DATA"}, {5, "RAW_DATA"}});
}

// A change with its symbol bytes in a vector, which is how the tests compare and build them.
struct Change {
    std::int32_t record = 0;
    QtpContract contract = QtpContract::TICKER;
    bool add = true;
    std::int32_t cipher = 0;
    Bytes symbol;

    bool isWildcard() const {
        return cipher == enc::wildcardCipher();
    }
};

Change changeOf(const SubscriptionBatch &batch, std::size_t index) {
    const SubscriptionChange &source = batch[index];
    Change change;
    change.record = source.record;
    change.contract = source.contract;
    change.add = source.add;
    change.cipher = source.cipher;
    const unsigned char *bytes = batch.symbolOf(source);
    change.symbol.assign(bytes, bytes + source.symbolSize);
    return change;
}

bool applyChange(QtpSubscriptions &table, const Change &change) {
    SubscriptionChange source;
    source.record = change.record;
    source.contract = change.contract;
    source.add = change.add;
    source.cipher = change.cipher;
    source.symbolSize = change.symbol.size();
    return table.apply(source, change.symbol.data());
}

// A parser with the table of the sender next to it.
struct Rig {
    QtpInbound inbound{scheme::RECORDS, scheme::RECORD_COUNT};
    QtpEvents events;
    QtpSubscriptions table;
    Error error;
    std::vector<Change> allChanges;

    explicit Rig(std::size_t maxMessageSize = qtp::DEFAULT_MAX_MESSAGE_SIZE)
        : inbound(scheme::RECORDS, scheme::RECORD_COUNT, maxMessageSize) {}

    bool feed(const Bytes &bytes) {
        events.clear();
        const bool ok = inbound.feed(bytes.data(), bytes.size(), events, error);
        table.apply(events.changes);

        for (std::size_t i = 0; i < events.changes.size(); i++) {
            allChanges.push_back(changeOf(events.changes, i));
        }

        return ok;
    }

    bool subscribed(const char *record, const std::string &symbol) const {
        const WriterSymbol writer = writerSymbol(symbol);
        return table.isSubscribed(indexOf(record), writer.cipher, writer.form.data(), writer.form.size());
    }

    std::uint8_t contracts(const char *record, const std::string &symbol) const {
        const WriterSymbol writer = writerSymbol(symbol);
        return table.contractsOf(indexOf(record), writer.cipher, writer.form.data(), writer.form.size());
    }
};

constexpr std::uint8_t TICKER = contractBit(QtpContract::TICKER);
constexpr std::uint8_t STREAM = contractBit(QtpContract::STREAM);
constexpr std::uint8_t HISTORY = contractBit(QtpContract::HISTORY);

using qtp::MESSAGE_HISTORY_ADD_SUBSCRIPTION;
using qtp::MESSAGE_HISTORY_REMOVE_SUBSCRIPTION;
using qtp::MESSAGE_STREAM_ADD_SUBSCRIPTION;
using qtp::MESSAGE_STREAM_REMOVE_SUBSCRIPTION;
using qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION;
using qtp::MESSAGE_TICKER_REMOVE_SUBSCRIPTION;

// The record ids the peer uses in most cases below: its own numbering, which is not the one of the local scheme.
constexpr int PEER_QUOTE = 7;
constexpr int PEER_TRADE = 3;

Bytes standardRecords() {
    return describeRecords({{PEER_QUOTE, "Quote"}, {PEER_TRADE, "Trade"}});
}

} // namespace

// ---- the constants of the description the part sends ----

TEST_CASE("qtp: the part sends RAW_DATA and receives the six subscription messages") {
    CHECK(sizeof(qtp::SEND_MESSAGES) / sizeof(qtp::SEND_MESSAGES[0]) == 1);
    CHECK(qtp::SEND_MESSAGES[0].id == qd::RAW_DATA.id);
    CHECK(std::strcmp(qtp::SEND_MESSAGES[0].name, qd::RAW_DATA.name) == 0);
    CHECK(std::strcmp(qtp::PROTOCOL_TYPE, "qtp") == 0);
    CHECK(std::memcmp(qtp::PROTOCOL_MAGIC, "DXP3", 4) == 0);

    constexpr std::size_t count = sizeof(qtp::RECEIVE_MESSAGES) / sizeof(qtp::RECEIVE_MESSAGES[0]);
    CHECK(count == 6);

    for (const qd::MessageType &message : qtp::RECEIVE_MESSAGES) {
        bool found = false;

        for (const qd::MessageType &known : qd::MESSAGE_TYPES) {
            if (known.id == message.id) {
                found = true;
                CHECK(std::strcmp(known.name, message.name) == 0);
                CHECK(known.data == message.data);
            }
        }

        CHECK(found);
    }
}

// ---- the decoders ----

TEST_CASE("qtp: compact numbers decode as the encoder writes them") {
    const std::int64_t longs[] = {0,
                                  1,
                                  -1,
                                  0x3F,
                                  0x40,
                                  -0x40,
                                  -0x41,
                                  0x1FFF,
                                  0x2000,
                                  -0x2000,
                                  -0x2001,
                                  0xFFFFF,
                                  0x100000,
                                  -0x100000,
                                  -0x100001,
                                  0x7FFFFFF,
                                  0x8000000,
                                  -0x8000000,
                                  -0x8000001,
                                  INT32_MAX,
                                  INT32_MIN,
                                  std::int64_t{INT32_MAX} + 1,
                                  std::int64_t{INT32_MIN} - 1,
                                  0x3FFFFFFFFLL,
                                  0x400000000LL,
                                  0x1FFFFFFFFFFLL,
                                  0x20000000000LL,
                                  0xFFFFFFFFFFFFLL,
                                  0x1000000000000LL,
                                  0x7FFFFFFFFFFFFFLL,
                                  0x80000000000000LL,
                                  -0x400000000LL,
                                  -0x400000001LL,
                                  -0x20000000000LL,
                                  -0x20000000001LL,
                                  -0x1000000000000LL,
                                  -0x1000000000001LL,
                                  -0x80000000000000LL,
                                  -0x80000000000001LL,
                                  INT64_MAX,
                                  INT64_MIN};

    for (const std::int64_t value : longs) {
        unsigned char buffer[enc::MAX_COMPACT_LONG];
        const unsigned char *end = enc::putCompactLong(buffer, value);
        const unsigned char *p = buffer;
        std::int64_t decoded = 0;
        CHECK_MESSAGE(enc::getCompactLong(p, end, decoded), "value " << value);
        CHECK_MESSAGE(decoded == value, "value " << value << " decoded as " << decoded);
        CHECK(p == end);
        CHECK(static_cast<std::size_t>(end - buffer) == enc::compactSizeOf(buffer[0]));

        // Every shorter prefix is truncated and leaves the position.
        for (const unsigned char *cut = buffer; cut < end; cut++) {
            const unsigned char *q = buffer;
            std::int64_t ignored = 0;
            CHECK_FALSE(enc::getCompactLong(q, cut, ignored));
            CHECK(q == buffer);
        }
    }

    for (const std::int64_t value : longs) {
        if (value != static_cast<std::int32_t>(value)) {
            continue;
        }

        unsigned char buffer[enc::MAX_COMPACT_LONG];
        const unsigned char *end = enc::putCompactInt(buffer, static_cast<std::int32_t>(value));
        const unsigned char *p = buffer;
        std::int32_t decoded = 0;
        CHECK(enc::getCompactInt(p, end, decoded));
        CHECK(decoded == value);
        CHECK(p == end);
    }
}

TEST_CASE("qtp: compact numbers decode from the bytes of QD") {
    // The forms of BufferedOutput.writeCompactInt written out: the sign is the high bit of the payload.
    struct Case {
        Bytes bytes;
        std::int64_t value;
    };

    const Case cases[] = {
        {{0x00}, 0},
        {{0x05}, 5},
        {{0x7F}, -1},                         // 7 bits: 1111111
        {{0x40}, -64},                        // 7 bits: 1000000
        {{0x80, 0x40}, 64},                   // 10 : 14 bits 00 0000 0100 0000
        {{0xBF, 0xBF}, -65},                  // 10 : 14 bits 11 1111 1011 1111
        {{0xC0, 0x20, 0x00}, 0x2000},         // 110 : 21 bits
        {{0xE0, 0x10, 0x00, 0x00}, 0x100000}, // 1110 : 28 bits
        {{0xF0, 0x08, 0x00, 0x00, 0x00}, 0x8000000},
        {{0xF7, 0xF7, 0xFF, 0xFF, 0xFF}, -0x8000001},
        {{0xF0, 0x80, 0x00, 0x00, 0x00}, 0x80000000LL}, // the high part 0, the low part 0x80000000: a long
        {{0xFF, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02}, 0x100000002LL}, // 0xFF and 64 bits
    };

    for (const Case &testCase : cases) {
        const unsigned char *p = testCase.bytes.data();
        const unsigned char *end = p + testCase.bytes.size();
        std::int64_t decoded = 0;
        CHECK(enc::getCompactLong(p, end, decoded));
        CHECK(p == end);
        CHECK_MESSAGE(decoded == testCase.value, "first byte " << int{testCase.bytes[0]});
    }
}

TEST_CASE("qtp: a UTF string is read by its byte length, a null string is allowed") {
    // 03 "abc" | FF-free null: 7F is the compact int -1 | 00 empty string | 05 "ab" is truncated.
    const Bytes ok = {0x03, 'a', 'b', 'c', 0x7F, 0x00};
    const unsigned char *p = ok.data();
    const unsigned char *end = p + ok.size();
    const unsigned char *text = nullptr;
    std::size_t size = 0;

    REQUIRE(enc::getUtfBytes(p, end, text, size));
    CHECK(size == 3);
    CHECK(std::memcmp(text, "abc", 3) == 0);
    REQUIRE(enc::getUtfBytes(p, end, text, size));
    CHECK(text == nullptr);
    CHECK(size == 0);
    REQUIRE(enc::getUtfBytes(p, end, text, size));
    CHECK(text != nullptr);
    CHECK(size == 0);
    CHECK(p == end);

    const Bytes truncated = {0x05, 'a', 'b'};
    p = truncated.data();
    CHECK_FALSE(enc::getUtfBytes(p, p + truncated.size(), text, size));
    CHECK(p == truncated.data());

    const Bytes negative = {0x7E, 'a'}; // -2
    p = negative.data();
    CHECK_FALSE(enc::getUtfBytes(p, p + negative.size(), text, size));
}

TEST_CASE("qtp: symbols decode as the encoder writes them") {
    const std::string symbols[] = {"",       "A",       "AAPL",     "IBM",     "BRK.B",   "/ESZ6",
                                   "/ABCDEF", "$XYZ",   "$ABCDEFG", "a",       "ab c",    "ABCDEFG",
                                   "EUR/USD", "AB`",    "ABCDEFGH", "SPX_Index", "\xC3\xA4"};

    for (const std::string &symbol : symbols) {
        Bytes wire;
        addSymbol(wire, symbol);
        const unsigned char *p = wire.data();
        std::int32_t mru = enc::INITIAL_MRU_EVENT_FLAGS;
        enc::SymbolToken token;
        const char *reason = enc::getSymbol(p, wire.data() + wire.size(), mru, token);
        CHECK_MESSAGE(reason == nullptr, "symbol '" << symbol << "': " << (reason != nullptr ? reason : ""));
        CHECK(p == wire.data() + wire.size());
        CHECK_FALSE(token.hasEventFlags);

        const WriterSymbol writer = writerSymbol(symbol);

        if (writer.cipher != 0) {
            CHECK(token.kind == enc::SymbolKind::PENTA);
            CHECK(enc::cipherOfPenta(token.penta) == writer.cipher);

            char chars[8];
            std::size_t count = 0;
            CHECK(enc::pentaToChars(token.penta, chars, count));
            CHECK(std::string(chars, count) == symbol);
        } else {
            CHECK(token.kind == enc::SymbolKind::CESU8);
        }
    }
}

TEST_CASE("qtp: the penta forms of the symbol prefixes and their errors") {
    std::int32_t mru = enc::INITIAL_MRU_EVENT_FLAGS;
    enc::SymbolToken token;

    // 0xFE is the empty symbol, 0xFF repeats the last one.
    const Bytes empty = {0xFE};
    const unsigned char *p = empty.data();
    CHECK(enc::getSymbol(p, p + 1, mru, token) == nullptr);
    CHECK(token.kind == enc::SymbolKind::PENTA);
    CHECK(token.penta == 0);
    CHECK(enc::cipherOfPenta(0) == 0x40000000);

    const Bytes repeat = {0xFF};
    p = repeat.data();
    CHECK(enc::getSymbol(p, p + 1, mru, token) == nullptr);
    CHECK(token.kind == enc::SymbolKind::REPEAT);

    // The reserved prefixes and the truncated forms.
    for (const unsigned first : {0xC0u, 0xDFu, 0xFAu, 0xFBu}) {
        const Bytes reserved = {static_cast<unsigned char>(first), 0, 0, 0, 0};
        p = reserved.data();
        CHECK_MESSAGE(enc::getSymbol(p, p + reserved.size(), mru, token) != nullptr, "prefix " << first);
    }

    const Bytes truncatedForms[] = {{0x12}, {0x90, 0x00}, {0xE0, 0x00}, {0xF0, 0, 0, 0}, {0xFC, 0x05, 'a'},
                                    {0xFD, 0x03, 'a'}, {0xF9}, {}};

    for (const Bytes &truncated : truncatedForms) {
        p = truncated.data();
        CHECK(enc::getSymbol(p, p + truncated.size(), mru, token) != nullptr);
        CHECK(p == truncated.data());
    }

    // A code point beyond the BMP in a CESU-8 symbol (a 4-byte UTF-8 char) is an error; QD rejects it.
    const Bytes beyond = {0xFD, 0x01, 0xF0, 0x9F, 0x98, 0x80};
    p = beyond.data();
    CHECK(enc::getSymbol(p, p + beyond.size(), mru, token) != nullptr);

    // The event flags prefix: F8 takes the most recently used flags (1 at the start), F9 sets new ones; twice is an error.
    const Bytes flags = {0xF9, 0x02, 0xFE, 0xF8, 0xFE, 0xF8, 0xF8, 0xFE};
    p = flags.data();
    mru = enc::INITIAL_MRU_EVENT_FLAGS;
    CHECK(enc::getSymbol(p, flags.data() + flags.size(), mru, token) == nullptr);
    CHECK(token.hasEventFlags);
    CHECK(token.eventFlags == 2);
    CHECK(enc::getSymbol(p, flags.data() + flags.size(), mru, token) == nullptr);
    CHECK(token.hasEventFlags);
    CHECK(token.eventFlags == 2); // the most recently used
    CHECK(enc::getSymbol(p, flags.data() + flags.size(), mru, token) != nullptr);
}

TEST_CASE("qtp: UTF-8 is re-encoded as the canonical CESU-8") {
    // "a", U+00E4, U+20AC and U+1F600 (a surrogate pair of 6 bytes in CESU-8), then the lenient forms QD accepts: an
    // overlong 2-byte "A" and the 3-byte form of a surrogate.
    const Bytes text = {'a', 0xC3, 0xA4, 0xE2, 0x82, 0xAC, 0xF0, 0x9F, 0x98, 0x80, 0xC1, 0x81, 0xED, 0xA0, 0x80};
    Bytes out(2 * text.size() + 1);
    std::size_t size = 0;
    std::size_t units = 0;
    REQUIRE(enc::toCesu8(text.data(), text.size(), out.data(), size, units));
    CHECK(units == 1 + 1 + 1 + 2 + 1 + 1);

    const Bytes expected = {'a',  0xC3, 0xA4, 0xE2, 0x82, 0xAC, 0xED, 0xA0, 0xBD, 0xED, 0xB8, 0x80, 'A', 0xED, 0xA0, 0x80};
    CHECK(Bytes(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(size)) == expected);

    const Bytes bad[] = {{0x80}, {0xC3}, {0xE2, 0x82}, {0xC3, 0x28}, {0xF8, 0x88, 0x80, 0x80, 0x80}};

    for (const Bytes &text2 : bad) {
        Bytes out2(2 * text2.size() + 1);
        CHECK_FALSE(enc::toCesu8(text2.data(), text2.size(), out2.data(), size, units));
    }
}

// ---- DESCRIBE_PROTOCOL ----

TEST_CASE("qtp: a DESCRIBE_PROTOCOL of a hub that takes data is accepted") {
    // Literal bytes of a description: the properties type=qtp and opt=hs, a send list of PART and a receive list of
    // PART and RAW_DATA, with no properties of the messages.
    const Bytes message = {
        0x31,                         // the length of the message: 49 bytes
        0x01,                         // DESCRIBE_PROTOCOL
        'D', 'X', 'P', '3',           // the magic
        0x02,                         // 2 properties
        0x04, 't', 'y', 'p', 'e',     // "type"
        0x03, 'q', 't', 'p',          // "qtp"
        0x03, 'o', 'p', 't',          // "opt"
        0x02, 'h', 's',               // "hs"
        0x01,                         // the send list: 1 message
        0x04, 0x04, 'P', 'A', 'R', 'T', 0x00, // id 4, "PART", no properties
        0x02,                         // the receive list: 2 messages
        0x04, 0x04, 'P', 'A', 'R', 'T', 0x00, // id 4, "PART", no properties
        0x05, 0x08, 'R', 'A', 'W', '_', 'D', 'A', 'T', 'A', 0x00, // id 5, "RAW_DATA", no properties
    };

    Rig rig;
    CHECK_FALSE(rig.inbound.peer().described);
    CHECK(rig.feed(message));
    CHECK(rig.events.protocolChanged);
    CHECK(rig.inbound.peer().described);
    CHECK(rig.inbound.peer().acceptsData);
    CHECK(rig.inbound.peer().hasEventFlags);
    CHECK(rig.inbound.peer().typeText() == std::string("qtp"));
    CHECK(rig.inbound.peer().optText() == std::string("hs"));
    CHECK(rig.inbound.peer().sendsMessage(4));
    CHECK_FALSE(rig.inbound.peer().sendsMessage(5));
    CHECK(rig.inbound.peer().receivesMessage(5));
    CHECK(rig.inbound.stats().messages == 1);

    // The builder writes the same bytes.
    CHECK(describeProtocol({{"type", "qtp"}, {"opt", "hs"}}, {{4, "PART"}}, {{4, "PART"}, {5, "RAW_DATA"}}) == message);
}

TEST_CASE("qtp: a DESCRIBE_PROTOCOL of a distributor with RAW_DATA, and one without it") {
    Rig accepting;
    CHECK(accepting.feed(distributorProtocol("")));
    CHECK(accepting.inbound.peer().acceptsData);
    CHECK_FALSE(accepting.inbound.peer().hasEventFlags);

    // A peer that only sends data to be read (a hub of the other role): it receives subscriptions, not data.
    Rig refusing;
    CHECK(refusing.feed(describeProtocol({{"type", "qtp"}, {"opt", "hs"}}, {{10, "TICKER_DATA"}},
                                         {{4, "PART"}, {11, "TICKER_ADD_SUBSCRIPTION"}})));
    CHECK(refusing.inbound.peer().described);
    CHECK_FALSE(refusing.inbound.peer().acceptsData);
    CHECK(refusing.inbound.peer().hasEventFlags);
    CHECK(refusing.inbound.peer().receivesMessage(11));

    // No lists at all: nothing is accepted.
    Rig bare;
    CHECK(bare.feed(describeProtocol({}, {}, {})));
    CHECK(bare.inbound.peer().described);
    CHECK_FALSE(bare.inbound.peer().acceptsData);
}

TEST_CASE("qtp: the option hs is found among the options of the property opt") {
    const std::pair<const char *, bool> cases[] = {{"hs", true},      {"hs,x", true}, {"x,hs", true},
                                                   {"a,hs,b", true},  {"hss", false}, {"h", false},
                                                   {"", false},       {"xhs", false}, {",hs,", true}};

    for (const auto &testCase : cases) {
        Rig rig;
        CHECK(rig.feed(distributorProtocol(testCase.first)));
        CHECK_MESSAGE(rig.inbound.peer().hasEventFlags == testCase.second, "opt '" << testCase.first << "'");
    }

    Rig noOpt;
    CHECK(noOpt.feed(describeProtocol({{"type", "qtp"}}, {}, {{5, "RAW_DATA"}})));
    CHECK_FALSE(noOpt.inbound.peer().hasEventFlags);
    CHECK(noOpt.inbound.peer().acceptsData);
}

TEST_CASE("qtp: a later DESCRIBE_PROTOCOL adds to the earlier one") {
    Rig rig;
    CHECK(rig.feed(distributorProtocol("")));
    CHECK(rig.inbound.peer().acceptsData);
    CHECK_FALSE(rig.inbound.peer().hasEventFlags);

    // A delta with the option only: the lists stay, the option appears.
    CHECK(rig.feed(describeProtocol({{"opt", "hs"}}, {}, {})));
    CHECK(rig.inbound.peer().acceptsData);
    CHECK(rig.inbound.peer().hasEventFlags);
    CHECK(rig.inbound.peer().typeText() == std::string("qtp"));

    // A delta that adds a message to a list.
    Rig late;
    CHECK(late.feed(describeProtocol({}, {}, {{11, "TICKER_ADD_SUBSCRIPTION"}})));
    CHECK_FALSE(late.inbound.peer().acceptsData);
    CHECK(late.feed(describeProtocol({}, {}, {{5, "RAW_DATA"}})));
    CHECK(late.inbound.peer().acceptsData);
    CHECK(late.inbound.peer().receivesMessage(11));
}

TEST_CASE("qtp: a message of the description that gives its name only is found by the name") {
    // MessageDescriptor.parseFrom: the id -1 (the compact byte 7F) and the name RAW_DATA.
    Bytes payload;
    add(payload, {'D', 'X', 'P', '3'});
    addCompact(payload, 0); // no properties
    addCompact(payload, 0); // an empty send list
    addCompact(payload, 1); // a receive list of one message
    addCompact(payload, -1);
    addText(payload, "RAW_DATA");
    addCompact(payload, 0);

    Rig rig;
    CHECK(rig.feed(frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, payload)));
    CHECK(rig.inbound.peer().acceptsData);
}

TEST_CASE("qtp: the properties and the endpoint id after the lists do not disturb the description") {
    Bytes payload;
    add(payload, {'D', 'X', 'P', '3'});
    addCompact(payload, 3);
    addText(payload, "name");
    addText(payload, "\xD0\xB8\xD0\xBC\xD1\x8F"); // non-ASCII text is skipped by its byte length
    addText(payload, "opt");
    addText(payload, "hs");
    addText(payload, "type");
    addText(payload, "qtp");
    addCompact(payload, 0);
    addCompact(payload, 1);
    addCompact(payload, 5);
    addText(payload, "RAW_DATA");
    addCompact(payload, 1); // a property of the message
    addText(payload, "filter");
    addText(payload, "x");
    add(payload, {0x01, 0x02, 0x03}); // the endpoint id of QD follows the lists

    Rig rig;
    CHECK(rig.feed(frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, payload)));
    CHECK(rig.inbound.peer().acceptsData);
    CHECK(rig.inbound.peer().hasEventFlags);
}

// ---- DESCRIBE_RECORDS ----

TEST_CASE("qtp: DESCRIBE_RECORDS maps the ids of the peer to the local records by name") {
    // Literal bytes: id 3 "Quote" with two fields, then id 4 "Foo", a record that the scheme does not have.
    const Bytes message = {
        0x22,                                 // the length of the message: 34 bytes
        0x02,                                 // DESCRIBE_RECORDS
        0x03,                                 // record id 3
        0x05, 'Q', 'u', 'o', 't', 'e',        // "Quote"
        0x02,                                 // 2 fields
        0x08, 'B', 'i', 'd', 'P', 'r', 'i', 'c', 'e', 0x18, // "BidPrice", DECIMAL
        0x07, 'B', 'i', 'd', 'S', 'i', 'z', 'e', 0x08,      // "BidSize", COMPACT_INT
        0x04,                                 // record id 4
        0x03, 'F', 'o', 'o',                  // "Foo"
        0x00,                                 // no fields
    };

    Rig rig;
    CHECK(rig.feed(message));
    CHECK(rig.inbound.localRecordOf(3) == indexOf("Quote"));
    CHECK(rig.inbound.localRecordOf(4) == -1);
    CHECK(rig.inbound.localRecordOf(99) == -1);
    CHECK(rig.inbound.stats().recordDescriptions == 2);
    CHECK(rig.inbound.stats().unknownRecordNames == 1);
}

TEST_CASE("qtp: a peer whose record ids differ from the local scheme is mapped by name") {
    Rig rig;
    // The local numbers of Trade and Quote swapped with those of the peer, and a large id.
    CHECK(rig.feed(describeRecords({{0, "Trade"}, {1, "Quote"}, {60000, "Summary"}, {1000000, "Summary"}})));
    CHECK(rig.inbound.localRecordOf(0) == indexOf("Trade"));
    CHECK(rig.inbound.localRecordOf(1) == indexOf("Quote"));
    CHECK(rig.inbound.localRecordOf(60000) == indexOf("Summary"));
    // An id beyond MAX_PEER_RECORD_ID is not kept: it stays undescribed, and its subscriptions are ignored.
    CHECK(rig.inbound.localRecordOf(1000000) == -1);
    CHECK(rig.inbound.localRecordOf(qtp::MAX_PEER_RECORD_ID + 1) == -1);
    CHECK(indexOf("Trade") != 0);

    // A subscription of the peer id 0 is a subscription of the local Trade.
    CHECK(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", 0}})));
    CHECK(rig.subscribed("Trade", "AAPL"));
    CHECK_FALSE(rig.subscribed("Quote", "AAPL"));

    // A description of an id again replaces the old one (BinaryQTPParser.remapRecord).
    CHECK(rig.feed(describeRecords({{0, "Quote"}})));
    CHECK(rig.inbound.localRecordOf(0) == indexOf("Quote"));
}

TEST_CASE("qtp: DESCRIBE_RECORDS fields are checked and skipped") {
    Bytes payload;
    addCompact(payload, 2);
    addText(payload, "Trade");
    addCompact(payload, 12);

    for (int i = 0; i < 12; i++) {
        addText(payload, "Field" + std::to_string(i));
        addCompact(payload, 0x08);
    }

    Rig rig;
    CHECK(rig.feed(frame(qtp::MESSAGE_DESCRIBE_RECORDS, payload)));
    CHECK(rig.inbound.localRecordOf(2) == indexOf("Trade"));
}

TEST_CASE("qtp: a corrupt DESCRIBE_RECORDS fails and changes nothing") {
    struct Case {
        const char *what;
        Bytes payload;
    };

    Bytes goodThenEmptyName;
    addCompact(goodThenEmptyName, 1);
    addText(goodThenEmptyName, "Quote");
    addCompact(goodThenEmptyName, 0);
    addCompact(goodThenEmptyName, 2);
    addText(goodThenEmptyName, "");
    addCompact(goodThenEmptyName, 0);

    Bytes negativeId;
    addCompact(negativeId, -1);
    addText(negativeId, "Quote");
    addCompact(negativeId, 0);

    Bytes negativeFields;
    addCompact(negativeFields, 1);
    addText(negativeFields, "Quote");
    addCompact(negativeFields, -1);

    Bytes fieldsPastEnd; // promises 3 fields, has 1
    addCompact(fieldsPastEnd, 1);
    addText(fieldsPastEnd, "Quote");
    addCompact(fieldsPastEnd, 3);
    addText(fieldsPastEnd, "BidPrice");
    addCompact(fieldsPastEnd, 0x18);

    Bytes emptyFieldName;
    addCompact(emptyFieldName, 1);
    addText(emptyFieldName, "Quote");
    addCompact(emptyFieldName, 1);
    addText(emptyFieldName, "");
    addCompact(emptyFieldName, 0x18);

    Bytes badFieldType;
    addCompact(badFieldType, 1);
    addText(badFieldType, "Quote");
    addCompact(badFieldType, 1);
    addText(badFieldType, "BidPrice");
    addCompact(badFieldType, 0x100);

    Bytes cutName; // the name is longer than the message
    addCompact(cutName, 1);
    addCompact(cutName, 20);
    add(cutName, {'Q', 'u'});

    const Case cases[] = {{"empty name", goodThenEmptyName}, {"negative id", negativeId},
                          {"negative field count", negativeFields}, {"fields past the end", fieldsPastEnd},
                          {"empty field name", emptyFieldName}, {"serial type out of range", badFieldType},
                          {"cut name", cutName}};

    for (const Case &testCase : cases) {
        Rig rig;
        CHECK_FALSE_MESSAGE(rig.feed(frame(qtp::MESSAGE_DESCRIBE_RECORDS, testCase.payload)), testCase.what);
        CHECK_MESSAGE(rig.error.code != 0, testCase.what);
        CHECK_MESSAGE(std::strlen(rig.error.message) > 0, testCase.what);
        CHECK_MESSAGE(rig.inbound.failed(), testCase.what);
        // The first, good description of the message is not applied either.
        CHECK_MESSAGE(rig.inbound.localRecordOf(1) == -1, testCase.what);
    }
}

// ---- subscriptions ----

TEST_CASE("qtp: a TICKER_ADD of one symbol as the bytes of QD") {
    // The message of a ticker subscription of AAPL for the record that the peer numbered 3, as literal bytes.
    const Bytes message = {
        0x05,             // the length of the message: 5 bytes
        0x0B,             // TICKER_ADD_SUBSCRIPTION
        0xE0, 0x86, 0x0C, // the symbol: a 20-bit penta, 1110 0000 | 0x860C = 34316 (A=1, A=1, P=16, L=12)
        0x03,             // the record id 3
    };

    // The same bytes as the encoder writes them.
    CHECK(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", 3}}) == message);
    CHECK(enc::pentaCipher("AAPL", 4) == 0x40000000 + 34316);

    Rig rig;
    CHECK(rig.feed(describeRecords({{3, "Quote"}})));
    CHECK(rig.feed(message));
    REQUIRE(rig.events.changes.size() == 1);
    const Change change = changeOf(rig.events.changes, 0);
    CHECK(change.record == indexOf("Quote"));
    CHECK(change.contract == QtpContract::TICKER);
    CHECK(change.add);
    CHECK(change.cipher == enc::pentaCipher("AAPL", 4));
    CHECK(change.symbol.empty());
    CHECK_FALSE(change.isWildcard());
    CHECK(rig.table.size() == 1);
    CHECK(rig.subscribed("Quote", "AAPL"));

    // A 15-bit penta: IBM is 9 * 1024 + 2 * 32 + 13 = 9293 = 0x244D.
    const Bytes ibm = {0x05 - 1, 0x0B, 0x24, 0x4D, 0x03};
    CHECK(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"IBM", 3}}) == ibm);
}

TEST_CASE("qtp: TICKER_ADD of three symbols and TICKER_REMOVE of one leave two") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION,
                                  {{"AAPL", PEER_QUOTE}, {"IBM", PEER_QUOTE}, {"MSFT", PEER_QUOTE}})));
    CHECK(rig.table.size() == 3);
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{"IBM", PEER_QUOTE}})));

    CHECK(rig.table.size() == 2);
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK_FALSE(rig.subscribed("Quote", "IBM"));
    CHECK(rig.subscribed("Quote", "MSFT"));
    CHECK_FALSE(rig.subscribed("Quote", "GOOG"));
    CHECK(rig.contracts("Quote", "AAPL") == TICKER);

    // The record is part of the key: the same symbol of Trade is not subscribed.
    CHECK_FALSE(rig.subscribed("Trade", "AAPL"));

    // Three changes, then one; the removal says so.
    REQUIRE(rig.allChanges.size() == 4);
    CHECK_FALSE(rig.allChanges[3].add);
    CHECK(rig.allChanges[3].cipher == enc::pentaCipher("IBM", 3));
}

TEST_CASE("qtp: a key added in TICKER and HISTORY and removed in TICKER stays subscribed") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}, {"EUR/USD", PEER_QUOTE}})));
    REQUIRE(rig.feed(subscription(MESSAGE_HISTORY_ADD_SUBSCRIPTION,
                                  {{"AAPL", PEER_QUOTE, 1700000000000LL}, {"EUR/USD", PEER_QUOTE, 0}})));
    CHECK(rig.contracts("Quote", "AAPL") == (TICKER | HISTORY));
    CHECK(rig.contracts("Quote", "EUR/USD") == (TICKER | HISTORY));
    CHECK(rig.table.size() == 2);

    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}, {"EUR/USD", PEER_QUOTE}})));
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.subscribed("Quote", "EUR/USD"));
    CHECK(rig.contracts("Quote", "AAPL") == HISTORY);
    CHECK(rig.table.size() == 2);

    // The stream contract and the removal of the last one.
    REQUIRE(rig.feed(subscription(MESSAGE_STREAM_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));
    CHECK(rig.contracts("Quote", "AAPL") == (STREAM | HISTORY));
    REQUIRE(rig.feed(subscription(MESSAGE_HISTORY_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}, {"EUR/USD", PEER_QUOTE}})));
    CHECK(rig.contracts("Quote", "AAPL") == STREAM);
    CHECK_FALSE(rig.subscribed("Quote", "EUR/USD"));
    REQUIRE(rig.feed(subscription(MESSAGE_STREAM_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));
    CHECK_FALSE(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.table.size() == 0);
    CHECK(rig.table.empty());

    // The contracts of the changes follow the message types.
    CHECK(rig.allChanges[0].contract == QtpContract::TICKER);
    CHECK(rig.allChanges[2].contract == QtpContract::HISTORY);
}

TEST_CASE("qtp: a wildcard subscription of Quote passes every Quote symbol and no Trade") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    CHECK(enc::wildcardCipher() == enc::pentaCipher("*", 1));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"*", PEER_QUOTE}})));
    REQUIRE(rig.events.changes.size() == 1);
    CHECK(rig.events.changes[0].isWildcard());

    for (const char *symbol : {"AAPL", "", "EUR/USD", "ABCDEFGH", "/ESZ6", "a b", "SPX", "\xC3\xA4"}) {
        CHECK_MESSAGE(rig.subscribed("Quote", symbol), "symbol '" << symbol << "'");
        CHECK_MESSAGE(!rig.subscribed("Trade", symbol), "symbol '" << symbol << "'");
    }

    CHECK(rig.table.size() == 1);
    CHECK(rig.contracts("Quote", "AAPL") == TICKER);

    // The wildcard of one contract goes away with its REMOVE and leaves the symbols subscribed one by one.
    REQUIRE(rig.feed(subscription(MESSAGE_STREAM_ADD_SUBSCRIPTION, {{"*", PEER_QUOTE}, {"IBM", PEER_TRADE}})));
    CHECK(rig.contracts("Quote", "AAPL") == (TICKER | STREAM));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{"*", PEER_QUOTE}})));
    CHECK(rig.contracts("Quote", "AAPL") == STREAM);
    REQUIRE(rig.feed(subscription(MESSAGE_STREAM_REMOVE_SUBSCRIPTION, {{"*", PEER_QUOTE}})));
    CHECK_FALSE(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.subscribed("Trade", "IBM"));
    CHECK(rig.table.size() == 1);

    // A wildcard and a symbol of the same record together.
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_TRADE}, {"*", PEER_TRADE}})));
    CHECK(rig.contracts("Trade", "AAPL") == TICKER);
    CHECK(rig.contracts("Trade", "IBM") == (STREAM | TICKER));
    CHECK(rig.table.size() == 3);
}

TEST_CASE("qtp: a symbol repeats inside one message and starts over in the next") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    // The symbol AAPL for Quote, FF (the same symbol) for Trade, then IBM, and FF twice for IBM again.
    Bytes payload;
    addSymbol(payload, "AAPL");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFF});
    addCompact(payload, PEER_TRADE);
    addSymbol(payload, "IBM");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFF});
    addCompact(payload, PEER_TRADE);
    add(payload, {0xFF});
    addCompact(payload, 55); // a record that the peer did not describe: ignored, but the symbol still repeats

    REQUIRE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload)));
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.subscribed("Trade", "AAPL"));
    CHECK(rig.subscribed("Quote", "IBM"));
    CHECK(rig.subscribed("Trade", "IBM"));
    CHECK(rig.table.size() == 4);
    CHECK(rig.allChanges.size() == 4);

    // The same with a string symbol, which repeats the same way.
    Bytes strings;
    addSymbol(strings, "EUR/USD");
    addCompact(strings, PEER_QUOTE);
    add(strings, {0xFF});
    addCompact(strings, PEER_TRADE);
    REQUIRE(rig.feed(frame(MESSAGE_STREAM_ADD_SUBSCRIPTION, strings)));
    CHECK(rig.subscribed("Quote", "EUR/USD"));
    CHECK(rig.subscribed("Trade", "EUR/USD"));

    // The next message has no symbol before it: a repeat there is an error.
    Bytes lone;
    add(lone, {0xFF});
    addCompact(lone, PEER_QUOTE);
    const std::size_t before = rig.table.size();
    CHECK_FALSE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, lone)));
    CHECK(std::strstr(rig.error.message, "undefined") != nullptr);
    CHECK(rig.table.size() == before);
}

TEST_CASE("qtp: a repeat does not carry over from the message before") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));

    Bytes repeatOnly;
    add(repeatOnly, {0xFF});
    addCompact(repeatOnly, PEER_TRADE);
    CHECK_FALSE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, repeatOnly)));
    CHECK_FALSE(rig.subscribed("Trade", "AAPL"));
}

TEST_CASE("qtp: a HISTORY_ADD time is read and ignored") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    // The time follows the record id as a compact long: here the times of the three kinds of lengths.
    Bytes payload;
    addSymbol(payload, "AAPL");
    addCompact(payload, PEER_QUOTE);
    addCompact(payload, 1700000000000LL); // 6 bytes
    addSymbol(payload, "IBM");
    addCompact(payload, PEER_QUOTE);
    addCompact(payload, 0); // 1 byte
    addSymbol(payload, "MSFT");
    addCompact(payload, PEER_TRADE);
    addCompact(payload, INT64_MIN); // 9 bytes
    addSymbol(payload, "GOOG");
    addCompact(payload, PEER_TRADE);
    addCompact(payload, -1);

    REQUIRE(rig.feed(frame(MESSAGE_HISTORY_ADD_SUBSCRIPTION, payload)));
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.subscribed("Quote", "IBM"));
    CHECK(rig.subscribed("Trade", "MSFT"));
    CHECK(rig.subscribed("Trade", "GOOG"));
    CHECK(rig.contracts("Quote", "AAPL") == HISTORY);
    CHECK(rig.table.size() == 4);

    // HISTORY_REMOVE has no time: the same layout as the other removals.
    REQUIRE(rig.feed(subscription(MESSAGE_HISTORY_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}, {"IBM", PEER_QUOTE}})));
    CHECK(rig.table.size() == 2);

    // A HISTORY_ADD whose time is missing is truncated.
    Bytes noTime;
    addSymbol(noTime, "AAPL");
    addCompact(noTime, PEER_QUOTE);
    CHECK_FALSE(rig.feed(frame(MESSAGE_HISTORY_ADD_SUBSCRIPTION, noTime)));
}

TEST_CASE("qtp: penta and string symbols match what the writer holds for the same symbol") {
    const std::string symbols[] = {
        "",                    // the empty symbol: a cipher
        "A",                   // one 5-bit char
        "AAPL",                // 20 bits
        "BRK.B",               // '.' is a 5-bit code
        "/ESZ6",               // '/' first, 25 bits
        "/ABCDEF",             // '/' first, 35 bits: the cipher of the second range
        "$XYZ",                // '$' first
        "$ABCDEF",             // '$' first, 35 bits: the cipher of the third range
        "a",                   // a 10-bit char
        "ab c",                // 10-bit chars and a space
        "AB1",                 // 5-bit and 10-bit
        "ABCDEFG",             // 35 bits and not '/' or '$': no cipher, a string
        "EUR/USD",             // the same
        "ABCDEFGH",            // 8 chars: a string
        "ab`c",                // the char that penta lacks: a string
        "SPX_Index_Long_Name", // long
        "\xC3\xA4\xC3\xB6",    // non-ASCII, 2-byte chars
        "\xE2\x82\xAC",        // a 3-byte char
        "\xF0\x9F\x98\x80X",   // a char beyond the BMP: a surrogate pair of 6 bytes in CESU-8
        "\xD0\x9F\xD1\x80",    // Cyrillic
    };

    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    for (const std::string &symbol : symbols) {
        REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{symbol, PEER_QUOTE}})));
    }

    CHECK(rig.table.size() == sizeof(symbols) / sizeof(symbols[0]));

    for (const std::string &symbol : symbols) {
        CHECK_MESSAGE(rig.subscribed("Quote", symbol), "symbol '" << symbol << "'");
        CHECK_MESSAGE(!rig.subscribed("Trade", symbol), "symbol '" << symbol << "'");
    }

    // The ciphers of the changes are those of the writer, and the strings carry the form that the writer holds.
    REQUIRE(rig.allChanges.size() == sizeof(symbols) / sizeof(symbols[0]));

    for (std::size_t i = 0; i < rig.allChanges.size(); i++) {
        const WriterSymbol writer = writerSymbol(symbols[i]);
        CHECK(rig.allChanges[i].cipher == writer.cipher);
        CHECK(rig.allChanges[i].symbol == writer.form);
    }

    // Symbols that look alike are different keys.
    for (const char *other : {"AAP", "AAPLX", "aapl", "/ESZ5", "ABCDEFH", "EUR/USE", "\xC3\xA4", "\xF0\x9F\x98\x81X"}) {
        CHECK_MESSAGE(!rig.subscribed("Quote", other), "symbol '" << other << "'");
    }

    // The removal of each of them.
    for (const std::string &symbol : symbols) {
        REQUIRE(rig.feed(subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{symbol, PEER_QUOTE}})));
        CHECK_MESSAGE(!rig.subscribed("Quote", symbol), "symbol '" << symbol << "'");
    }

    CHECK(rig.table.empty());
}

TEST_CASE("qtp: the other wire forms of a symbol mean the same symbol") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    // A UTF-8 string (FC, the length in bytes) of a symbol that a cipher holds: it is that cipher. A non-ASCII one
    // and a char beyond the BMP match the CESU-8 form of the writer.
    Bytes payload;
    add(payload, {0xFC, 0x03, 'A', 'B', 'C'});
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFC, 0x02, 0xC3, 0xA4});
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFC, 0x05, 0xF0, 0x9F, 0x98, 0x80, 'X'});
    addCompact(payload, PEER_QUOTE);
    // A CESU-8 string (FD, the length in UTF-16 units) of a symbol that a cipher holds, and the empty symbol (FE).
    add(payload, {0xFD, 0x02, 'I', 'B'});
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFE});
    addCompact(payload, PEER_QUOTE);
    // A symbol in the form of a string that is the surrogate pair in 3-byte units, as the writer writes it.
    add(payload, {0xFD, 0x03, 0xED, 0xA0, 0xBD, 0xED, 0xB8, 0x80, 'Y'});
    addCompact(payload, PEER_TRADE);

    // An event flags prefix (F9 and new flags) before the symbol "Z" (the 5-bit code 26 = 0x1A in 15 bits: 00 1A).
    add(payload, {0xF9, 0x04, 0x00, 0x1A});
    addCompact(payload, PEER_TRADE);

    REQUIRE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload)));
    CHECK(rig.subscribed("Quote", "ABC"));
    CHECK(rig.subscribed("Quote", "\xC3\xA4"));
    CHECK(rig.subscribed("Quote", "\xF0\x9F\x98\x80X"));
    CHECK(rig.subscribed("Quote", "IB"));
    CHECK(rig.subscribed("Quote", ""));
    CHECK(rig.subscribed("Trade", "\xF0\x9F\x98\x80Y"));
    CHECK(rig.subscribed("Trade", "Z"));
    CHECK(rig.table.size() == 7);
}

TEST_CASE("qtp: pentas that have no cipher are strings, and the 35-bit forms with a slash or a dollar are ciphers") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    // A 35-bit penta on the wire is 11110xxx and 32 bits: ABCDEFG has no cipher, /ABCDEF and $ABCDEF have.
    Bytes payload;

    for (const char *symbol : {"ABCDEFG", "/ABCDEF", "$ABCDEF"}) {
        const std::uint64_t penta = pentaOf(symbol);
        add(payload, {static_cast<unsigned>(0xF0 | (penta >> 32))});
        add(payload, {static_cast<unsigned>(penta >> 24 & 0xFF), static_cast<unsigned>(penta >> 16 & 0xFF),
                      static_cast<unsigned>(penta >> 8 & 0xFF), static_cast<unsigned>(penta & 0xFF)});
        addCompact(payload, PEER_QUOTE);
    }

    // The 30-bit form of a symbol that fits 15 bits (not shortest, but QD reads it), and the 20-bit one.
    add(payload, {0x80, 0x00, 0x00, 0x1A}); // 10 + 24 bits: the penta 0x1A, the symbol "Z"
    addCompact(payload, PEER_QUOTE);

    REQUIRE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload)));
    CHECK(rig.subscribed("Quote", "ABCDEFG"));
    CHECK(rig.subscribed("Quote", "/ABCDEF"));
    CHECK(rig.subscribed("Quote", "$ABCDEF"));
    CHECK(rig.subscribed("Quote", "Z"));
    CHECK(rig.allChanges[0].cipher == 0);
    CHECK(rig.allChanges[1].cipher != 0);
}

TEST_CASE("qtp: the event flags prefix of a symbol is read") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    Bytes payload;
    add(payload, {0xF9, 0x02}); // new flags 2
    addSymbol(payload, "AAPL");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xF8}); // the most recently used flags
    addSymbol(payload, "IBM");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xF8, 0xFF}); // flags and a repeat
    addCompact(payload, PEER_TRADE);

    REQUIRE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload)));
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.subscribed("Quote", "IBM"));
    CHECK(rig.subscribed("Trade", "IBM"));

    Bytes duplicated;
    add(duplicated, {0xF8, 0xF8});
    addSymbol(duplicated, "AAPL");
    addCompact(duplicated, PEER_QUOTE);
    CHECK_FALSE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, duplicated)));
}

TEST_CASE("qtp: an ADD whose symbol carries the REMOVE_SYMBOL flag still subscribes, as in QD") {
    // BinaryQTPParser.parseSubscription reads the flags of the symbol and then sets them from the message type
    // (REMOVE_SYMBOL for a REMOVE message only), so the flags of the message never turn an ADD into a remove.
    constexpr unsigned REMOVE_SYMBOL = 0x20;

    for (const std::int32_t type : {MESSAGE_TICKER_ADD_SUBSCRIPTION, MESSAGE_STREAM_ADD_SUBSCRIPTION}) {
        Rig rig;
        REQUIRE(rig.feed(standardRecords()));

        Bytes payload;
        add(payload, {0xF9, REMOVE_SYMBOL}); // new flags: REMOVE_SYMBOL
        addSymbol(payload, "AAPL");
        addCompact(payload, PEER_QUOTE);
        add(payload, {0xF8}); // the same flags again
        addSymbol(payload, "IBM");
        addCompact(payload, PEER_QUOTE);

        REQUIRE(rig.feed(frame(type, payload)));
        CHECK(rig.subscribed("Quote", "AAPL"));
        CHECK(rig.subscribed("Quote", "IBM"));
        REQUIRE(rig.allChanges.size() == 2);
        CHECK(rig.allChanges[0].add);
        CHECK(rig.allChanges[1].add);
    }
}

TEST_CASE("qtp: a subscription of a record the peer did not describe or the scheme lacks is ignored") {
    Rig rig;
    REQUIRE(rig.feed(describeRecords({{PEER_QUOTE, "Quote"}, {9, "NoSuchRecord"}})));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION,
                                  {{"AAPL", 9}, {"IBM", 77}, {"MSFT", PEER_QUOTE}, {"GOOG", -1 + 0}})));
    CHECK(rig.table.size() == 1);
    CHECK(rig.subscribed("Quote", "MSFT"));
    CHECK(rig.events.changes.size() == 1);
    CHECK(rig.inbound.stats().subscriptions == 1);
    CHECK(rig.inbound.stats().ignoredSubscriptions == 3);
    CHECK(rig.inbound.stats().unknownRecordNames == 1);
    CHECK_FALSE(rig.inbound.failed());

    // Before any description everything is ignored, and nothing fails.
    Rig fresh;
    REQUIRE(fresh.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", 0}, {"IBM", 1}})));
    CHECK(fresh.table.empty());
    CHECK(fresh.inbound.stats().ignoredSubscriptions == 2);
}

TEST_CASE("qtp: a REMOVE of what was never added changes nothing") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION,
                                  {{"AAPL", PEER_QUOTE}, {"EUR/USD", PEER_QUOTE}, {"*", PEER_QUOTE}})));
    CHECK(rig.table.empty());
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));
    REQUIRE(rig.feed(subscription(MESSAGE_STREAM_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));
    CHECK(rig.contracts("Quote", "AAPL") == TICKER);
}

// ---- framing ----

TEST_CASE("qtp: empty heartbeats, heartbeats with a payload and zero-length messages") {
    Rig rig;
    Bytes bytes;
    add(bytes, {0x00});             // a message of length 0: a heartbeat
    add(bytes, {0x01, 0x00});       // length 1, type 0 (HEARTBEAT), no payload: an empty heartbeat
    add(bytes, {0x04, 0x00, 0x01, 0x83, 0xE8}); // type 0; content bits 1: the time, compact 0x83E8 = 1000
    add(bytes, {0x00});

    CHECK(rig.feed(bytes));
    CHECK(rig.events.heartbeats == 4);
    CHECK(rig.inbound.stats().heartbeats == 4);
    CHECK(rig.inbound.stats().messages == 4);
    CHECK(rig.events.changes.empty());
    CHECK_FALSE(rig.events.protocolChanged);
    CHECK(rig.inbound.bufferedSize() == 0);

    // The other marks: bits 2, 4 and 8 each a compact int.
    CHECK(rig.feed({0x05, 0x00, 0x0E, 0x01, 0x02, 0x03}));
    CHECK(rig.events.heartbeats == 1);

    // A truncated heartbeat: the time bit and no time.
    CHECK_FALSE(rig.feed({0x02, 0x00, 0x01}));
    CHECK(rig.inbound.failed());
}

TEST_CASE("qtp: a message of an unknown or unread type is skipped") {
    Rig rig;
    Bytes bytes;
    addBytes(bytes, frame(99, {0x01, 0x02, 0x03}));                 // a type that does not exist
    addBytes(bytes, frame(qtp::MESSAGE_RAW_DATA, {0xFF, 0xFF}));    // data: not for this reader
    addBytes(bytes, frame(10, {0x00}));                            // TICKER_DATA
    addBytes(bytes, frame(4, {0x01, 0x02}));                       // PART
    addBytes(bytes, frame(52, {}));                                // an RMI message
    addBytes(bytes, frame(3, {0x05}));                             // DESCRIBE_RESERVED
    addBytes(bytes, frame(61, {0x05}));                            // TEXT_FORMAT
    addBytes(bytes, frame(100000, {0x05}));                        // a type of 3 bytes
    addBytes(bytes, standardRecords());
    addBytes(bytes, subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}}));

    CHECK(rig.feed(bytes));
    CHECK(rig.inbound.stats().messages == 10);
    CHECK(rig.inbound.stats().skippedMessages == 6);
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK_FALSE(rig.inbound.failed());
}

TEST_CASE("qtp: bytes fed one at a time give the result of one feed") {
    Bytes stream;
    add(stream, {0x00});
    addBytes(stream, distributorProtocol("hs"));
    addBytes(stream, standardRecords());
    addBytes(stream, subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION,
                                  {{"AAPL", PEER_QUOTE}, {"EUR/USD", PEER_TRADE}, {"IBM", PEER_QUOTE}}));
    addBytes(stream, subscription(MESSAGE_HISTORY_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE, 1700000000000LL}}));
    addBytes(stream, frame(99, Bytes(300, 0xAB)));
    add(stream, {0x01, 0x00});
    addBytes(stream, subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{"IBM", PEER_QUOTE}}));
    addBytes(stream, subscription(MESSAGE_STREAM_ADD_SUBSCRIPTION, {{"\xF0\x9F\x98\x80X", PEER_QUOTE}, {"*", PEER_TRADE}}));

    Rig whole;
    REQUIRE(whole.feed(stream));
    CHECK(whole.table.size() == 4); // AAPL, EUR/USD, the string of Quote and the wildcard of Trade; IBM is removed
    CHECK(whole.allChanges.size() == 7);
    CHECK(whole.inbound.bufferedSize() == 0);

    for (const std::size_t chunk : {std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{7}, std::size_t{64}}) {
        Rig pieces;
        std::uint32_t heartbeats = 0;
        bool protocol = false;

        for (std::size_t at = 0; at < stream.size(); at += chunk) {
            const std::size_t size = std::min(chunk, stream.size() - at);
            const Bytes part(stream.begin() + static_cast<std::ptrdiff_t>(at),
                             stream.begin() + static_cast<std::ptrdiff_t>(at + size));
            REQUIRE_MESSAGE(pieces.feed(part), "chunk " << chunk << " at " << at << ": " << pieces.error.message);
            heartbeats += pieces.events.heartbeats;
            protocol = protocol || pieces.events.protocolChanged;
        }

        CHECK_MESSAGE(heartbeats == 2, "chunk " << chunk);
        CHECK(protocol);
        CHECK(pieces.inbound.bufferedSize() == 0);
        CHECK(pieces.inbound.peer().acceptsData);
        CHECK(pieces.inbound.peer().hasEventFlags);
        CHECK(pieces.table.size() == whole.table.size());
        CHECK(pieces.allChanges.size() == whole.allChanges.size());
        CHECK(pieces.inbound.stats().messages == whole.inbound.stats().messages);
        CHECK(pieces.inbound.stats().skippedMessages == whole.inbound.stats().skippedMessages);

        for (std::size_t i = 0; i < whole.allChanges.size() && i < pieces.allChanges.size(); i++) {
            CHECK(pieces.allChanges[i].record == whole.allChanges[i].record);
            CHECK(pieces.allChanges[i].contract == whole.allChanges[i].contract);
            CHECK(pieces.allChanges[i].add == whole.allChanges[i].add);
            CHECK(pieces.allChanges[i].cipher == whole.allChanges[i].cipher);
            CHECK(pieces.allChanges[i].symbol == whole.allChanges[i].symbol);
        }

        CHECK(pieces.subscribed("Quote", "AAPL"));
        CHECK(pieces.subscribed("Trade", "EUR/USD"));
        CHECK_FALSE(pieces.subscribed("Quote", "IBM"));
        CHECK(pieces.subscribed("Quote", "\xF0\x9F\x98\x80X"));
        CHECK(pieces.subscribed("Trade", "ANY"));
    }
}

TEST_CASE("qtp: a message that is cut waits in a buffer that holds only that message") {
    Rig rig;
    const Bytes message = subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}});
    REQUIRE(rig.feed(standardRecords()));

    // Everything but the last byte: nothing is reported, the bytes are held.
    const Bytes head(message.begin(), message.end() - 1);
    REQUIRE(rig.feed(head));
    CHECK(rig.events.changes.empty());
    CHECK(rig.inbound.bufferedSize() == head.size());

    // The last byte and a whole message after it, in one feed.
    Bytes rest = {message.back()};
    addBytes(rest, subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"IBM", PEER_QUOTE}}));
    REQUIRE(rig.feed(rest));
    CHECK(rig.events.changes.size() == 2);
    CHECK(rig.inbound.bufferedSize() == 0);

    // A cut length: the first byte of a 2-byte length, the rest later.
    Bytes big;
    addBytes(big, frame(99, Bytes(100, 1)));
    REQUIRE(big[0] == 0x80); // the length 101 needs two bytes (0x80 0x65)
    REQUIRE(rig.feed(Bytes(big.begin(), big.begin() + 1)));
    CHECK(rig.inbound.bufferedSize() == 1);
    REQUIRE(rig.feed(Bytes(big.begin() + 1, big.end())));
    CHECK(rig.inbound.bufferedSize() == 0);
    CHECK(rig.inbound.stats().skippedMessages == 1);
}

TEST_CASE("qtp: a feed of nothing does nothing") {
    Rig rig;
    CHECK(rig.inbound.feed(nullptr, 0, rig.events, rig.error));
    CHECK(rig.feed(Bytes()));
    CHECK(rig.inbound.stats().messages == 0);
}

// ---- errors ----

TEST_CASE("qtp: a message longer than the limit fails as soon as its length is read") {
    Rig rig(64);

    // The largest message passes; a longer one is refused before its body arrives.
    CHECK(rig.feed(frame(99, Bytes(62, 0)))); // type 99 takes 2 bytes: the body is 64
    Bytes header;
    addCompact(header, 65);
    CHECK_FALSE(rig.feed(header));
    CHECK(rig.error.code != 0);
    CHECK(std::strstr(rig.error.message, "beyond 64") != nullptr);
    CHECK(rig.inbound.failed());

    // The default limit.
    Rig standard;
    Bytes huge;
    addCompact(huge, static_cast<std::int64_t>(qtp::DEFAULT_MAX_MESSAGE_SIZE) + 1);
    CHECK_FALSE(standard.feed(huge));

    Rig edge;
    Bytes largest;
    addCompact(largest, static_cast<std::int64_t>(qtp::DEFAULT_MAX_MESSAGE_SIZE));
    CHECK(edge.feed(largest));
    CHECK(edge.inbound.bufferedSize() == largest.size());

    // An absurd length, and a negative one (the compact byte 7F is -1).
    for (const Bytes &bytes : {Bytes{0xFF, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, Bytes{0x7F}, Bytes{0xF7, 0xFF, 0xFF, 0xFF, 0xFF}}) {
        Rig absurd;
        CHECK_FALSE(absurd.feed(bytes));
        CHECK(absurd.inbound.bufferedSize() == 0);
    }
}

TEST_CASE("qtp: a length cut across feeds is checked when it is complete") {
    Rig rig(64);
    Bytes header;
    addCompact(header, 5000); // two bytes
    REQUIRE(header.size() == 2);
    CHECK(rig.feed(Bytes(header.begin(), header.begin() + 1)));
    CHECK_FALSE(rig.feed(Bytes(header.begin() + 1, header.end())));
}

TEST_CASE("qtp: a bad magic fails the DESCRIBE_PROTOCOL") {
    Bytes payload;
    add(payload, {'D', 'X', 'P', '2'});
    addCompact(payload, 0);
    addCompact(payload, 0);
    addCompact(payload, 0);

    Rig rig;
    CHECK_FALSE(rig.feed(frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, payload)));
    CHECK(std::strstr(rig.error.message, "magic") != nullptr);
    CHECK(std::strstr(rig.error.message, "type 1") != nullptr);
    CHECK_FALSE(rig.inbound.peer().described);

    Rig shortMagic;
    CHECK_FALSE(shortMagic.feed(frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, {'D', 'X'})));
}

TEST_CASE("qtp: a truncated DESCRIBE_PROTOCOL fails and describes nothing") {
    // The payload of a good description, cut at each point and framed again: every cut fails (the counts of the lists
    // promise more) and describes nothing.
    const Bytes good = distributorProtocol("hs");
    const unsigned char *p = good.data();
    std::int64_t length = 0;
    std::int64_t type = 0;
    REQUIRE(enc::getCompactLong(p, good.data() + good.size(), length));
    REQUIRE(enc::getCompactLong(p, good.data() + good.size(), type));
    const Bytes payload(p, good.data() + good.size());

    for (std::size_t cut = 0; cut < payload.size(); cut++) {
        Rig rig;
        const Bytes part(payload.begin(), payload.begin() + static_cast<std::ptrdiff_t>(cut));
        CHECK_FALSE_MESSAGE(rig.feed(frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, part)), "cut at " << cut);
        CHECK_FALSE(rig.inbound.peer().described);
        CHECK(rig.inbound.failed());
    }

    // Cut inside the first property: surely an error.
    Bytes cutProperty;
    add(cutProperty, {'D', 'X', 'P', '3', 0x02, 0x04, 't', 'y'});
    Rig rig;
    CHECK_FALSE(rig.feed(frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, cutProperty)));
    CHECK_FALSE(rig.inbound.peer().described);
}

TEST_CASE("qtp: a truncated or corrupt subscription fails and reports nothing of its message") {
    struct Case {
        const char *what;
        Bytes payload;
    };

    Bytes goodThenCutSymbol;
    addSymbol(goodThenCutSymbol, "AAPL");
    addCompact(goodThenCutSymbol, PEER_QUOTE);
    add(goodThenCutSymbol, {0xE0, 0x86}); // a 20-bit penta of 2 bytes missing one

    Bytes goodThenCutId;
    addSymbol(goodThenCutId, "AAPL");
    addCompact(goodThenCutId, PEER_QUOTE);
    addSymbol(goodThenCutId, "IBM");
    add(goodThenCutId, {0xC0, 0x01}); // a compact int of 3 bytes with 2 present

    Bytes noId;
    addSymbol(noId, "AAPL"); // the record id is missing

    Bytes cutString;
    add(cutString, {0xFD, 0x05, 'a', 'b'});

    Bytes cutUtf;
    add(cutUtf, {0xFC, 0x09, 'a'});

    Bytes badChar;
    add(badChar, {0xFD, 0x01, 0xC3, 0x28}); // a continuation byte that is not one
    addCompact(badChar, PEER_QUOTE);

    Bytes reserved;
    add(reserved, {0xC5, 0x00, 0x00});
    addCompact(reserved, PEER_QUOTE);

    Bytes negativeLength;
    add(negativeLength, {0xFD, 0x7F});
    addCompact(negativeLength, PEER_QUOTE);

    const Case cases[] = {{"a symbol cut inside", goodThenCutSymbol}, {"a record id cut inside", goodThenCutId},
                          {"no record id", noId},                      {"a string cut inside", cutString},
                          {"a UTF-8 string cut", cutUtf},              {"a bad UTF char", badChar},
                          {"a reserved prefix", reserved},             {"a negative length", negativeLength}};

    for (const Case &testCase : cases) {
        for (const std::int32_t type : {MESSAGE_TICKER_ADD_SUBSCRIPTION, MESSAGE_STREAM_REMOVE_SUBSCRIPTION,
                                        MESSAGE_HISTORY_ADD_SUBSCRIPTION}) {
            Rig rig;
            REQUIRE(rig.feed(standardRecords()));
            CHECK_FALSE_MESSAGE(rig.feed(frame(type, testCase.payload)), testCase.what << ", type " << type);
            CHECK_MESSAGE(rig.events.changes.empty(), testCase.what);
            CHECK_MESSAGE(rig.table.empty(), testCase.what);
            CHECK_MESSAGE(rig.inbound.stats().subscriptions == 0, testCase.what);
            CHECK_MESSAGE(std::strstr(rig.error.message, "Corrupted QTP message of type") != nullptr, rig.error.message);
        }
    }
}

TEST_CASE("qtp: a message with a type that does not fit fails") {
    Rig rig;
    CHECK_FALSE(rig.feed({0x01, 0x7F}));       // the type -1
    Rig large;
    Bytes message;
    addCompact(message, 6);
    addCompact(message, 0x80000000LL);          // 5 bytes of type: beyond an int
    message.push_back(0);
    CHECK_FALSE(large.feed(message));

    Rig cut;
    CHECK_FALSE(cut.feed({0x01, 0xC0}));        // the type is a 3-byte number in a message of 1 byte
}

TEST_CASE("qtp: after a failure every feed fails with the same error until reset") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    CHECK_FALSE(rig.feed({0x01, 0x7F}));
    const std::string first = rig.error.message;
    CHECK_FALSE(first.empty());

    // Even a good message is refused: the connection is to be closed.
    CHECK_FALSE(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));
    CHECK(first == rig.error.message);
    CHECK(rig.table.empty());

    // A reset makes the parser ready for a new connection: no records, no peer, no failure.
    rig.inbound.reset();
    CHECK_FALSE(rig.inbound.failed());
    CHECK_FALSE(rig.inbound.peer().described);
    CHECK(rig.inbound.localRecordOf(PEER_QUOTE) == -1);
    CHECK(rig.inbound.stats().messages == 0);
    CHECK(rig.feed(standardRecords()));
    CHECK(rig.feed(subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}})));
    CHECK(rig.subscribed("Quote", "AAPL"));
}

TEST_CASE("qtp: what a failing feed parsed before the bad message is reported") {
    Rig rig;
    Bytes bytes = standardRecords();
    addBytes(bytes, subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}}));
    add(bytes, {0x01, 0x7F});
    addBytes(bytes, subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"IBM", PEER_QUOTE}}));

    CHECK_FALSE(rig.feed(bytes));
    CHECK(rig.subscribed("Quote", "AAPL"));
    CHECK_FALSE(rig.subscribed("Quote", "IBM"));
}

// ---- the table ----

TEST_CASE("qtp: the table keeps the records, the contracts and the kinds of symbol apart") {
    QtpSubscriptions table;
    const std::int32_t cipher = enc::pentaCipher("AAPL", 4);

    auto change = [](std::int32_t record, QtpContract contract, bool addIt, std::int32_t symbolCipher,
                     const std::string &symbol) {
        Change result;
        result.record = record;
        result.contract = contract;
        result.add = addIt;
        result.cipher = symbolCipher;
        result.symbol.assign(symbol.begin(), symbol.end());
        return result;
    };

    const std::string text = "\xFD\x03" "abc";
    const auto *bytes = reinterpret_cast<const unsigned char *>(text.data());

    applyChange(table, change(1, QtpContract::TICKER, true, cipher, ""));
    applyChange(table, change(1, QtpContract::TICKER, true, cipher, "")); // twice: still one
    applyChange(table, change(2, QtpContract::HISTORY, true, 0, text));
    CHECK(table.size() == 2);
    CHECK(table.isSubscribed(1, cipher, nullptr, 0));
    CHECK_FALSE(table.isSubscribed(2, cipher, nullptr, 0));
    CHECK_FALSE(table.isSubscribed(0, cipher, nullptr, 0));
    CHECK_FALSE(table.isSubscribed(-1, cipher, nullptr, 0));
    CHECK(table.isSubscribed(2, 0, bytes, text.size()));
    CHECK_FALSE(table.isSubscribed(1, 0, bytes, text.size()));
    CHECK_FALSE(table.isSubscribed(2, 0, bytes, text.size() - 1));
    CHECK(table.contractsOf(2, 0, bytes, text.size()) == HISTORY);

    // The removal of another contract leaves it; the removal of its own clears it; a double removal is harmless.
    applyChange(table, change(1, QtpContract::STREAM, false, cipher, ""));
    CHECK(table.isSubscribed(1, cipher, nullptr, 0));
    applyChange(table, change(1, QtpContract::TICKER, false, cipher, ""));
    applyChange(table, change(1, QtpContract::TICKER, false, cipher, ""));
    CHECK_FALSE(table.isSubscribed(1, cipher, nullptr, 0));
    applyChange(table, change(2, QtpContract::HISTORY, false, 0, text));
    CHECK(table.size() == 0);

    // A removal of a wildcard of a record that has none, with the table empty and with other wildcards.
    applyChange(table, change(5, QtpContract::TICKER, false, enc::wildcardCipher(), ""));
    CHECK(table.empty());
    applyChange(table, change(300, QtpContract::TICKER, true, enc::wildcardCipher(), ""));
    CHECK(table.size() == 1);
    CHECK(table.isSubscribed(300, cipher, nullptr, 0));
    CHECK(table.isSubscribed(300, 0, bytes, text.size()));
    CHECK_FALSE(table.isSubscribed(299, cipher, nullptr, 0));
    CHECK_FALSE(table.isSubscribed(301, cipher, nullptr, 0));
    applyChange(table, change(5, QtpContract::TICKER, false, enc::wildcardCipher(), ""));
    CHECK(table.size() == 1);

    table.clear();
    CHECK(table.empty());
    CHECK_FALSE(table.isSubscribed(300, cipher, nullptr, 0));
}

TEST_CASE("qtp: the table holds many symbols and answers each") {
    QtpSubscriptions table;
    std::vector<Change> changes;

    // Ciphers over several records, strings of many lengths in two contracts.
    // Every third symbol is long, a string; the others are ciphers.
    auto symbolOf = [](std::int32_t i) {
        return i % 3 == 0 ? "LongSymbolName" + std::to_string(i) : "S" + std::to_string(i);
    };

    for (std::int32_t i = 0; i < 3000; i++) {
        const WriterSymbol writer = writerSymbol(symbolOf(i));
        Change change;
        change.record = i % 5;
        change.contract = i % 2 == 0 ? QtpContract::TICKER : QtpContract::STREAM;
        change.cipher = writer.cipher;
        change.symbol.assign(writer.form.begin(), writer.form.end());
        changes.push_back(change);
    }

    for (const Change &change : changes) {
        CHECK(applyChange(table, change));
    }

    CHECK(table.size() == 3000);

    for (std::int32_t i = 0; i < 3000; i++) {
        const WriterSymbol writer = writerSymbol(symbolOf(i));
        const std::uint8_t expected = i % 2 == 0 ? TICKER : STREAM;
        CHECK(table.contractsOf(i % 5, writer.cipher, writer.form.data(), writer.form.size()) == expected);
        CHECK(table.contractsOf((i + 1) % 5, writer.cipher, writer.form.data(), writer.form.size()) == 0);
    }

    for (Change &change : changes) {
        change.add = false;
        applyChange(table, change);
    }

    CHECK(table.empty());
}

// ---- the bounds of what a peer can make the part hold ----

TEST_CASE("qtp: a long symbol repeated by thousands of records is stored once in the batch") {
    QtpInbound inbound(scheme::RECORDS, scheme::RECORD_COUNT);
    QtpEvents events;
    QtpSubscriptions table;
    Error error;
    REQUIRE(inbound.feed(standardRecords().data(), standardRecords().size(), events, error));

    // One symbol of about 50 KB that no cipher holds, then 24000 repeats (a byte FF and a record id each) in one
    // message: the message stays under the limit of 100000 bytes, and without sharing its changes would copy about
    // 1.2 GB of the symbol.
    const std::string longSymbol(50000, 'X');
    const WriterSymbol writer = writerSymbol(longSymbol);
    REQUIRE(writer.cipher == 0);
    constexpr std::size_t REPEATS = 24000;
    Bytes payload;
    addSymbol(payload, longSymbol);
    addCompact(payload, PEER_QUOTE);

    for (std::size_t i = 0; i < REPEATS; i++) {
        add(payload, {0xFF});
        addCompact(payload, i % 2 == 0 ? PEER_TRADE : PEER_QUOTE);
    }

    const Bytes message = frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload);
    REQUIRE(message.size() < qtp::DEFAULT_MAX_MESSAGE_SIZE);
    events.clear();
    REQUIRE_MESSAGE(inbound.feed(message.data(), message.size(), events, error), error.message);

    const SubscriptionBatch &batch = events.changes;
    REQUIRE(batch.size() == REPEATS + 1);
    // The bytes of the batch are about one copy of the symbol, and so is what a message adds in any case.
    CHECK_MESSAGE(batch.byteSize() <= writer.form.size() + 16, "the batch holds " << batch.byteSize() << " bytes");
    CHECK(batch.byteSize() >= writer.form.size());

    for (std::size_t i = 0; i < batch.size(); i++) {
        const SubscriptionChange &change = batch[i];
        REQUIRE(change.cipher == 0);
        REQUIRE(change.symbolSize == writer.form.size());

        if (i % 997 == 0 || i + 1 == batch.size()) {
            CHECK(std::memcmp(batch.symbolOf(change), writer.form.data(), writer.form.size()) == 0);
        }
    }

    CHECK(batch[0].record == indexOf("Quote"));
    CHECK(batch[1].record == indexOf("Trade"));
    CHECK(batch[2].record == indexOf("Quote"));

    REQUIRE(table.apply(batch));
    CHECK(table.size() == 2);
    CHECK(table.isSubscribed(indexOf("Quote"), 0, writer.form.data(), writer.form.size()));
    CHECK(table.isSubscribed(indexOf("Trade"), 0, writer.form.data(), writer.form.size()));
    CHECK_FALSE(table.isSubscribed(indexOf("Quote"), 0, writer.form.data(), writer.form.size() - 1));
}

TEST_CASE("qtp: the symbol runs of one message share their bytes run by run, and a failed message drops them") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    // Two string symbols with repeats between, an ignored record (undescribed id) among them, a cipher symbol, and the
    // first string again after another run: it is stored anew.
    Bytes payload;
    addSymbol(payload, "LongSymbolA");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFF});
    addCompact(payload, 55);
    add(payload, {0xFF});
    addCompact(payload, PEER_TRADE);
    addSymbol(payload, "AAPL");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFF});
    addCompact(payload, PEER_TRADE);
    addSymbol(payload, "LongSymbolB");
    addCompact(payload, PEER_QUOTE);
    add(payload, {0xFF});
    addCompact(payload, PEER_TRADE);
    REQUIRE(rig.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload)));
    REQUIRE(rig.allChanges.size() == 6);

    const WriterSymbol a = writerSymbol("LongSymbolA");
    const WriterSymbol b = writerSymbol("LongSymbolB");
    CHECK(rig.allChanges[0].symbol == a.form);
    CHECK(rig.allChanges[1].symbol == a.form);
    CHECK(rig.allChanges[2].cipher == writerSymbol("AAPL").cipher);
    CHECK(rig.allChanges[3].cipher == writerSymbol("AAPL").cipher);
    CHECK(rig.allChanges[4].symbol == b.form);
    CHECK(rig.allChanges[5].symbol == b.form);
    CHECK(rig.events.changes.byteSize() == a.form.size() + b.form.size());

    // A message that fails after its symbols were stored leaves nothing in the batch.
    Bytes bad;
    addSymbol(bad, "LongSymbolA");
    addCompact(bad, PEER_QUOTE);
    add(bad, {0xFF});
    addCompact(bad, PEER_TRADE);
    add(bad, {0xFF}); // no record id after the repeat
    const Bytes badMessage = frame(MESSAGE_STREAM_ADD_SUBSCRIPTION, bad);
    rig.events.clear();
    CHECK_FALSE(rig.inbound.feed(badMessage.data(), badMessage.size(), rig.events, rig.error));
    CHECK(rig.events.changes.size() == 0);
    CHECK(rig.events.changes.byteSize() == 0);
}

TEST_CASE("qtp: a DESCRIBE_PROTOCOL with tens of thousands of ids keeps the small ones and ignores the rest") {
    Rig rig(1u << 22);
    Bytes payload;
    add(payload, {'D', 'X', 'P', '3'});
    addCompact(payload, 0); // no properties

    // The messages that the peer sends: the ids 0 to 39999, each with an empty name and no properties.
    constexpr int SENDS = 40000;
    addCompact(payload, SENDS);

    for (int id = 0; id < SENDS; id++) {
        addCompact(payload, id);
        addText(payload, "");
        addCompact(payload, 0);
    }

    // The messages that it receives: a long run of ids far beyond the range, then the ones that matter.
    const int known[] = {5, 11, 12, 16, 17, 21, 22};
    constexpr int FAR = 30000;
    addCompact(payload, FAR + 7);

    for (int i = 0; i < FAR; i++) {
        addCompact(payload, 1000000 + i);
        addText(payload, "");
        addCompact(payload, 0);
    }

    for (const int id : known) {
        addCompact(payload, id);
        addText(payload, "");
        addCompact(payload, 0);
    }

    const Bytes message = frame(qtp::MESSAGE_DESCRIBE_PROTOCOL, payload);
    const auto start = std::chrono::steady_clock::now();
    REQUIRE_MESSAGE(rig.feed(message), rig.error.message);
    // Linear work: the quadratic scan of the lists took many seconds for this on a slow machine.
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));

    const QtpPeer &peer = rig.inbound.peer();
    CHECK(peer.described);
    CHECK(peer.sends.size() == static_cast<std::size_t>(qtp::MESSAGE_ID_LIMIT));
    CHECK(peer.sendsMessage(0));
    CHECK(peer.sendsMessage(qtp::MESSAGE_ID_LIMIT - 1));
    CHECK_FALSE(peer.sendsMessage(qtp::MESSAGE_ID_LIMIT));
    CHECK_FALSE(peer.sendsMessage(SENDS - 1));
    CHECK(peer.receives.size() == 7);
    CHECK_FALSE(peer.receivesMessage(1000000));

    for (const int id : known) {
        CHECK(peer.receivesMessage(id));
    }

    CHECK(peer.acceptsData);

    // The same message again, and another one: the sets stay at their size.
    REQUIRE(rig.feed(message));
    CHECK(rig.inbound.peer().sends.size() == static_cast<std::size_t>(qtp::MESSAGE_ID_LIMIT));
    CHECK(rig.inbound.peer().receives.size() == 7);
    REQUIRE(rig.feed(distributorProtocol("")));
    CHECK(rig.inbound.peer().sends.size() == static_cast<std::size_t>(qtp::MESSAGE_ID_LIMIT));
    CHECK(rig.inbound.peer().receives.size() == 11); // the 7 and the 4, 10, 15 and 20 of this message

    // The subscription ids and RAW_DATA register when they come with others in a small message.
    Rig small;
    REQUIRE(small.feed(describeProtocol({}, {}, {{5, "RAW_DATA"}, {11, ""}, {12, ""}, {16, ""}, {17, ""}, {21, ""}, {22, ""}})));
    CHECK(small.inbound.peer().acceptsData);

    for (const int id : known) {
        CHECK(small.inbound.peer().receivesMessage(id));
    }

    CHECK(small.inbound.peer().receives.size() == 7);
}

TEST_CASE("qtp: a limit on the subscriptions fails the change that does not fit, distinct from no memory") {
    const std::int32_t quote = indexOf("Quote");
    const std::int32_t trade = indexOf("Trade");
    auto change = [](std::int32_t record, const std::string &symbol, QtpContract contract, bool add) {
        const WriterSymbol writer = writerSymbol(symbol);
        Change result;
        result.record = record;
        result.contract = contract;
        result.add = add;
        result.cipher = writer.cipher;
        result.symbol.assign(writer.form.begin(), writer.form.end());
        return result;
    };

    QtpSubscriptions table;
    CHECK(table.limit() == QtpSubscriptions::UNLIMITED);
    table.setLimit(3);
    CHECK(table.failure() == QtpSubscriptions::Failure::NONE);

    // A cipher, a string and a wildcard fill it.
    CHECK(applyChange(table, change(quote, "AAPL", QtpContract::TICKER, true)));
    CHECK(applyChange(table, change(quote, "EUR/USD/LONGER/NAME", QtpContract::TICKER, true)));
    Change wildcard;
    wildcard.record = trade;
    wildcard.cipher = enc::wildcardCipher();
    CHECK(applyChange(table, wildcard));
    CHECK(table.size() == 3);
    CHECK(table.failure() == QtpSubscriptions::Failure::NONE);

    // What adds no entry still works: a contract more of a subscribed symbol, a REMOVE, a REMOVE of a stranger.
    CHECK(applyChange(table, change(quote, "AAPL", QtpContract::STREAM, true)));
    CHECK(applyChange(table, change(quote, "NOPE", QtpContract::TICKER, false)));

    // What would add one fails with the limit, for each kind, and changes nothing.
    CHECK_FALSE(applyChange(table, change(quote, "IBM", QtpContract::TICKER, true)));
    CHECK(table.failure() == QtpSubscriptions::Failure::LIMIT);
    CHECK_FALSE(applyChange(table, change(quote, "ANOTHER/LONG/STRING", QtpContract::TICKER, true)));
    CHECK(table.failure() == QtpSubscriptions::Failure::LIMIT);
    Change quoteWildcard = wildcard;
    quoteWildcard.record = quote;
    CHECK_FALSE(applyChange(table, quoteWildcard));
    CHECK(table.failure() == QtpSubscriptions::Failure::LIMIT);
    CHECK(table.size() == 3);
    CHECK(table.contractsOf(quote, writerSymbol("IBM").cipher, nullptr, 0) == 0);

    // A success clears the reason.
    CHECK(applyChange(table, change(quote, "AAPL", QtpContract::HISTORY, true)));
    CHECK(table.failure() == QtpSubscriptions::Failure::NONE);

    // A removal frees a place; the dead entry of the removed symbol comes back to life only inside the limit.
    CHECK(applyChange(table, change(quote, "AAPL", QtpContract::TICKER, false)));
    CHECK(applyChange(table, change(quote, "AAPL", QtpContract::STREAM, false)));
    CHECK(applyChange(table, change(quote, "AAPL", QtpContract::HISTORY, false)));
    CHECK(table.size() == 2);
    CHECK(applyChange(table, change(quote, "IBM", QtpContract::TICKER, true)));
    CHECK(table.size() == 3);
    CHECK_FALSE(applyChange(table, change(quote, "AAPL", QtpContract::TICKER, true))); // the dead entry
    CHECK(table.failure() == QtpSubscriptions::Failure::LIMIT);
    CHECK(table.size() == 3);

    // A batch stops at the change that does not fit.
    SubscriptionBatch batch;
    REQUIRE(batch.add(quote, QtpContract::TICKER, false, writerSymbol("IBM").cipher, nullptr, 0));
    REQUIRE(batch.add(quote, QtpContract::TICKER, true, writerSymbol("AAPL").cipher, nullptr, 0));
    REQUIRE(batch.add(quote, QtpContract::TICKER, true, writerSymbol("MSFT").cipher, nullptr, 0));
    CHECK_FALSE(table.apply(batch));
    CHECK(table.failure() == QtpSubscriptions::Failure::LIMIT);
    CHECK(table.size() == 3);

    // A lower limit than the size keeps what is there and refuses the new; clear() keeps the limit.
    table.setLimit(1);
    CHECK_FALSE(applyChange(table, change(quote, "TSLA", QtpContract::TICKER, true)));
    CHECK(table.size() == 3);
    table.clear();
    CHECK(table.limit() == 1);
    CHECK(applyChange(table, change(quote, "TSLA", QtpContract::TICKER, true)));
    CHECK_FALSE(applyChange(table, change(quote, "AAPL", QtpContract::TICKER, true)));

    QtpSubscriptions limited(2);
    CHECK(limited.limit() == 2);
}

TEST_CASE("qtp: a byte limit on the string symbols fails the change that does not fit, and a removal makes room") {
    const std::int32_t quote = indexOf("Quote");
    auto change = [&](const std::string &symbol, bool add) {
        const WriterSymbol writer = writerSymbol(symbol);
        Change result;
        result.record = quote;
        result.contract = QtpContract::TICKER;
        result.add = add;
        result.cipher = writer.cipher;
        result.symbol.assign(writer.form.begin(), writer.form.end());
        return result;
    };
    const std::string a(200, 'A');
    const std::string b(200, 'B');
    const std::string c(200, 'C');
    const std::size_t one = writerSymbol(a).form.size();

    QtpSubscriptions table;
    table.setByteLimit(2 * one);
    CHECK(applyChange(table, change(a, true)));
    CHECK(applyChange(table, change(b, true)));
    CHECK(table.symbolBytes() == 2 * one);
    CHECK_FALSE(applyChange(table, change(c, true)));
    CHECK(table.failure() == QtpSubscriptions::Failure::BYTE_LIMIT);
    CHECK(table.size() == 2);

    // A cipher keeps no bytes.
    CHECK(applyChange(table, change("AAPL", true)));
    CHECK(table.size() == 3);

    // A removal makes room: the bytes of the dead entry go when the next string needs them.
    CHECK(applyChange(table, change(a, false)));
    CHECK(applyChange(table, change(c, true)));
    CHECK(table.symbolBytes() == 2 * one);
    CHECK_FALSE(applyChange(table, change(a, true)));
    CHECK(table.failure() == QtpSubscriptions::Failure::BYTE_LIMIT);

    table.clear();
    CHECK(table.symbolBytes() == 0);
    CHECK(applyChange(table, change(a, true)));
}

TEST_CASE("qtp: a limit on the pending changes fails the feed with a sticky limit error") {
    // The parser keeps at most 5 changes in the events that the caller has not drained.
    QtpInbound inbound(scheme::RECORDS, scheme::RECORD_COUNT, qtp::DEFAULT_MAX_MESSAGE_SIZE, 5);
    QtpEvents events;
    Error error;
    const Bytes records = standardRecords();
    REQUIRE(inbound.feed(records.data(), records.size(), events, error));

    const Bytes three = subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION,
                                     {{"AAPL", PEER_QUOTE}, {"IBM", PEER_QUOTE}, {"MSFT", PEER_QUOTE}});
    REQUIRE(inbound.feed(three.data(), three.size(), events, error));
    CHECK(events.changes.size() == 3);

    // Two more still fit (the limit is on the total), and a drained batch starts from 0.
    const Bytes two = subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"TSLA", PEER_QUOTE}, {"EUR/USD", PEER_TRADE}});
    REQUIRE(inbound.feed(two.data(), two.size(), events, error));
    CHECK(events.changes.size() == 5);
    events.clear();
    REQUIRE(inbound.feed(three.data(), three.size(), events, error));
    CHECK(events.changes.size() == 3);

    // The next message would make 6: it fails whole, with a limit message that is not about memory.
    const Bytes more = subscription(MESSAGE_STREAM_ADD_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}, {"IBM", PEER_QUOTE}, {"MSFT", PEER_QUOTE}});
    CHECK_FALSE(inbound.feed(more.data(), more.size(), events, error));
    CHECK(inbound.failed());
    CHECK(error.code == DXFG_V4_QTP_ERROR_IO);
    CHECK(std::strstr(error.message, "limit of 5") != nullptr);
    CHECK(std::strstr(error.message, "memory") == nullptr);
    CHECK(events.changes.size() == 3);
    CHECK(events.changes.byteSize() == 0);

    // Sticky: the same error for the later feeds, which parse nothing, until reset().
    Error later;
    CHECK_FALSE(inbound.feed(three.data(), three.size(), events, later));
    CHECK(std::strcmp(later.message, error.message) == 0);
    CHECK(events.changes.size() == 3);
    inbound.reset();
    events.clear();
    REQUIRE(inbound.feed(records.data(), records.size(), events, error));
    CHECK(inbound.feed(three.data(), three.size(), events, error));

    // One message alone that is beyond the limit; the default is no limit.
    QtpInbound alone(scheme::RECORDS, scheme::RECORD_COUNT, qtp::DEFAULT_MAX_MESSAGE_SIZE, 2);
    QtpEvents aloneEvents;
    REQUIRE(alone.feed(records.data(), records.size(), aloneEvents, error));
    CHECK_FALSE(alone.feed(three.data(), three.size(), aloneEvents, error));
    CHECK(aloneEvents.changes.empty());
    CHECK(QtpInbound::UNLIMITED == SIZE_MAX);

    Rig unlimited;
    REQUIRE(unlimited.feed(standardRecords()));
    Bytes payload;

    for (int i = 0; i < 3000; i++) {
        addSymbol(payload, "S" + std::to_string(i));
        addCompact(payload, PEER_QUOTE);
    }

    CHECK(unlimited.feed(frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload)));
    CHECK(unlimited.allChanges.size() == 3000);
}

// ---- the framing at the largest size, and the wildcards of the contracts ----

TEST_CASE("qtp: a message of exactly the largest size is parsed whole and split at every byte") {
    constexpr std::size_t LIMIT = 200;

    // A subscription whose type and payload are exactly LIMIT bytes: a string symbol of the length that makes it so.
    Bytes message;

    for (std::size_t length = 1; length < LIMIT; length++) {
        Bytes payload;
        addSymbol(payload, std::string(length, 'N'));
        addCompact(payload, PEER_QUOTE);
        const Bytes candidate = frame(MESSAGE_TICKER_ADD_SUBSCRIPTION, payload);
        const std::size_t headerSize = candidate.size() - (1 + payload.size());

        if (candidate.size() - headerSize == LIMIT) {
            message = candidate;
            break;
        }
    }

    REQUIRE_FALSE(message.empty());
    REQUIRE(message[0] >= 0x80); // the length takes two bytes, so that a cut inside the header is possible

    Rig whole(LIMIT);
    REQUIRE(whole.feed(standardRecords()));
    REQUIRE_MESSAGE(whole.feed(message), whole.error.message);
    REQUIRE(whole.allChanges.size() == 1);
    CHECK(whole.inbound.bufferedSize() == 0);
    const Change reference = whole.allChanges[0];
    CHECK(reference.cipher == 0);

    // Cut in two at every byte, so that the cut falls in the header, the type, the symbol and the record id.
    for (std::size_t cut = 1; cut < message.size(); cut++) {
        Rig pieces(LIMIT);
        REQUIRE(pieces.feed(standardRecords()));
        const Bytes first(message.begin(), message.begin() + static_cast<std::ptrdiff_t>(cut));
        const Bytes second(message.begin() + static_cast<std::ptrdiff_t>(cut), message.end());
        REQUIRE_MESSAGE(pieces.feed(first), "cut " << cut << ": " << pieces.error.message);
        CHECK_MESSAGE(pieces.allChanges.empty(), "cut " << cut);
        CHECK_MESSAGE(pieces.inbound.bufferedSize() == first.size(), "cut " << cut);
        REQUIRE_MESSAGE(pieces.feed(second), "cut " << cut << ": " << pieces.error.message);
        REQUIRE_MESSAGE(pieces.allChanges.size() == 1, "cut " << cut);
        CHECK(pieces.allChanges[0].symbol == reference.symbol);
        CHECK(pieces.allChanges[0].record == reference.record);
        CHECK(pieces.inbound.bufferedSize() == 0);
        CHECK_FALSE(pieces.inbound.failed());
    }

    // One byte at a time, and two messages back to back with the second cut inside its header.
    Rig bytewise(LIMIT);
    REQUIRE(bytewise.feed(standardRecords()));

    for (const unsigned char value : message) {
        REQUIRE(bytewise.feed(Bytes{value}));
    }

    CHECK(bytewise.allChanges.size() == 1);

    Rig pair(LIMIT);
    REQUIRE(pair.feed(standardRecords()));
    Bytes twice = message;
    addBytes(twice, message);
    const Bytes head(twice.begin(), twice.begin() + static_cast<std::ptrdiff_t>(message.size() + 1));
    const Bytes tail(twice.begin() + static_cast<std::ptrdiff_t>(message.size() + 1), twice.end());
    REQUIRE(pair.feed(head));
    CHECK(pair.allChanges.size() == 1);
    CHECK(pair.inbound.bufferedSize() == 1);
    REQUIRE(pair.feed(tail));
    CHECK(pair.allChanges.size() == 2);

    // One byte more than the largest is refused.
    Rig over(LIMIT);
    Bytes header;
    addCompact(header, static_cast<std::int64_t>(LIMIT) + 1);
    CHECK_FALSE(over.feed(header));
}

TEST_CASE("qtp: a wildcard of HISTORY is added and removed like the other contracts") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));
    REQUIRE(rig.feed(subscription(MESSAGE_HISTORY_ADD_SUBSCRIPTION, {{"*", PEER_QUOTE, 1700000000000LL}})));
    REQUIRE(rig.events.changes.size() == 1);
    CHECK(rig.events.changes[0].isWildcard());
    CHECK(rig.events.changes[0].contract == QtpContract::HISTORY);
    CHECK(rig.events.changes[0].add);
    CHECK(rig.table.size() == 1);

    for (const char *symbol : {"AAPL", "EUR/USD", "ABCDEFGH", ""}) {
        CHECK_MESSAGE(rig.contracts("Quote", symbol) == HISTORY, "symbol '" << symbol << "'");
        CHECK_MESSAGE(rig.contracts("Trade", symbol) == 0, "symbol '" << symbol << "'");
    }

    REQUIRE(rig.feed(subscription(MESSAGE_HISTORY_REMOVE_SUBSCRIPTION, {{"*", PEER_QUOTE}})));
    REQUIRE(rig.events.changes.size() == 1);
    CHECK(rig.events.changes[0].isWildcard());
    CHECK_FALSE(rig.events.changes[0].add);
    CHECK_FALSE(rig.subscribed("Quote", "AAPL"));
    CHECK(rig.table.empty());
}

TEST_CASE("qtp: a wildcard ADD followed by a REMOVE of one symbol of the record keeps the wildcard") {
    Rig rig;
    REQUIRE(rig.feed(standardRecords()));

    // The two messages arrive in one feed: the ADD of the wildcard, then the REMOVE of one symbol of the same record.
    Bytes both = subscription(MESSAGE_TICKER_ADD_SUBSCRIPTION, {{"*", PEER_QUOTE}});
    addBytes(both, subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}, {"EUR/USD/LONGER/NAME", PEER_QUOTE}}));
    REQUIRE(rig.feed(both));
    CHECK(rig.events.changes.size() == 3);
    CHECK(rig.table.size() == 1);
    CHECK(rig.contracts("Quote", "AAPL") == TICKER);
    CHECK(rig.contracts("Quote", "EUR/USD/LONGER/NAME") == TICKER);
    CHECK(rig.contracts("Quote", "IBM") == TICKER);

    // The same with HISTORY.
    Bytes history = subscription(MESSAGE_HISTORY_ADD_SUBSCRIPTION, {{"*", PEER_QUOTE, 0}});
    addBytes(history, subscription(MESSAGE_HISTORY_REMOVE_SUBSCRIPTION, {{"AAPL", PEER_QUOTE}}));
    REQUIRE(rig.feed(history));
    CHECK(rig.contracts("Quote", "AAPL") == (TICKER | HISTORY));
    CHECK(rig.table.size() == 1);

    // The wildcard goes only with its own REMOVE.
    REQUIRE(rig.feed(subscription(MESSAGE_TICKER_REMOVE_SUBSCRIPTION, {{"*", PEER_QUOTE}})));
    CHECK(rig.contracts("Quote", "AAPL") == HISTORY);
}

} // namespace dxfg::tape::test
