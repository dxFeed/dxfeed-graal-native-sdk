// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The network header mode of the binary encoder (BinaryEncoder::Config::network): the bytes of a connection of a
// network part as the peer reads them. The peer side is the parser of qtp_session.hpp and a walk over the framing, and
// the data messages are compared with those of a tape of the same records, which they must equal byte for byte.

#include <doctest.h>

#include "binary_encoder.hpp"
#include "dxfg_v4_qtp_writer.h"
#include "encoding.hpp"
#include "qd_constants.hpp"
#include "qtp_session.hpp"
#include "scheme.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dxfg::tape::test {

namespace {

namespace enc = encoding;

using Bytes = std::vector<unsigned char>;

void captureNetworkWrite(void *context, const unsigned char *data, std::size_t size) {
    static_cast<Bytes *>(context)->insert(static_cast<Bytes *>(context)->end(), data, data + size);
}

std::int64_t networkTestClock() {
    return 1700000000000;
}

std::int32_t recordNamed(const char *name) {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, name) == 0) {
            return i;
        }
    }

    FAIL("No record " << name);
    return -1;
}

// An encoder in the network mode or in the mode of a tape without times, with the clock of the tape only: the network
// mode must not need a clock.
struct NetEncoder {
    Bytes bytes;
    BinaryEncoder encoder;

    explicit NetEncoder(bool network, const char *opt = "hs") {
        BinaryEncoder::Config config;
        config.network = network;
        config.time = TapeTime::NONE;
        config.opt = opt;
        config.output.context = &bytes;
        config.output.write = &captureNetworkWrite;

        if (!network) {
            config.clock = &networkTestClock;
        }

        Error error;
        REQUIRE(encoder.init(config, error));
    }

    // A record of the scheme with the fields all zero (a char field a space, a string field null) and a symbol that has
    // a cipher; with a time sequence when the record has one, to try that the network mode ignores the time.
    void add(const char *record, const char *symbol, std::int64_t eventTimeSequence = 0, std::int32_t eventFlags = 0) {
        const std::int32_t index = recordNamed(record);
        const scheme::Record &desc = scheme::RECORDS[index];
        const std::int32_t cipher = enc::pentaCipher(symbol, std::strlen(symbol));
        REQUIRE(cipher != 0);
        Bytes fields(static_cast<std::size_t>(desc.fieldCount) * (enc::MAX_COMPACT_LONG + 1));
        unsigned char *p = fields.data();

        for (std::int32_t i = 0; i < desc.fieldCount; i++) {
            const std::int32_t serialType = desc.fields[i].serialType;

            if (serialType == qd::UTF_CHAR) {
                p = enc::putUtfChar(p, ' ');
            } else if (serialType == qd::UTF_CHAR_ARRAY) {
                p = enc::putCompactInt(p, -1);
            } else {
                p = enc::putCompactLong(p, 0);
            }
        }

        EncodedRecord input;
        input.record = index;
        input.eventFlags = eventFlags;
        input.eventTimeSequence = eventTimeSequence;
        input.cipher = cipher;
        input.fields = fields.data();
        input.fieldsSize = static_cast<std::size_t>(p - fields.data());
        REQUIRE(encoder.writeRecord(input));
    }
};

// One message of the stream: its type and the bytes of its payload after the type.
struct Message {
    std::int64_t type = 0;
    Bytes payload;
};

// The framing of QD: a compact length, then the type and the payload; a zero length is the empty heartbeat. The offset
// of the end of every message goes to ends.
std::vector<Message> messagesOf(const Bytes &bytes, std::vector<std::size_t> *ends = nullptr) {
    std::vector<Message> messages;
    const unsigned char *p = bytes.data();
    const unsigned char *end = p + bytes.size();

    while (p < end) {
        std::int64_t length = 0;
        REQUIRE(enc::getCompactLong(p, end, length));
        Message message;

        if (length == 0) {
            message.type = -1; // the empty heartbeat
        } else {
            REQUIRE(length <= end - p);
            const unsigned char *bodyEnd = p + length;
            REQUIRE(enc::getCompactLong(p, bodyEnd, message.type));
            message.payload.assign(p, bodyEnd);
            p = bodyEnd;
        }

        messages.push_back(message);

        if (ends != nullptr) {
            ends->push_back(static_cast<std::size_t>(p - bytes.data()));
        }
    }

    return messages;
}

void addUtf(Bytes &bytes, const char *text) {
    unsigned char buffer[enc::MAX_COMPACT_LONG];
    bytes.insert(bytes.end(), buffer, enc::putCompactLong(buffer, static_cast<std::int64_t>(std::strlen(text))));
    bytes.insert(bytes.end(), text, text + std::strlen(text));
}

void addNumber(Bytes &bytes, std::int64_t value) {
    unsigned char buffer[enc::MAX_COMPACT_LONG];
    bytes.insert(bytes.end(), buffer, enc::putCompactLong(buffer, value));
}

// The DESCRIBE_PROTOCOL of a network part, written out from QD's ProtocolDescriptor (properties, then the lists of the
// messages that it sends and receives, each with an id, a name and no properties).
Bytes expectedHeaderPayload(const char *opt) {
    Bytes payload;
    payload.insert(payload.end(), {'D', 'X', 'P', '3'});
    const bool hasOpt = opt[0] != '\0';
    addNumber(payload, hasOpt ? 3 : 2);
    addUtf(payload, "type");
    addUtf(payload, "qtp");
    addUtf(payload, "version");
    addUtf(payload, scheme::QD_VERSION);

    if (hasOpt) {
        addUtf(payload, "opt");
        addUtf(payload, opt);
    }

    addNumber(payload, 1);
    addNumber(payload, 5);
    addUtf(payload, "RAW_DATA");
    addNumber(payload, 0);
    addNumber(payload, 6);

    const std::pair<int, const char *> receives[] = {
        {11, "TICKER_ADD_SUBSCRIPTION"}, {12, "TICKER_REMOVE_SUBSCRIPTION"}, {16, "STREAM_ADD_SUBSCRIPTION"},
        {17, "STREAM_REMOVE_SUBSCRIPTION"}, {21, "HISTORY_ADD_SUBSCRIPTION"}, {22, "HISTORY_REMOVE_SUBSCRIPTION"},
    };

    for (const auto &receive : receives) {
        addNumber(payload, receive.first);
        addUtf(payload, receive.second);
        addNumber(payload, 0);
    }

    return payload;
}

} // namespace

TEST_CASE("qtp network encoder: the header names type qtp, sends RAW_DATA and receives the six subscriptions") {
    NetEncoder net(true);
    net.add("Quote", "AAPL");
    net.encoder.endBatch();

    const std::vector<Message> messages = messagesOf(net.bytes);
    REQUIRE(messages.size() >= 1);
    CHECK(messages[0].type == qtp::MESSAGE_DESCRIBE_PROTOCOL);
    CHECK(messages[0].payload == expectedHeaderPayload("hs"));

    // The peer side: what the parser of qtp_session.hpp makes of the header.
    QtpInbound inbound(scheme::RECORDS, scheme::RECORD_COUNT);
    QtpEvents events;
    Error error;
    REQUIRE(inbound.feed(net.bytes.data(), net.bytes.size(), events, error));
    const QtpPeer &peer = inbound.peer();
    CHECK(peer.described);
    CHECK(std::string(peer.typeText()) == "qtp");
    CHECK(std::string(peer.optText()) == "hs");
    CHECK(peer.hasEventFlags);
    CHECK(peer.sends.size() == 1);
    CHECK(peer.sendsMessage(qtp::MESSAGE_RAW_DATA));
    CHECK(peer.receives.size() == 6);

    for (const qd::MessageType &type : qtp::RECEIVE_MESSAGES) {
        CHECK_MESSAGE(peer.receivesMessage(type.id), type.name);
    }

    // The part does not receive data: a hub sends it none and a QD distributor that reads this header sends nothing
    // but the subscriptions.
    CHECK_FALSE(peer.acceptsData);
}

TEST_CASE("qtp network encoder: the header has no opt for an empty option") {
    NetEncoder net(true, "");
    net.add("Quote", "AAPL");
    net.encoder.endBatch();

    const std::vector<Message> messages = messagesOf(net.bytes);
    REQUIRE(messages.size() >= 1);
    CHECK(messages[0].payload == expectedHeaderPayload(""));
}

TEST_CASE("qtp network encoder: the stream is the header, DESCRIBE_RECORDS, then RAW_DATA, and no footer") {
    NetEncoder net(true);
    net.add("Quote", "AAPL");
    net.add("Quote", "IBM");
    net.add("Trade", "AAPL");
    net.encoder.endBatch();
    net.add("Quote", "MSFT", 1700000000LL << 32 | 5); // a time sequence changes nothing on the wire
    net.encoder.finish();

    const std::vector<Message> messages = messagesOf(net.bytes);
    // The header; the description of Quote and its data; the description of Trade and its data (the data message ends
    // before a record that has to be described); the next batch.
    std::vector<std::int64_t> types;

    for (const Message &message : messages) {
        types.push_back(message.type);
    }

    const std::vector<std::int64_t> expected = {qtp::MESSAGE_DESCRIBE_PROTOCOL, qtp::MESSAGE_DESCRIBE_RECORDS,
                                                qtp::MESSAGE_RAW_DATA,          qtp::MESSAGE_DESCRIBE_RECORDS,
                                                qtp::MESSAGE_RAW_DATA,          qtp::MESSAGE_RAW_DATA};
    CHECK(types == expected);

    // No heartbeat of any kind, the empty one of the footer included, and the peer parses the whole stream.
    QtpInbound inbound(scheme::RECORDS, scheme::RECORD_COUNT);
    QtpEvents events;
    Error error;
    REQUIRE(inbound.feed(net.bytes.data(), net.bytes.size(), events, error));
    CHECK(inbound.stats().heartbeats == 0);
    CHECK(events.heartbeats == 0);
    CHECK(inbound.stats().recordDescriptions == 2);
    CHECK(inbound.stats().unknownRecordNames == 0);
    CHECK(inbound.stats().skippedMessages == 3); // the data messages
    CHECK(inbound.localRecordOf(scheme::RECORDS[recordNamed("Quote")].qdId) == recordNamed("Quote"));
    CHECK(inbound.localRecordOf(scheme::RECORDS[recordNamed("Trade")].qdId) == recordNamed("Trade"));

    // The bytes end with a data message, not with the zero byte of the footer of a tape.
    CHECK(messages.back().type == qtp::MESSAGE_RAW_DATA);
}

TEST_CASE("qtp network encoder: close and finish add no footer, an empty connection writes nothing") {
    SUBCASE("finish after data") {
        NetEncoder net(true);
        net.add("Quote", "AAPL");
        net.encoder.endBatch();
        const std::size_t before = net.bytes.size();
        net.encoder.finish();
        CHECK(net.bytes.size() == before);
    }

    SUBCASE("finish with the data of an open batch") {
        NetEncoder net(true);
        net.add("Quote", "AAPL");
        net.encoder.finish();
        const std::vector<Message> messages = messagesOf(net.bytes);
        REQUIRE(!messages.empty());
        CHECK(messages.back().type == qtp::MESSAGE_RAW_DATA);

        for (const Message &message : messages) {
            CHECK(message.type != -1);
            CHECK(message.type != qtp::MESSAGE_HEARTBEAT);
        }
    }

    SUBCASE("nothing written, nothing sent") {
        NetEncoder net(true);
        net.encoder.finish();
        CHECK(net.bytes.empty());
    }
}

TEST_CASE("qtp network encoder: the data messages are those of a tape without times") {
    // The tape of the same records with time=none is the header, the same messages and the footer.
    NetEncoder net(true);
    NetEncoder tape(false);

    for (NetEncoder *encoder : {&net, &tape}) {
        encoder->add("Quote", "AAPL");
        encoder->add("Quote", "AAPL");
        encoder->add("Quote", "IBM", 0, qd::REMOVE_EVENT);
        encoder->encoder.endBatch();
        encoder->add("Trade", "AAPL", 1700000000LL << 32 | 7);
        encoder->add("Quote", "$ABC");
        encoder->encoder.finish();
    }

    std::vector<std::size_t> netEnds;
    std::vector<std::size_t> tapeEnds;
    const std::vector<Message> netMessages = messagesOf(net.bytes, &netEnds);
    const std::vector<Message> tapeMessages = messagesOf(tape.bytes, &tapeEnds);
    REQUIRE(tapeMessages.size() == netMessages.size() + 1);
    CHECK(tapeMessages.back().type == -1); // the footer of the tape only

    const Bytes netBody(net.bytes.begin() + static_cast<std::ptrdiff_t>(netEnds[0]), net.bytes.end());
    const Bytes tapeBody(tape.bytes.begin() + static_cast<std::ptrdiff_t>(tapeEnds[0]), tape.bytes.end() - 1);
    CHECK(netBody == tapeBody);
}

TEST_CASE("qtp network encoder: the event flags pass with the option hs and are stripped without it") {
    NetEncoder with(true, "hs");
    with.add("Quote", "AAPL", 0, qd::REMOVE_EVENT);
    with.encoder.finish();
    CHECK(with.encoder.recordFlags(qd::REMOVE_EVENT) == qd::REMOVE_EVENT);

    NetEncoder without(true, "");
    without.add("Quote", "AAPL", 0, qd::REMOVE_EVENT);
    without.encoder.finish();
    CHECK(without.encoder.recordFlags(qd::REMOVE_EVENT) == 0);

    // The flags (F9 02) are in the data of the first and not of the second.
    const std::vector<Message> withMessages = messagesOf(with.bytes);
    const std::vector<Message> withoutMessages = messagesOf(without.bytes);
    REQUIRE(withMessages.size() == 3);
    REQUIRE(withoutMessages.size() == 3);
    const Bytes &dataWith = withMessages[2].payload;
    const Bytes &dataWithout = withoutMessages[2].payload;
    REQUIRE(dataWith.size() >= 2);
    CHECK(dataWith[0] == 0xF9);
    CHECK(dataWith[1] == qd::REMOVE_EVENT);
    CHECK(dataWithout[0] != 0xF9);
}

TEST_CASE("qtp network encoder: a fresh encoder of the next connection starts over") {
    NetEncoder first(true);
    first.add("Quote", "AAPL");
    first.add("Trade", "AAPL");
    first.encoder.finish();

    // The same records on another connection are described again, and the stream equals the first one.
    NetEncoder second(true);
    second.add("Quote", "AAPL");
    second.add("Trade", "AAPL");
    second.encoder.finish();
    CHECK(first.bytes == second.bytes);
    CHECK(messagesOf(second.bytes).size() == 5); // header, two descriptions, two data messages
}

} // namespace dxfg::tape::test
