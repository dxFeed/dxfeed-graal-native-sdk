// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "net_conflation.hpp"

#include <cstdlib>
#include <cstring>

namespace dxfg::tape {

namespace {

constexpr std::size_t MIN_SLOTS = 16;
// The dead bytes below this are not worth a compaction.
constexpr std::size_t MIN_COMPACTION = std::size_t{64} << 10;
// A value larger than this is not kept (nor is a symbol): the sizes of an entry are 32-bit.
constexpr std::size_t MAX_PART_SIZE = std::size_t{1} << 30;

std::size_t roundUp(std::size_t size) {
    return (size + 7) & ~std::size_t{7};
}

std::uint64_t keyHash(std::int32_t record, std::int32_t cipher, const unsigned char *symbol, std::size_t size) {
    // FNV-1a over the record, the cipher and the bytes, then the finalizer of splitmix64, which spreads the bits over
    // the low ones that a power-of-two table uses.
    std::uint64_t hash = 0xCBF29CE484222325ull;
    hash = (hash ^ static_cast<std::uint32_t>(record)) * 0x100000001B3ull;
    hash = (hash ^ static_cast<std::uint32_t>(cipher)) * 0x100000001B3ull;

    for (std::size_t i = 0; i < size; i++) {
        hash = (hash ^ symbol[i]) * 0x100000001B3ull;
    }

    hash = (hash ^ (hash >> 30)) * 0xBF58476D1CE4E5B9ull;
    hash = (hash ^ (hash >> 27)) * 0x94D049BB133111EBull;
    return hash ^ (hash >> 31);
}

} // namespace

NetConflation::~NetConflation() {
    release();
}

std::size_t NetConflation::entrySize(const Head &head) {
    return sizeof(Head) + roundUp(head.symbolSize) + head.valueRoom;
}

NetConflation::Head NetConflation::headAt(std::size_t offset) const {
    Head head;
    std::memcpy(&head, block_.data() + offset, sizeof(head));
    return head;
}

void NetConflation::putHead(std::size_t offset, const Head &head) {
    std::memcpy(block_.data() + offset, &head, sizeof(head));
}

std::size_t NetConflation::find(std::uint64_t hash, std::int32_t record, std::int32_t cipher,
                                const unsigned char *symbol, std::size_t symbolSize) const {
    if (capacity_ == 0) {
        return SIZE_MAX;
    }

    const std::size_t mask = capacity_ - 1;

    for (std::size_t i = hash & mask; slots_[i].entry != 0; i = (i + 1) & mask) {
        if (slots_[i].hash != hash) {
            continue;
        }

        const std::size_t offset = static_cast<std::size_t>(slots_[i].entry - 1);
        const Head head = headAt(offset);

        if (head.record == record && head.cipher == cipher && head.symbolSize == symbolSize &&
            (symbolSize == 0 || std::memcmp(block_.data() + offset + sizeof(Head), symbol, symbolSize) == 0)) {
            return i;
        }
    }

    return SIZE_MAX;
}

bool NetConflation::append(const Head &head, const unsigned char *symbol, const unsigned char *value,
                           std::size_t &offset) {
    const std::size_t size = entrySize(head);
    offset = block_.size();

    // The memory first, so that nothing changes without it; the zeros of resize() are the padding.
    if (size > SIZE_MAX - offset || !block_.reserve(offset + size) || !block_.resize(offset + size)) {
        return false;
    }

    putHead(offset, head);

    if (head.symbolSize > 0) {
        std::memcpy(block_.data() + offset + sizeof(Head), symbol, head.symbolSize);
    }

    if (head.valueSize > 0) {
        std::memcpy(block_.data() + offset + sizeof(Head) + roundUp(head.symbolSize), value, head.valueSize);
    }

    return true;
}

bool NetConflation::grow() {
    const std::size_t capacity = capacity_ == 0 ? MIN_SLOTS : capacity_ * 2;

    if (capacity > SIZE_MAX / sizeof(Slot)) {
        return false;
    }

    auto *slots = static_cast<Slot *>(std::calloc(capacity, sizeof(Slot)));

    if (slots == nullptr) {
        return false;
    }

    const std::size_t mask = capacity - 1;

    for (std::size_t i = 0; i < capacity_; i++) {
        if (slots_[i].entry == 0) {
            continue;
        }

        std::size_t at = slots_[i].hash & mask;

        while (slots[at].entry != 0) {
            at = (at + 1) & mask;
        }

        slots[at] = slots_[i];
        const std::size_t offset = static_cast<std::size_t>(slots_[i].entry - 1);
        Head head = headAt(offset);
        head.slot = at;
        putHead(offset, head);
    }

    std::free(slots_);
    slots_ = slots;
    capacity_ = capacity;
    return true;
}

bool NetConflation::compact() {
    RawArray<unsigned char> block;

    if (!block.reserve(liveBytes_)) {
        return false;
    }

    for (std::size_t offset = 0; offset < block_.size();) {
        const Head head = headAt(offset);
        const std::size_t size = entrySize(head);

        if (head.dead == 0) {
            slots_[head.slot].entry = block.size() + 1;
            block.append(block_.data() + offset, size); // within the reserve
        }

        offset += size;
    }

    block_ = static_cast<RawArray<unsigned char> &&>(block);
    deadBytes_ = 0;
    return true;
}

NetConflation::Put NetConflation::put(std::int32_t record, std::int32_t cipher, const unsigned char *symbol,
                                      std::size_t symbolSize, const unsigned char *value, std::size_t valueSize) {
    if (cipher != 0) {
        symbolSize = 0;
    }

    if (symbolSize > MAX_PART_SIZE || valueSize > MAX_PART_SIZE) {
        return Put::NO_MEMORY;
    }

    const std::uint64_t hash = keyHash(record, cipher, symbol, symbolSize);
    const std::size_t found = find(hash, record, cipher, symbol, symbolSize);

    if (found != SIZE_MAX) {
        const std::size_t offset = static_cast<std::size_t>(slots_[found].entry - 1);
        Head head = headAt(offset);

        if (valueSize <= head.valueRoom) {
            // The newer value takes the room of the older one.
            if (valueSize > 0) {
                std::memcpy(block_.data() + offset + sizeof(Head) + roundUp(head.symbolSize), value, valueSize);
            }

            head.valueSize = static_cast<std::uint32_t>(valueSize);
            putHead(offset, head);
            return Put::REPLACED;
        }

        // A larger value: a new entry at the end, and the old one is dead.
        Head grown = head;
        grown.valueSize = static_cast<std::uint32_t>(valueSize);
        grown.valueRoom = static_cast<std::uint32_t>(roundUp(valueSize + valueSize / 8));
        std::size_t at = 0;

        // The memory first: the symbol comes from the block itself, which the growth may move.
        if (entrySize(grown) > SIZE_MAX - block_.size() || !block_.reserve(block_.size() + entrySize(grown)) ||
            !append(grown, block_.data() + offset + sizeof(Head), value, at)) {
            return Put::NO_MEMORY;
        }

        head.dead = 1;
        putHead(offset, head);
        slots_[found].entry = at + 1;
        deadBytes_ += entrySize(head);
        liveBytes_ += entrySize(grown) - entrySize(head);

        if (deadBytes_ >= MIN_COMPACTION && deadBytes_ > liveBytes_) {
            compact(); // without memory the dead bytes stay until the next try
        }

        return Put::REPLACED;
    }

    if ((live_ + 1) * 10 > capacity_ * 7 && !grow()) {
        return Put::NO_MEMORY;
    }

    const std::size_t mask = capacity_ - 1;
    std::size_t slot = hash & mask;

    while (slots_[slot].entry != 0) {
        slot = (slot + 1) & mask;
    }

    Head head{};
    head.slot = slot;
    head.record = record;
    head.cipher = cipher;
    head.symbolSize = static_cast<std::uint32_t>(symbolSize);
    head.valueSize = static_cast<std::uint32_t>(valueSize);
    // Some room beyond the value, so that a newer value of the key that is a little larger takes the same place.
    head.valueRoom = static_cast<std::uint32_t>(roundUp(valueSize + valueSize / 8));
    std::size_t at = 0;

    if (!append(head, symbol, value, at)) {
        return Put::NO_MEMORY;
    }

    slots_[slot].hash = hash;
    slots_[slot].entry = at + 1;
    live_++;
    liveBytes_ += entrySize(head);
    return Put::ADDED;
}

bool NetConflation::next(std::size_t &cursor, Entry &entry) const {
    while (cursor < block_.size()) {
        const std::size_t offset = cursor;
        const Head head = headAt(offset);
        cursor += entrySize(head);

        if (head.dead != 0) {
            continue;
        }

        entry.record = head.record;
        entry.cipher = head.cipher;
        entry.symbol = block_.data() + offset + sizeof(Head);
        entry.symbolSize = head.symbolSize;
        entry.value = entry.symbol + roundUp(head.symbolSize);
        entry.valueSize = head.valueSize;
        return true;
    }

    return false;
}

std::size_t NetConflation::memoryBytes() const {
    return block_.size() + capacity_ * sizeof(Slot);
}

void NetConflation::clear() {
    // Only the slots of the entries are emptied: the cost is that of the entries, not of the size of the table.
    for (std::size_t offset = 0; offset < block_.size();) {
        const Head head = headAt(offset);

        if (head.dead == 0) {
            slots_[head.slot].hash = 0;
            slots_[head.slot].entry = 0;
        }

        offset += entrySize(head);
    }

    block_.clear();
    live_ = 0;
    liveBytes_ = 0;
    deadBytes_ = 0;
}

void NetConflation::release() {
    std::free(slots_);
    slots_ = nullptr;
    capacity_ = 0;
    block_ = RawArray<unsigned char>();
    live_ = 0;
    liveBytes_ = 0;
    deadBytes_ = 0;
}

void NetConflation::swap(NetConflation &other) {
    RawArray<unsigned char> block(static_cast<RawArray<unsigned char> &&>(block_));
    block_ = static_cast<RawArray<unsigned char> &&>(other.block_);
    other.block_ = static_cast<RawArray<unsigned char> &&>(block);

    Slot *const slots = slots_;
    slots_ = other.slots_;
    other.slots_ = slots;

    const std::size_t sizes[4] = {capacity_, live_, liveBytes_, deadBytes_};
    capacity_ = other.capacity_;
    live_ = other.live_;
    liveBytes_ = other.liveBytes_;
    deadBytes_ = other.deadBytes_;
    other.capacity_ = sizes[0];
    other.live_ = sizes[1];
    other.liveBytes_ = sizes[2];
    other.deadBytes_ = sizes[3];
}

} // namespace dxfg::tape
