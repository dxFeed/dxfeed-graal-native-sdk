// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_NET_CONFLATION_HPP
#define DXFG_TAPE_NET_CONFLATION_HPP

#include "qtp_subscription.hpp"

#include <cstddef>
#include <cstdint>

/// The conflation table of a network part under pressure: the latest value of each (record, symbol) that waits for
/// the sender. Like the rest of the writer it needs no C++ runtime library: its memory comes from malloc, and a call
/// that runs out of memory returns a result that says so and changes nothing.
namespace dxfg::tape {

/// The latest value of each key: a key is a record and a symbol (its cipher, or the bytes of its string form when the
/// cipher is 0), a value is bytes of any size. A value put for a key that the table holds replaces the older one.
///
/// The entries come out (next()) in the order of the first put of their keys, except that a value larger than the room
/// of its entry moves the entry to the end; the cost of a pass is that of the entries and the bytes they hold, not of
/// the size the table once had. clear() keeps the memory for the next use; the entries and
/// their bytes live in one block of memory that grows as needed, and the room of the values that newer, larger ones
/// replaced is taken back once it outweighs the live bytes.
///
/// Threads. One thread at a time: the network part guards its table with a mutex, and its sender swaps a full one for
/// an empty one (swap()) to send it outside the lock.
class NetConflation {
  public:
    /// The result of put().
    enum class Put : std::uint8_t {
        /// The key is new: the table has one entry more.
        ADDED,
        /// The key was there: its older value is gone.
        REPLACED,
        /// No memory: the table is as it was.
        NO_MEMORY,
    };

    /// An entry as next() gives it: the bytes stay valid until the next call that changes the table.
    struct Entry {
        std::int32_t record = 0;
        std::int32_t cipher = 0;
        const unsigned char *symbol = nullptr;
        std::size_t symbolSize = 0;
        const unsigned char *value = nullptr;
        std::size_t valueSize = 0;
    };

    NetConflation() = default;
    NetConflation(const NetConflation &) = delete;
    NetConflation &operator=(const NetConflation &) = delete;
    ~NetConflation();

    /// Keeps the value as the latest one of the key; the symbol bytes count only when the cipher is 0.
    Put put(std::int32_t record, std::int32_t cipher, const unsigned char *symbol, std::size_t symbolSize,
            const unsigned char *value, std::size_t valueSize);

    /// The entry at `cursor` in the order of the last puts, and moves the cursor past it; false after the last one. A
    /// cursor starts at 0 and is valid until the next call that changes the table.
    bool next(std::size_t &cursor, Entry &entry) const;

    /// The number of the keys.
    std::size_t size() const {
        return live_;
    }

    bool empty() const {
        return live_ == 0;
    }

    /// The bytes of memory that the table holds, for a diagnosis.
    std::size_t memoryBytes() const;

    /// Drops every entry and keeps the memory.
    void clear();

    /// Frees the memory as well.
    void release();

    /// Exchanges the contents of the two tables.
    void swap(NetConflation &other);

  private:
    // The head of an entry in the block, 8-byte aligned, followed by the symbol bytes and the room of the value (both
    // rounded up to 8 bytes). A replaced entry stays in the block, marked dead, until the block is compacted.
    struct Head {
        std::uint64_t slot;
        std::int32_t record;
        std::int32_t cipher;
        std::uint32_t symbolSize;
        std::uint32_t valueSize;
        std::uint32_t valueRoom;
        std::uint32_t dead;
    };

    static_assert(sizeof(Head) % 8 == 0, "the symbol bytes that follow a head must stay 8-byte aligned");

    // A slot of the hash table: the hash of the key and the offset of its entry in the block plus 1 (0 for none).
    struct Slot {
        std::uint64_t hash;
        std::uint64_t entry;
    };

    static std::size_t entrySize(const Head &head);
    Head headAt(std::size_t offset) const;
    void putHead(std::size_t offset, const Head &head);
    std::size_t find(std::uint64_t hash, std::int32_t record, std::int32_t cipher, const unsigned char *symbol,
                     std::size_t symbolSize) const;
    // Appends an entry; the symbol and the value must not point into the block unless its memory is reserved.
    bool append(const Head &head, const unsigned char *symbol, const unsigned char *value, std::size_t &offset);
    bool grow();
    bool compact();

    RawArray<unsigned char> block_;
    Slot *slots_ = nullptr;
    std::size_t capacity_ = 0; // a power of two, or 0
    std::size_t live_ = 0;
    std::size_t liveBytes_ = 0;
    std::size_t deadBytes_ = 0;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_NET_CONFLATION_HPP
