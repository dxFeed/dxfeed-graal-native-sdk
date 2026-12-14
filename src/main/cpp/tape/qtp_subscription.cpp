// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "qtp_subscription.hpp"

#include <cstring>

namespace dxfg::tape {

namespace {

constexpr std::size_t MIN_SLOTS = 16;

std::uint64_t finish(std::uint64_t value) {
    // The finalizer of splitmix64: spreads the bits over the low ones, which a power-of-two table uses.
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    return value ^ (value >> 31);
}

std::uint64_t cipherKey(std::int32_t record, std::int32_t cipher) {
    return static_cast<std::uint64_t>(static_cast<std::uint32_t>(record)) << 32 | static_cast<std::uint32_t>(cipher);
}

std::uint64_t stringHash(std::int32_t record, const unsigned char *symbol, std::size_t size) {
    // FNV-1a over the bytes, started from the number of the record.
    std::uint64_t hash = 0xCBF29CE484222325ull ^ static_cast<std::uint32_t>(record);

    for (std::size_t i = 0; i < size; i++) {
        hash = (hash ^ symbol[i]) * 0x100000001B3ull;
    }

    return finish(hash);
}

/// The size of a table for count live entries: a power of two with room for twice as many.
std::size_t capacityFor(std::size_t count) {
    std::size_t capacity = MIN_SLOTS;

    while (capacity / 10 * 7 < count * 2) {
        capacity *= 2;
    }

    return capacity;
}

} // namespace

QtpSubscriptions::~QtpSubscriptions() {
    clear();
}

void QtpSubscriptions::clear() {
    for (std::size_t i = 0; i < stringCapacity_; i++) {
        if (stringSlots_[i].used != 0) {
            std::free(stringSlots_[i].symbol);
        }
    }

    std::free(cipherSlots_);
    std::free(stringSlots_);
    std::free(wildcards_);
    cipherSlots_ = nullptr;
    cipherCapacity_ = 0;
    cipherUsed_ = 0;
    cipherLive_ = 0;
    stringSlots_ = nullptr;
    stringCapacity_ = 0;
    stringUsed_ = 0;
    stringLive_ = 0;
    symbolBytes_ = 0;
    wildcards_ = nullptr;
    wildcardLength_ = 0;
    wildcardRecords_ = 0;
    failure_ = Failure::NONE;
}

bool QtpSubscriptions::apply(const SubscriptionBatch &batch) {
    for (std::size_t i = 0; i < batch.size(); i++) {
        if (!apply(batch[i], batch.symbolOf(batch[i]))) {
            return false;
        }
    }

    return true;
}

bool QtpSubscriptions::apply(const SubscriptionChange &change, const unsigned char *symbol) {
    failure_ = Failure::NONE;

    if (change.record < 0) {
        return true;
    }

    if (change.isWildcard()) {
        return applyWildcard(change);
    }

    return change.cipher != 0 ? applyCipher(change) : applyString(change, symbol);
}

bool QtpSubscriptions::applyWildcard(const SubscriptionChange &change) {
    const auto index = static_cast<std::size_t>(change.record);
    const std::uint8_t bit = contractBit(change.contract);

    // A wildcard that is not subscribed yet is a new subscription.
    if (change.add && (index >= wildcardLength_ || wildcards_[index] == 0) && full()) {
        return failWith(Failure::LIMIT);
    }

    if (index >= wildcardLength_) {
        if (!change.add) {
            return true;
        }

        auto *grown = static_cast<std::uint8_t *>(std::realloc(wildcards_, index + 1));

        if (grown == nullptr) {
            return failWith(Failure::NO_MEMORY);
        }

        std::memset(grown + wildcardLength_, 0, index + 1 - wildcardLength_);
        wildcards_ = grown;
        wildcardLength_ = index + 1;
    }

    const std::uint8_t before = wildcards_[index];
    wildcards_[index] = change.add ? static_cast<std::uint8_t>(before | bit) : static_cast<std::uint8_t>(before & ~bit);

    if (before == 0 && wildcards_[index] != 0) {
        wildcardRecords_++;
    } else if (before != 0 && wildcards_[index] == 0) {
        wildcardRecords_--;
    }

    return true;
}

const QtpSubscriptions::CipherSlot *QtpSubscriptions::findCipher(std::uint64_t key) const {
    if (cipherCapacity_ == 0) {
        return nullptr;
    }

    const std::size_t mask = cipherCapacity_ - 1;

    for (std::size_t i = finish(key) & mask; cipherSlots_[i].used != 0; i = (i + 1) & mask) {
        if (cipherSlots_[i].key == key) {
            return &cipherSlots_[i];
        }
    }

    return nullptr;
}

bool QtpSubscriptions::rebuildCiphers() {
    const std::size_t capacity = capacityFor(cipherLive_ + 1);
    auto *slots = static_cast<CipherSlot *>(std::calloc(capacity, sizeof(CipherSlot)));

    if (slots == nullptr) {
        return false;
    }

    for (std::size_t i = 0; i < cipherCapacity_; i++) {
        const CipherSlot &old = cipherSlots_[i];

        if (old.used == 0 || old.contracts == 0) {
            continue;
        }

        std::size_t at = finish(old.key) & (capacity - 1);

        while (slots[at].used != 0) {
            at = (at + 1) & (capacity - 1);
        }

        slots[at] = old;
    }

    std::free(cipherSlots_);
    cipherSlots_ = slots;
    cipherCapacity_ = capacity;
    cipherUsed_ = cipherLive_;
    return true;
}

bool QtpSubscriptions::applyCipher(const SubscriptionChange &change) {
    const std::uint64_t key = cipherKey(change.record, change.cipher);
    const std::uint8_t bit = contractBit(change.contract);
    auto *slot = const_cast<CipherSlot *>(findCipher(key));

    if (slot != nullptr) {
        const std::uint8_t before = slot->contracts;

        if (change.add && before == 0 && full()) {
            return failWith(Failure::LIMIT); // a dead entry that would come to life
        }

        slot->contracts = change.add ? static_cast<std::uint8_t>(before | bit) : static_cast<std::uint8_t>(before & ~bit);

        if (before == 0 && slot->contracts != 0) {
            cipherLive_++;
        } else if (before != 0 && slot->contracts == 0) {
            cipherLive_--;
        }

        return true;
    }

    if (!change.add) {
        return true;
    }

    if (full()) {
        return failWith(Failure::LIMIT);
    }

    if ((cipherUsed_ + 1) * 10 > cipherCapacity_ * 7 && !rebuildCiphers()) {
        return failWith(Failure::NO_MEMORY);
    }

    const std::size_t mask = cipherCapacity_ - 1;
    std::size_t at = finish(key) & mask;

    while (cipherSlots_[at].used != 0) {
        at = (at + 1) & mask;
    }

    cipherSlots_[at].key = key;
    cipherSlots_[at].contracts = bit;
    cipherSlots_[at].used = 1;
    cipherUsed_++;
    cipherLive_++;
    return true;
}

const QtpSubscriptions::StringSlot *QtpSubscriptions::findString(std::uint64_t hash, std::int32_t record,
                                                                 const unsigned char *symbol,
                                                                 std::size_t size) const {
    if (stringCapacity_ == 0) {
        return nullptr;
    }

    const std::size_t mask = stringCapacity_ - 1;

    for (std::size_t i = hash & mask; stringSlots_[i].used != 0; i = (i + 1) & mask) {
        const StringSlot &slot = stringSlots_[i];

        if (slot.hash == hash && slot.record == record && slot.size == size &&
            (size == 0 || std::memcmp(slot.symbol, symbol, size) == 0)) {
            return &slot;
        }
    }

    return nullptr;
}

bool QtpSubscriptions::rebuildStrings() {
    const std::size_t capacity = capacityFor(stringLive_ + 1);
    auto *slots = static_cast<StringSlot *>(std::calloc(capacity, sizeof(StringSlot)));

    if (slots == nullptr) {
        return false;
    }

    for (std::size_t i = 0; i < stringCapacity_; i++) {
        const StringSlot &old = stringSlots_[i];

        if (old.used == 0) {
            continue;
        }

        if (old.contracts == 0) {
            std::free(old.symbol); // a dead entry goes
            symbolBytes_ -= old.size;
            continue;
        }

        std::size_t at = old.hash & (capacity - 1);

        while (slots[at].used != 0) {
            at = (at + 1) & (capacity - 1);
        }

        slots[at] = old;
    }

    std::free(stringSlots_);
    stringSlots_ = slots;
    stringCapacity_ = capacity;
    stringUsed_ = stringLive_;
    return true;
}

bool QtpSubscriptions::applyString(const SubscriptionChange &change, const unsigned char *symbol) {
    const std::size_t size = change.symbolSize;
    const std::uint64_t hash = stringHash(change.record, symbol, size);
    const std::uint8_t bit = contractBit(change.contract);
    auto *slot = const_cast<StringSlot *>(findString(hash, change.record, symbol, size));

    if (slot != nullptr) {
        const std::uint8_t before = slot->contracts;

        if (change.add && before == 0 && full()) {
            return failWith(Failure::LIMIT); // a dead entry that would come to life
        }

        slot->contracts = change.add ? static_cast<std::uint8_t>(before | bit) : static_cast<std::uint8_t>(before & ~bit);

        if (before == 0 && slot->contracts != 0) {
            stringLive_++;
        } else if (before != 0 && slot->contracts == 0) {
            stringLive_--;
        }

        return true;
    }

    if (!change.add) {
        return true;
    }

    if (full()) {
        return failWith(Failure::LIMIT);
    }

    // The removed entries keep their bytes until a rebuild drops them: one comes first when they make the difference.
    if (size > byteLimit_ - (symbolBytes_ < byteLimit_ ? symbolBytes_ : byteLimit_)) {
        if (stringUsed_ > stringLive_ && !rebuildStrings()) {
            return failWith(Failure::NO_MEMORY);
        }

        if (symbolBytes_ > byteLimit_ || size > byteLimit_ - symbolBytes_) {
            return failWith(Failure::BYTE_LIMIT);
        }
    }

    // The copy of the bytes first: a failed rebuild then leaves nothing to undo but the copy.
    auto *copy = static_cast<unsigned char *>(std::malloc(size == 0 ? 1 : size));

    if (copy == nullptr) {
        return failWith(Failure::NO_MEMORY);
    }

    if (size != 0) {
        std::memcpy(copy, symbol, size);
    }

    if ((stringUsed_ + 1) * 10 > stringCapacity_ * 7 && !rebuildStrings()) {
        std::free(copy);
        return failWith(Failure::NO_MEMORY);
    }

    const std::size_t mask = stringCapacity_ - 1;
    std::size_t at = hash & mask;

    while (stringSlots_[at].used != 0) {
        at = (at + 1) & mask;
    }

    stringSlots_[at].hash = hash;
    stringSlots_[at].symbol = copy;
    stringSlots_[at].size = size;
    stringSlots_[at].record = change.record;
    stringSlots_[at].contracts = bit;
    stringSlots_[at].used = 1;
    stringUsed_++;
    stringLive_++;
    symbolBytes_ += size;
    return true;
}

std::uint8_t QtpSubscriptions::contractsOf(std::int32_t record, std::int32_t cipher, const unsigned char *symbol,
                                           std::size_t symbolSize) const {
    if (record < 0) {
        return 0;
    }

    std::uint8_t contracts = 0;
    const auto index = static_cast<std::size_t>(record);

    if (index < wildcardLength_) {
        contracts = wildcards_[index];
    }

    if (cipher != 0) {
        const CipherSlot *slot = cipherLive_ != 0 ? findCipher(cipherKey(record, cipher)) : nullptr;
        return slot != nullptr ? static_cast<std::uint8_t>(contracts | slot->contracts) : contracts;
    }

    if (stringLive_ != 0) {
        const StringSlot *slot = findString(stringHash(record, symbol, symbolSize), record, symbol, symbolSize);

        if (slot != nullptr) {
            contracts = static_cast<std::uint8_t>(contracts | slot->contracts);
        }
    }

    return contracts;
}

} // namespace dxfg::tape
