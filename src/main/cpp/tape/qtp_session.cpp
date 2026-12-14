// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "qtp_session.hpp"

#include "dxfg_v4_tape.h"
#include "encoding.hpp"

#include <cstring>

namespace dxfg::tape {

namespace enc = encoding;

namespace {

/// A subscription message type by its id.
struct SubscriptionType {
    std::int32_t id;
    QtpContract contract;
    bool add;
    /// HISTORY_ADD_SUBSCRIPTION carries a time after each record.
    bool hasTime;
};

constexpr SubscriptionType SUBSCRIPTION_TYPES[] = {
    {qtp::MESSAGE_TICKER_ADD_SUBSCRIPTION, QtpContract::TICKER, true, false},
    {qtp::MESSAGE_TICKER_REMOVE_SUBSCRIPTION, QtpContract::TICKER, false, false},
    {qtp::MESSAGE_STREAM_ADD_SUBSCRIPTION, QtpContract::STREAM, true, false},
    {qtp::MESSAGE_STREAM_REMOVE_SUBSCRIPTION, QtpContract::STREAM, false, false},
    {qtp::MESSAGE_HISTORY_ADD_SUBSCRIPTION, QtpContract::HISTORY, true, true},
    {qtp::MESSAGE_HISTORY_REMOVE_SUBSCRIPTION, QtpContract::HISTORY, false, false},
};

/// The messages that QD ignores without a count: the reserved one and the text format.
constexpr std::int32_t MESSAGE_DESCRIBE_RESERVED = 3;
constexpr std::int32_t MESSAGE_TEXT_FORMAT = 61;

/// The id that a message descriptor gives when it names the message instead (MessageDescriptor.ID_UNKNOWN).
constexpr std::int32_t ID_UNKNOWN = -1;

/// The range of the serial type ids of a field description (SerialFieldType.Bits).
constexpr std::int32_t MAX_SERIAL_TYPE = 0xFF;

/// Skips the properties of QD: a count, then a key and a value (UTF strings) each. The properties that the callback
/// takes are given to it. False when the bytes end or a string is invalid.
template <typename Callback>
bool readProperties(const unsigned char *&p, const unsigned char *end, Callback callback) {
    std::int64_t count = 0;

    if (!enc::getCompactLong(p, end, count) || count < 0) {
        return false;
    }

    for (std::int64_t i = 0; i < count; i++) {
        const unsigned char *key = nullptr;
        const unsigned char *value = nullptr;
        std::size_t keySize = 0;
        std::size_t valueSize = 0;

        if (!enc::getUtfBytes(p, end, key, keySize) || !enc::getUtfBytes(p, end, value, valueSize)) {
            return false;
        }

        callback(key, keySize, value, valueSize);
    }

    return true;
}

bool sameText(const unsigned char *text, std::size_t size, const char *literal) {
    return text != nullptr && size == std::strlen(literal) && std::memcmp(text, literal, size) == 0;
}

/// Sets text to the bytes (null terminated); a null value is empty text.
bool setText(RawArray<char> &text, const unsigned char *bytes, std::size_t size) {
    text.clear();

    if (bytes == nullptr) {
        return true;
    }

    return text.append(reinterpret_cast<const char *>(bytes), size) && text.push(static_cast<char>(0));
}

/// The list of messages of a DESCRIBE_PROTOCOL (ProtocolDescriptor.parseMessageListFrom): a count, then for each an id,
/// a name and properties. The ids go to ids; those outside its range are ignored as the ids of a future version.
bool readMessageList(const unsigned char *&p, const unsigned char *end, QtpMessageIds &ids) {
    std::int32_t count = 0;

    if (!enc::getCompactInt(p, end, count) || count < 0) {
        return false;
    }

    for (std::int32_t i = 0; i < count; i++) {
        std::int32_t id = 0;
        const unsigned char *name = nullptr;
        std::size_t nameSize = 0;

        if (!enc::getCompactInt(p, end, id) || !enc::getUtfBytes(p, end, name, nameSize) ||
            !readProperties(p, end, [](const unsigned char *, std::size_t, const unsigned char *, std::size_t) {})) {
            return false;
        }

        if (id == ID_UNKNOWN) {
            for (const qd::MessageType &type : qd::MESSAGE_TYPES) {
                if (sameText(name, nameSize, type.name)) {
                    id = type.id;
                    break;
                }
            }
        }

        if (id != ID_UNKNOWN) {
            ids.insert(id);
        }
    }

    return true;
}

} // namespace

QtpInbound::QtpInbound(const scheme::Record *records, std::int32_t recordCount, std::size_t maxMessageSize,
                       std::size_t maxPendingChanges)
    : maxMessageSize_(maxMessageSize),
      maxPendingChanges_(maxPendingChanges),
      records_(records),
      recordCount_(recordCount) {}

void QtpInbound::reset() {
    localByPeerId_.clear();
    peer_ = QtpPeer();
    stats_ = QtpStats();
    pending_.clear();
    failed_ = false;
    failure_.clear();
    symbolCipher_ = 0;
    symbolText_.clear();
}

std::int32_t QtpInbound::localRecordOf(std::int32_t peerRecordId) const {
    if (peerRecordId < 0 || static_cast<std::size_t>(peerRecordId) >= localByPeerId_.size()) {
        return -1;
    }

    return localByPeerId_[static_cast<std::size_t>(peerRecordId)] - 1;
}

bool QtpInbound::failMemory(Error &error) {
    failed_ = true;
    failure_.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the QTP messages of the peer");
    error = failure_;
    return false;
}

bool QtpInbound::failLimit(Error &error, std::int32_t type) {
    failed_ = true;
    failure_.set(DXFG_V4_TAPE_ERROR_IO, "QTP message of type %d is beyond the limit of %zu pending subscription changes",
                 static_cast<int>(type), maxPendingChanges_);
    error = failure_;
    return false;
}

bool QtpInbound::fail(Error &error, const char *text) {
    failed_ = true;
    failure_.set(DXFG_V4_TAPE_ERROR_IO, "Invalid QTP stream: %s", text);
    error = failure_;
    return false;
}

bool QtpInbound::failMessage(Error &error, std::int32_t type, const char *text) {
    failed_ = true;
    failure_.set(DXFG_V4_TAPE_ERROR_IO, "Corrupted QTP message of type %d: %s", static_cast<int>(type), text);
    error = failure_;
    return false;
}

QtpInbound::Frame QtpInbound::frameOf(const unsigned char *p, std::size_t available, std::size_t &missing,
                                      std::size_t &headerSize, std::size_t &length) const {
    if (available == 0) {
        missing = 1;
        return Frame::INCOMPLETE;
    }

    headerSize = enc::compactSizeOf(p[0]);

    if (available < headerSize) {
        missing = headerSize - available;
        return Frame::INCOMPLETE;
    }

    const unsigned char *q = p;
    std::int64_t announced = 0;
    enc::getCompactLong(q, p + available, announced);

    // The length is checked before the body arrives: a peer that announces an absurd length fails at once.
    if (announced < 0 || static_cast<std::uint64_t>(announced) > maxMessageSize_) {
        return Frame::INVALID;
    }

    length = static_cast<std::size_t>(announced);

    if (available - headerSize < length) {
        missing = length - (available - headerSize);
        return Frame::INCOMPLETE;
    }

    return Frame::COMPLETE;
}

bool QtpInbound::feed(const unsigned char *data, std::size_t size, QtpEvents &events, Error &error) {
    if (failed_) {
        error = failure_;
        return false;
    }

    const unsigned char *p = data;
    const unsigned char *const end = data + size;

    for (;;) {
        std::size_t missing = 0;
        std::size_t headerSize = 0;
        std::size_t length = 0;

        if (!pending_.empty()) {
            // The rest of a message that was cut: take the bytes it needs and no more.
            const Frame frame = frameOf(pending_.data(), pending_.size(), missing, headerSize, length);

            if (frame == Frame::INVALID) {
                failed_ = true;
                failure_.set(DXFG_V4_TAPE_ERROR_IO, "Invalid QTP stream: message length is beyond %zu bytes",
                             maxMessageSize_);
                error = failure_;
                return false;
            }

            if (frame == Frame::INCOMPLETE) {
                if (p >= end) {
                    break;
                }

                const auto available = static_cast<std::size_t>(end - p);
                const std::size_t take = missing < available ? missing : available;
                if (!pending_.append(p, take)) {
                    return failMemory(error);
                }

                p += take;
                continue;
            }

            const bool good = processMessage(pending_.data() + headerSize, length, events, error);
            pending_.clear();

            if (!good) {
                return false;
            }

            continue;
        }

        if (p >= end) {
            break;
        }

        const Frame frame = frameOf(p, static_cast<std::size_t>(end - p), missing, headerSize, length);

        if (frame == Frame::INVALID) {
            failed_ = true;
            failure_.set(DXFG_V4_TAPE_ERROR_IO, "Invalid QTP stream: message length is beyond %zu bytes",
                         maxMessageSize_);
            error = failure_;
            return false;
        }

        if (frame == Frame::INCOMPLETE) {
            if (!pending_.assign(p, static_cast<std::size_t>(end - p))) {
                return failMemory(error);
            }

            p = end;
            continue;
        }

        if (!processMessage(p + headerSize, length, events, error)) {
            return false;
        }

        p += headerSize + length;
    }

    return true;
}

bool QtpInbound::processMessage(const unsigned char *body, std::size_t size, QtpEvents &events, Error &error) {
    stats_.messages++;

    // A message of no bytes is a heartbeat (BinaryQTPParser.parseMessageType).
    if (size == 0) {
        stats_.heartbeats++;
        events.heartbeats++;
        return true;
    }

    const unsigned char *p = body;
    const unsigned char *const end = body + size;
    std::int64_t type = 0;

    if (!enc::getCompactLong(p, end, type)) {
        return fail(error, "not enough bytes in a message to read its type");
    }

    if (type < 0 || type > INT32_MAX) {
        return fail(error, "invalid type of a message");
    }

    const auto typeId = static_cast<std::int32_t>(type);

    for (const SubscriptionType &subscription : SUBSCRIPTION_TYPES) {
        if (subscription.id == typeId) {
            bool memory = false;
            bool limit = false;
            const char *reason =
                parseSubscription(p, end, subscription.contract, subscription.add, events, memory, limit);

            if (memory) {
                return failMemory(error);
            }

            if (limit) {
                return failLimit(error, typeId);
            }

            return reason == nullptr || failMessage(error, typeId, reason);
        }
    }

    switch (typeId) {
    case qtp::MESSAGE_HEARTBEAT:
        if (!parseHeartbeat(p, end)) {
            return failMessage(error, typeId, "truncated heartbeat");
        }

        stats_.heartbeats++;
        events.heartbeats++;
        return true;
    case qtp::MESSAGE_DESCRIBE_PROTOCOL:
        return parseDescribeProtocol(p, end, events, error);
    case qtp::MESSAGE_DESCRIBE_RECORDS:
        return parseDescribeRecords(p, end, error);
    case MESSAGE_DESCRIBE_RESERVED:
    case MESSAGE_TEXT_FORMAT:
        return true;
    default:
        // Data, parts, RMI and the types of newer versions: not for this reader, and not an error. The message is
        // skipped by its length.
        stats_.skippedMessages++;
        return true;
    }
}

bool QtpInbound::parseHeartbeat(const unsigned char *p, const unsigned char *end) {
    if (p >= end) {
        return true; // an empty heartbeat
    }

    // HeartbeatPayload.parseFrom: the content bits, then the time in milliseconds (a compact long) and three marks
    // (compact ints), each when its bit is set. Only the validity matters here.
    std::int32_t bits = 0;
    std::int64_t time = 0;
    std::int32_t mark = 0;

    if (!enc::getCompactInt(p, end, bits)) {
        return false;
    }

    if ((bits & 1) != 0 && !enc::getCompactLong(p, end, time)) {
        return false;
    }

    for (std::int32_t bit = 2; bit <= 8; bit <<= 1) {
        if ((bits & bit) != 0 && !enc::getCompactInt(p, end, mark)) {
            return false;
        }
    }

    return true;
}

bool QtpInbound::parseDescribeProtocol(const unsigned char *p, const unsigned char *end, QtpEvents &events,
                                       Error &error) {
    const std::int32_t typeId = qtp::MESSAGE_DESCRIBE_PROTOCOL;

    if (static_cast<std::size_t>(end - p) < qtp::PROTOCOL_MAGIC_SIZE ||
        std::memcmp(p, qtp::PROTOCOL_MAGIC, qtp::PROTOCOL_MAGIC_SIZE) != 0) {
        return failMessage(error, typeId, "invalid protocol descriptor magic");
    }

    p += qtp::PROTOCOL_MAGIC_SIZE;

    // The message is a delta that adds to what the peer has said (ProtocolDescriptor.mergeFrom): parse it whole,
    // then merge.
    bool hasType = false;
    bool hasOpt = false;
    const unsigned char *typeBytes = nullptr;
    const unsigned char *optBytes = nullptr;
    std::size_t typeSize = 0;
    std::size_t optSize = 0;

    const bool propertiesRead = readProperties(
        p, end, [&](const unsigned char *key, std::size_t keySize, const unsigned char *value, std::size_t valueSize) {
            if (sameText(key, keySize, "type")) {
                hasType = true;
                typeBytes = value;
                typeSize = valueSize;
            } else if (sameText(key, keySize, "opt")) {
                hasOpt = true;
                optBytes = value;
                optSize = valueSize;
            }
        });

    QtpMessageIds sends;
    QtpMessageIds receives;

    if (!propertiesRead || !readMessageList(p, end, sends) || !readMessageList(p, end, receives)) {
        return failMessage(error, typeId, "truncated protocol descriptor");
    }

    // Any bytes left are the endpoint id of QD, which the part does not need.
    if ((hasType && !setText(peer_.type, typeBytes, typeSize)) || (hasOpt && !setText(peer_.opt, optBytes, optSize))) {
        return failMemory(error);
    }

    peer_.sends.merge(sends);
    peer_.receives.merge(receives);

    // ProtocolOption.parseProtocolOptions: the comma separated tags; "hs" is the history snapshot, the event flags.
    bool hasEventFlags = false;

    for (const char *tag = peer_.optText();;) {
        const char *stop = std::strchr(tag, ',');
        const std::size_t length = stop == nullptr ? std::strlen(tag) : static_cast<std::size_t>(stop - tag);

        if (length == 2 && std::memcmp(tag, "hs", 2) == 0) {
            hasEventFlags = true;
        }

        if (stop == nullptr) {
            break;
        }

        tag = stop + 1;
    }

    peer_.described = true;
    peer_.hasEventFlags = hasEventFlags;
    peer_.acceptsData = peer_.receivesMessage(qtp::MESSAGE_RAW_DATA);
    events.protocolChanged = true;
    return true;
}

bool QtpInbound::parseDescribeRecords(const unsigned char *p, const unsigned char *end, Error &error) {
    const std::int32_t typeId = qtp::MESSAGE_DESCRIBE_RECORDS;

    struct Described {
        std::int32_t peerId;
        std::int32_t local;
    };

    // The descriptions are applied after the whole message is read, so that a corrupt message changes nothing.
    RawArray<Described> described;

    while (p < end) {
        std::int32_t id = 0;
        std::int32_t fieldCount = 0;
        const unsigned char *name = nullptr;
        std::size_t nameSize = 0;

        if (!enc::getCompactInt(p, end, id) || !enc::getUtfBytes(p, end, name, nameSize) ||
            !enc::getCompactInt(p, end, fieldCount)) {
            return failMessage(error, typeId, "truncated record description");
        }

        if (id < 0 || name == nullptr || nameSize == 0 || fieldCount < 0) {
            return failMessage(error, typeId, "corrupted record information");
        }

        // The fields are checked and skipped: the part writes the fields of the local scheme and needs only the name.
        for (std::int32_t i = 0; i < fieldCount; i++) {
            const unsigned char *fieldName = nullptr;
            std::size_t fieldNameSize = 0;
            std::int32_t serialType = 0;

            if (!enc::getUtfBytes(p, end, fieldName, fieldNameSize) || !enc::getCompactInt(p, end, serialType)) {
                return failMessage(error, typeId, "truncated field description");
            }

            if (fieldName == nullptr || fieldNameSize == 0 || serialType < 0 || serialType > MAX_SERIAL_TYPE) {
                return failMessage(error, typeId, "corrupted field information");
            }
        }

        std::int32_t local = -1;

        for (std::int32_t i = 0; i < recordCount_; i++) {
            if (std::strlen(records_[i].name) == nameSize && std::memcmp(records_[i].name, name, nameSize) == 0) {
                local = i;
                break;
            }
        }

        if (!described.push(Described{id, local})) {
            return failMemory(error);
        }
    }

    for (std::size_t i = 0; i < described.size(); i++) {
        const Described &entry = described[i];
        stats_.recordDescriptions++;

        if (entry.local < 0) {
            stats_.unknownRecordNames++;
        }

        if (entry.peerId > qtp::MAX_PEER_RECORD_ID) {
            continue; // kept as undescribed
        }

        const auto index = static_cast<std::size_t>(entry.peerId);

        if (index >= localByPeerId_.size() && !localByPeerId_.resize(index + 1)) {
            return failMemory(error);
        }

        localByPeerId_[index] = entry.local + 1;
    }

    return true;
}

bool QtpInbound::setSymbolOfText(const unsigned char *cesu, std::size_t size, std::size_t units) {
    // The form a string symbol has when the writer holds it: a symbol that a cipher can hold goes by its cipher.
    symbolCipher_ = enc::pentaCipher(reinterpret_cast<const char *>(cesu), size);
    symbolText_.clear();

    if (symbolCipher_ == 0) {
        unsigned char head[1 + enc::MAX_COMPACT_INT];
        unsigned char *h = head;
        *h++ = 0xFD;
        h = enc::putCompactInt(h, static_cast<std::int32_t>(units));
        return symbolText_.append(head, static_cast<std::size_t>(h - head)) && symbolText_.append(cesu, size);
    }

    return true;
}

const char *QtpInbound::parseSubscription(const unsigned char *p, const unsigned char *end, QtpContract contract,
                                          bool add, QtpEvents &events, bool &memory, bool &limit) {
    // BinaryQTPParser.parseSubscription: records of a symbol, a record id and, in HISTORY_ADD_SUBSCRIPTION, a time that
    // the part ignores (the History collector of QD applies it). The symbol state starts over with each message.
    const bool hasTime = contract == QtpContract::HISTORY && add;
    const SubscriptionBatch::Mark mark = events.changes.mark();
    const std::uint64_t firstSubscriptions = stats_.subscriptions;
    const std::uint64_t firstIgnored = stats_.ignoredSubscriptions;
    std::int32_t mruEventFlags = enc::INITIAL_MRU_EVENT_FLAGS;
    bool hasSymbol = false;
    const char *reason = nullptr;
    // Where the bytes of the current symbol are in the batch once a change has stored them: the changes that repeat the
    // symbol share them, so that the bytes a message adds are at most those of its own symbols.
    bool symbolStored = false;
    std::size_t symbolOffset = 0;

    symbolCipher_ = 0;
    symbolText_.clear();

    while (p < end) {
        // The event flags prefix is read and dropped, as QD does: its parseSubscription takes the flags from the message
        // type (REMOVE_SYMBOL for a REMOVE only), so flags in the message never turn an ADD into a remove.
        enc::SymbolToken token;
        reason = enc::getSymbol(p, end, mruEventFlags, token);

        if (reason != nullptr) {
            break;
        }

        if (token.kind == enc::SymbolKind::REPEAT) {
            if (!hasSymbol) {
                reason = "symbol is undefined";
                break;
            }
        } else if (token.kind == enc::SymbolKind::PENTA) {
            symbolStored = false;
            symbolCipher_ = enc::cipherOfPenta(token.penta);
            symbolText_.clear();

            if (symbolCipher_ == 0) {
                // A penta of 35 bits that no cipher holds is a string.
                char chars[8];
                std::size_t count = 0;

                if (!enc::pentaToChars(token.penta, chars, count)) {
                    reason = "invalid penta code";
                    break;
                }

                if (!setSymbolOfText(reinterpret_cast<const unsigned char *>(chars), count, count)) {
                    memory = true;
                    break;
                }
            }
        } else {
            symbolStored = false;

            if (!scratch_.resize(2 * token.textSize + 1)) {
                memory = true;
                break;
            }

            std::size_t cesuSize = 0;
            std::size_t units = 0;

            if (!enc::toCesu8(token.text, token.textSize, scratch_.data(), cesuSize, units)) {
                reason = "invalid UTF chars of a symbol";
                break;
            }

            if (!setSymbolOfText(scratch_.data(), cesuSize, units)) {
                memory = true;
                break;
            }
        }

        hasSymbol = true;
        std::int32_t peerRecord = 0;

        if (!enc::getCompactInt(p, end, peerRecord)) {
            reason = "truncated record id";
            break;
        }

        if (hasTime) {
            std::int64_t ignoredTime = 0;

            if (!enc::getCompactLong(p, end, ignoredTime)) {
                reason = "truncated subscription time";
                break;
            }
        }

        const std::int32_t local = localRecordOf(peerRecord);

        if (local < 0) {
            stats_.ignoredSubscriptions++;
            continue;
        }

        if (events.changes.size() >= maxPendingChanges_) {
            limit = true;
            break;
        }

        bool added = false;

        if (symbolCipher_ == 0 && symbolStored) {
            added = events.changes.addSharing(local, contract, add, 0, symbolOffset, symbolText_.size());
        } else {
            symbolOffset = events.changes.byteSize();
            added = events.changes.add(local, contract, add, symbolCipher_, symbolText_.data(), symbolText_.size());
            symbolStored = symbolCipher_ == 0 && added;
        }

        if (!added) {
            memory = true;
            break;
        }

        stats_.subscriptions++;
    }

    if (reason != nullptr || memory || limit) {
        // The message fails whole.
        events.changes.rollback(mark);
        stats_.subscriptions = firstSubscriptions;
        stats_.ignoredSubscriptions = firstIgnored;
    }

    return reason;
}

} // namespace dxfg::tape
