// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_QTP_SESSION_HPP
#define DXFG_TAPE_QTP_SESSION_HPP

#include "error.hpp"
#include "qd_constants.hpp"
#include "qtp_subscription.hpp"
#include "scheme.hpp"

#include <cstddef>
#include <cstdint>

/// The protocol half of a connection of a network part to a hub that speaks QTP, the binary protocol of QD: the
/// constants of what the part sends before its data, and the parser of everything the part reads (QtpInbound).
namespace dxfg::tape {

namespace qtp {

/// The ids of the messages the part reads or names in its description (MessageType).
constexpr std::int32_t MESSAGE_HEARTBEAT = 0;
constexpr std::int32_t MESSAGE_DESCRIBE_PROTOCOL = 1;
constexpr std::int32_t MESSAGE_DESCRIBE_RECORDS = 2;
constexpr std::int32_t MESSAGE_RAW_DATA = 5;
constexpr std::int32_t MESSAGE_TICKER_ADD_SUBSCRIPTION = 11;
constexpr std::int32_t MESSAGE_TICKER_REMOVE_SUBSCRIPTION = 12;
constexpr std::int32_t MESSAGE_STREAM_ADD_SUBSCRIPTION = 16;
constexpr std::int32_t MESSAGE_STREAM_REMOVE_SUBSCRIPTION = 17;
constexpr std::int32_t MESSAGE_HISTORY_ADD_SUBSCRIPTION = 21;
constexpr std::int32_t MESSAGE_HISTORY_REMOVE_SUBSCRIPTION = 22;

/// The magic that starts a DESCRIBE_PROTOCOL message (ProtocolDescriptor.MAGIC_STRING).
constexpr char PROTOCOL_MAGIC[] = "DXP3";
constexpr std::size_t PROTOCOL_MAGIC_SIZE = 4;

/// The property "type" of the description that the part sends: a QTP endpoint.
constexpr const char PROTOCOL_TYPE[] = "qtp";

/// The messages the part names in its DESCRIBE_PROTOCOL: it sends RAW_DATA, and it receives the subscriptions of all
/// three contracts, which makes the hub send the subscriptions of each of them.
inline constexpr qd::MessageType SEND_MESSAGES[] = {
    {MESSAGE_RAW_DATA, "RAW_DATA", true},
};

inline constexpr qd::MessageType RECEIVE_MESSAGES[] = {
    {MESSAGE_TICKER_ADD_SUBSCRIPTION, "TICKER_ADD_SUBSCRIPTION", false},
    {MESSAGE_TICKER_REMOVE_SUBSCRIPTION, "TICKER_REMOVE_SUBSCRIPTION", false},
    {MESSAGE_STREAM_ADD_SUBSCRIPTION, "STREAM_ADD_SUBSCRIPTION", false},
    {MESSAGE_STREAM_REMOVE_SUBSCRIPTION, "STREAM_REMOVE_SUBSCRIPTION", false},
    {MESSAGE_HISTORY_ADD_SUBSCRIPTION, "HISTORY_ADD_SUBSCRIPTION", false},
    {MESSAGE_HISTORY_REMOVE_SUBSCRIPTION, "HISTORY_REMOVE_SUBSCRIPTION", false},
};

/// The largest message the parser accepts: a longer announced length is a protocol error, as QD treats it
/// (QTPConstants.MAX_MESSAGE_SIZE).
constexpr std::size_t DEFAULT_MAX_MESSAGE_SIZE = 100000;

/// The largest record id of the peer that the parser keeps; QD numbers its records from 0 in order, so a real peer stays far
/// below. A subscription of a larger id is ignored like that of an undescribed one.
constexpr std::int32_t MAX_PEER_RECORD_ID = 0xFFFF;

/// The message ids that the parser keeps from a DESCRIBE_PROTOCOL: 0 up to this (exclusive). QD numbers its messages
/// from 0 in a small range (the largest id it defines is below 70), so a larger id is a message of a future version and
/// is ignored, which bounds the memory and the cost of a description whatever the peer sends.
constexpr std::int32_t MESSAGE_ID_LIMIT = 1024;

} // namespace qtp

/// A set of the message ids from 0 to qtp::MESSAGE_ID_LIMIT (exclusive), as a bitset: the membership costs O(1) and the
/// set never grows beyond its fixed size.
class QtpMessageIds {
public:
    /// Adds an id; false (and nothing changes) for an id outside the range, which the set does not keep.
    bool insert(std::int32_t id) {
        if (id < 0 || id >= qtp::MESSAGE_ID_LIMIT) {
            return false;
        }

        const auto index = static_cast<std::size_t>(id);
        std::uint64_t &word = words_[index / 64];
        const std::uint64_t bit = std::uint64_t{1} << (index % 64);

        if ((word & bit) == 0) {
            word |= bit;
            count_++;
        }

        return true;
    }

    bool contains(std::int32_t id) const {
        if (id < 0 || id >= qtp::MESSAGE_ID_LIMIT) {
            return false;
        }

        const auto index = static_cast<std::size_t>(id);
        return (words_[index / 64] >> (index % 64) & 1) != 0;
    }

    /// Adds all the ids of another set.
    void merge(const QtpMessageIds &other) {
        count_ = 0;

        for (std::size_t i = 0; i < WORDS; i++) {
            words_[i] |= other.words_[i];
            count_ += static_cast<std::size_t>(popcount(words_[i]));
        }
    }

    /// The number of ids in the set: at most qtp::MESSAGE_ID_LIMIT.
    std::size_t size() const {
        return count_;
    }

private:
    static constexpr std::size_t WORDS = static_cast<std::size_t>(qtp::MESSAGE_ID_LIMIT) / 64;

    static int popcount(std::uint64_t value) {
        int count = 0;

        for (; value != 0; value &= value - 1) {
            count++;
        }

        return count;
    }

    std::uint64_t words_[WORDS] = {};
    std::size_t count_ = 0;
};

/// What the peer told about itself in its DESCRIBE_PROTOCOL messages, merged as QD merges them: the properties and the
/// message lists of a later message add to those of the earlier ones.
struct QtpPeer {
    /// Whether a DESCRIBE_PROTOCOL has arrived; the other fields mean nothing before it.
    bool described = false;
    /// Whether RAW_DATA is in the receive list of the peer: it accepts the data of the part. A peer that does not
    /// closes the connection on the first data message.
    bool acceptsData = false;
    /// Whether the property "opt" has "hs": the peer takes event flags in the symbols of the records.
    bool hasEventFlags = false;
    /// The properties "type" and "opt" as sent, as NUL terminated text (empty when not). Use typeText() and optText().
    RawArray<char> type;
    RawArray<char> opt;
    /// The ids of the messages that the peer sends and that it receives; the ids outside the range of QtpMessageIds are
    /// not kept.
    QtpMessageIds sends;
    QtpMessageIds receives;

    const char *typeText() const {
        return type.empty() ? "" : type.data();
    }

    const char *optText() const {
        return opt.empty() ? "" : opt.data();
    }

    bool sendsMessage(std::int32_t id) const {
        return sends.contains(id);
    }

    bool receivesMessage(std::int32_t id) const {
        return receives.contains(id);
    }
};

/// What the parser reports to the caller of one feed. The caller owns it and may reuse it: the parser only appends.
struct QtpEvents {
    /// A DESCRIBE_PROTOCOL was parsed: look at QtpInbound::peer().
    bool protocolChanged = false;
    /// The heartbeats read, empty ones included.
    std::uint32_t heartbeats = 0;
    /// The subscriptions to apply to the table of the sender, in the order they came.
    SubscriptionBatch changes;

    void clear() {
        protocolChanged = false;
        heartbeats = 0;
        changes.clear();
    }
};

/// The totals of a parser since its creation or reset.
struct QtpStats {
    std::uint64_t messages = 0;
    std::uint64_t heartbeats = 0;
    /// The messages of a type the part does not read (data, RMI, parts, an unknown type), skipped whole.
    std::uint64_t skippedMessages = 0;
    /// The record descriptions understood, and those with a name that the local scheme does not have.
    std::uint64_t recordDescriptions = 0;
    std::uint64_t unknownRecordNames = 0;
    /// The subscriptions reported, and those left out for a record that the peer did not describe or described under a
    /// name that the local scheme does not have.
    std::uint64_t subscriptions = 0;
    std::uint64_t ignoredSubscriptions = 0;
};

/// The parser of the bytes that a connection delivers: the messages of the peer, which it frames, decodes and reports.
/// One parser serves one connection (its descriptions and state live as long as the connection) and is used by one
/// thread, the receiver; reset() makes it ready for a new connection. Bytes may come in chunks of any size: a
/// message that is cut waits for the rest in an internal buffer of at most the largest message.
///
/// A message that is truncated or corrupt, or longer than the limit, fails the feed with an error; the caller closes
/// the connection, and later feeds fail with the same error. What the failing feed parsed of earlier messages is in the
/// events, and the failing message adds nothing.
class QtpInbound {
public:
    /// The value of maxPendingChanges that stands for none.
    static constexpr std::size_t UNLIMITED = SIZE_MAX;

    /// The records of the local scheme (scheme::recordsOf) that the peer's record names are looked up in. A feed whose
    /// message would make the changes of its events more than maxPendingChanges fails with a limit error: the receiver
    /// that does not drain the events fast enough, or a peer that subscribes to too much, ends the connection instead
    /// of growing the memory without a bound.
    QtpInbound(const scheme::Record *records, std::int32_t recordCount,
               std::size_t maxMessageSize = qtp::DEFAULT_MAX_MESSAGE_SIZE,
               std::size_t maxPendingChanges = UNLIMITED);

    /// Parses the bytes that arrived; appends what they report to events. False with the error when the stream is
    /// not valid QTP (the code is DXFG_V4_TAPE_ERROR_IO).
    bool feed(const unsigned char *data, std::size_t size, QtpEvents &events, Error &error);

    /// What the peer described about itself.
    const QtpPeer &peer() const {
        return peer_;
    }

    const QtpStats &stats() const {
        return stats_;
    }

    /// The local record (its number in scheme::RECORDS) of a record id of the peer; -1 when the peer did not describe
    /// the id or described it under a name that the local scheme does not have.
    std::int32_t localRecordOf(std::int32_t peerRecordId) const;

    /// Whether a feed has failed.
    bool failed() const {
        return failed_;
    }

    /// The bytes of a message that are buffered and wait for the rest.
    std::size_t bufferedSize() const {
        return pending_.size();
    }

    /// Forgets everything of the connection, for the next one.
    void reset();

private:
    enum class Frame { INCOMPLETE, COMPLETE, INVALID };

    Frame frameOf(const unsigned char *p, std::size_t available, std::size_t &missing, std::size_t &headerSize,
                  std::size_t &length) const;
    bool processMessage(const unsigned char *body, std::size_t size, QtpEvents &events, Error &error);
    bool parseHeartbeat(const unsigned char *p, const unsigned char *end);
    bool parseDescribeProtocol(const unsigned char *p, const unsigned char *end, QtpEvents &events, Error &error);
    bool parseDescribeRecords(const unsigned char *p, const unsigned char *end, Error &error);
    /// Returns nullptr, or the reason that the message is corrupt (the events then keep nothing of it); memory is set when
    /// there is no memory, and limit when the events would hold more changes than allowed.
    const char *parseSubscription(const unsigned char *p, const unsigned char *end, QtpContract contract, bool add,
                                  QtpEvents &events, bool &memory, bool &limit);
    bool setSymbolOfText(const unsigned char *cesu, std::size_t size, std::size_t units);
    bool fail(Error &error, const char *text);
    bool failMemory(Error &error);
    bool failLimit(Error &error, std::int32_t type);
    bool failMessage(Error &error, std::int32_t type, const char *text);

    std::size_t maxMessageSize_;
    std::size_t maxPendingChanges_;
    const scheme::Record *records_;
    std::int32_t recordCount_;
    /// The records the peer described, by its id: the local record plus 1, or 0 when the id is not described (or too
    /// large to keep: a peer id above MAX_PEER_RECORD_ID maps to nothing).
    RawArray<std::int32_t> localByPeerId_;
    QtpPeer peer_;
    QtpStats stats_;
    RawArray<unsigned char> pending_;
    bool failed_ = false;
    Error failure_;

    // The symbol of the message being parsed: the cipher, or the string form when there is none.
    std::int32_t symbolCipher_ = 0;
    RawArray<unsigned char> symbolText_;
    RawArray<unsigned char> scratch_;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_QTP_SESSION_HPP
