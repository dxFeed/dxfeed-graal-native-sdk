// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_QTP_SUBSCRIPTION_HPP
#define DXFG_TAPE_QTP_SUBSCRIPTION_HPP

#include "encoding.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <type_traits>

/// What a peer subscribed to, as the sender of a network part needs it: one question per record, "is this (record,
/// symbol) subscribed in any contract". The table is owned by one thread (the sender), whose lookups allocate nothing;
/// the changes come from the parser of the receiver thread in batches that the owner applies.
///
/// Like the rest of the writer, this code needs no C++ runtime library: no exceptions and no operator new. Its memory
/// is malloc and free through RawArray and the tables below, and a call that runs out of memory returns false.
namespace dxfg::tape {

/// A growable array of trivially copyable elements on malloc. A call that needs memory returns false when there is
/// none, and then changes nothing.
template <typename T>
class RawArray {
    static_assert(std::is_trivially_copyable<T>::value, "RawArray holds trivially copyable elements");

public:
    RawArray() = default;
    RawArray(const RawArray &) = delete;
    RawArray &operator=(const RawArray &) = delete;

    RawArray(RawArray &&other) noexcept : data_(other.data_), size_(other.size_), capacity_(other.capacity_) {
        other.data_ = nullptr;
        other.size_ = 0;
        other.capacity_ = 0;
    }

    RawArray &operator=(RawArray &&other) noexcept {
        if (this != &other) {
            std::free(data_);
            data_ = other.data_;
            size_ = other.size_;
            capacity_ = other.capacity_;
            other.data_ = nullptr;
            other.size_ = 0;
            other.capacity_ = 0;
        }

        return *this;
    }

    ~RawArray() {
        std::free(data_);
    }

    T *data() {
        return data_;
    }

    const T *data() const {
        return data_;
    }

    std::size_t size() const {
        return size_;
    }

    bool empty() const {
        return size_ == 0;
    }

    T &operator[](std::size_t index) {
        return data_[index];
    }

    const T &operator[](std::size_t index) const {
        return data_[index];
    }

    /// Drops the elements and keeps the memory.
    void clear() {
        size_ = 0;
    }

    /// Cuts the array to count elements when it is longer.
    void truncate(std::size_t count) {
        if (count < size_) {
            size_ = count;
        }
    }

    bool reserve(std::size_t count) {
        if (count <= capacity_) {
            return true;
        }

        if (count > SIZE_MAX / sizeof(T)) {
            return false;
        }

        std::size_t grown = capacity_ * 2;
        grown = grown < count ? count : grown;
        grown = grown < MIN_CAPACITY ? MIN_CAPACITY : grown;
        grown = grown > SIZE_MAX / sizeof(T) ? count : grown;
        void *memory = std::realloc(data_, grown * sizeof(T));

        if (memory == nullptr) {
            return false;
        }

        data_ = static_cast<T *>(memory);
        capacity_ = grown;
        return true;
    }

    /// Sets the size; the elements that appear are zero.
    bool resize(std::size_t count) {
        if (!reserve(count)) {
            return false;
        }

        if (count > size_) {
            std::memset(static_cast<void *>(data_ + size_), 0, (count - size_) * sizeof(T));
        }

        size_ = count;
        return true;
    }

    bool push(const T &value) {
        if (!reserve(size_ + 1)) {
            return false;
        }

        data_[size_++] = value;
        return true;
    }

    bool append(const T *items, std::size_t count) {
        if (count == 0) {
            return true;
        }

        if (count > SIZE_MAX - size_ || !reserve(size_ + count)) {
            return false;
        }

        std::memcpy(static_cast<void *>(data_ + size_), items, count * sizeof(T));
        size_ += count;
        return true;
    }

    bool assign(const T *items, std::size_t count) {
        size_ = 0;
        return append(items, count);
    }

private:
    static constexpr std::size_t MIN_CAPACITY = 16;

    T *data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t capacity_ = 0;
};

/// The contracts of QD that a subscription belongs to, the bits of a mask in this order.
enum class QtpContract : std::uint8_t { TICKER = 0, STREAM = 1, HISTORY = 2 };

constexpr std::uint8_t contractBit(QtpContract contract) {
    return static_cast<std::uint8_t>(1u << static_cast<unsigned>(contract));
}

/// One subscribed or unsubscribed (record, symbol) of one contract, as a message of the peer carries it. The bytes of
/// a symbol that has no cipher are in the batch that holds the change.
struct SubscriptionChange {
    /// The number of the record in the local scheme (scheme::RECORDS).
    std::int32_t record = 0;
    QtpContract contract = QtpContract::TICKER;
    /// True for an ADD, false for a REMOVE.
    bool add = true;
    /// The cipher of the symbol (encoding::pentaCipher), or 0 for a symbol that QD writes as a string.
    std::int32_t cipher = 0;
    /// A symbol without a cipher, in the form that the writer holds it (EncodedRecord::symbol): 0xFD, the length in
    /// UTF-16 units as a compact int and the CESU-8 bytes. Its place in the batch; empty with a cipher.
    std::size_t symbolOffset = 0;
    std::size_t symbolSize = 0;

    /// Whether this is the symbol "*" of the peer, which stands for every symbol of the record.
    bool isWildcard() const {
        return cipher == encoding::wildcardCipher();
    }
};

/// A list of changes with the bytes of their symbols, which the receiver fills and the sender applies. It is moved
/// between the threads (RawArray moves) and reused with clear().
class SubscriptionBatch {
public:
    /// A position in the batch that rollback() returns to.
    struct Mark {
        std::size_t changes = 0;
        std::size_t bytes = 0;
    };

    /// Appends a change; false when there is no memory. symbol and size are the string form of a symbol without a
    /// cipher (cipher 0), else ignored.
    bool add(std::int32_t record, QtpContract contract, bool add, std::int32_t cipher, const unsigned char *symbol,
             std::size_t size) {
        SubscriptionChange change;
        change.record = record;
        change.contract = contract;
        change.add = add;
        change.cipher = cipher;
        change.symbolOffset = bytes_.size();
        change.symbolSize = cipher == 0 ? size : 0;

        if (cipher == 0 && !bytes_.append(symbol, size)) {
            return false;
        }

        if (!changes_.push(change)) {
            bytes_.truncate(change.symbolOffset);
            return false;
        }

        return true;
    }

    /// Appends a change whose symbol is already in the batch, from an earlier add() of this batch: it takes the place and
    /// the size of those bytes instead of a copy, so that a symbol repeated by many changes costs its bytes once. A
    /// rollback() to a mark before those bytes drops the change as well. False when there is no memory.
    bool addSharing(std::int32_t record, QtpContract contract, bool add, std::int32_t cipher,
                    std::size_t symbolOffset, std::size_t symbolSize) {
        SubscriptionChange change;
        change.record = record;
        change.contract = contract;
        change.add = add;
        change.cipher = cipher;
        change.symbolOffset = cipher == 0 ? symbolOffset : bytes_.size();
        change.symbolSize = cipher == 0 ? symbolSize : 0;
        return changes_.push(change);
    }

    std::size_t size() const {
        return changes_.size();
    }

    /// The bytes of the symbols held so far.
    std::size_t byteSize() const {
        return bytes_.size();
    }

    bool empty() const {
        return changes_.empty();
    }

    const SubscriptionChange &operator[](std::size_t index) const {
        return changes_[index];
    }

    /// The bytes of the symbol of a change of this batch: symbolSize of them, none with a cipher.
    const unsigned char *symbolOf(const SubscriptionChange &change) const {
        return bytes_.data() + change.symbolOffset;
    }

    Mark mark() const {
        return Mark{changes_.size(), bytes_.size()};
    }

    /// Drops what was added after the mark.
    void rollback(const Mark &mark) {
        changes_.truncate(mark.changes);
        bytes_.truncate(mark.bytes);
    }

    void clear() {
        changes_.clear();
        bytes_.clear();
    }

private:
    RawArray<SubscriptionChange> changes_;
    RawArray<unsigned char> bytes_;
};

/// The subscriptions of the peer: the symbols of each record in each contract. Memory comes from malloc; the lookups
/// allocate nothing.
class QtpSubscriptions {
public:
    /// The value of the limit that stands for none.
    static constexpr std::size_t UNLIMITED = SIZE_MAX;

    /// Why the last apply() returned false.
    enum class Failure : std::uint8_t {
        /// The last apply() succeeded.
        NONE = 0,
        /// There was no memory.
        NO_MEMORY = 1,
        /// The change would add a subscription beyond the limit (setLimit()).
        LIMIT = 2,
        /// The change would keep symbol bytes beyond the byte limit (setByteLimit()).
        BYTE_LIMIT = 3,
    };

    QtpSubscriptions() = default;
    explicit QtpSubscriptions(std::size_t limit) : limit_(limit) {}
    QtpSubscriptions(const QtpSubscriptions &) = delete;
    QtpSubscriptions &operator=(const QtpSubscriptions &) = delete;
    ~QtpSubscriptions();

    /// The largest number of subscribed (record, symbol) pairs, as size() counts them; UNLIMITED by default. A change
    /// that would make the table larger fails with Failure::LIMIT; the table keeps what it has (a lower limit than
    /// size() only refuses new subscriptions).
    void setLimit(std::size_t limit) {
        limit_ = limit;
    }

    std::size_t limit() const {
        return limit_;
    }

    /// The most bytes of the string symbols that the table keeps (the copies of the bytes, those of the entries that
    /// are removed but not dropped yet included); UNLIMITED by default. A change that would keep more fails with
    /// Failure::BYTE_LIMIT.
    void setByteLimit(std::size_t limit) {
        byteLimit_ = limit;
    }

    /// The bytes of the string symbols that the table keeps.
    std::size_t symbolBytes() const {
        return symbolBytes_;
    }

    /// Applies an ADD (sets the bit of the contract) or a REMOVE (clears it) of the change; symbol is its bytes (the
    /// string form, for a change without a cipher). False when there is no memory or the limit is reached, failure()
    /// tells which, and then the change is not applied.
    bool apply(const SubscriptionChange &change, const unsigned char *symbol);

    /// Applies the changes of a batch in order; false at the first one that fails (see failure()).
    bool apply(const SubscriptionBatch &batch);

    /// The reason that the last apply() failed, NONE after a success.
    Failure failure() const {
        return failure_;
    }

    /// The contracts (a mask of contractBit) in which the symbol of the record is subscribed, a wildcard of the record
    /// included. The symbol is as the writer holds it (EncodedRecord): the cipher when it is not 0, else the
    /// bytes of the string form at symbol. 0 when it is subscribed nowhere.
    std::uint8_t contractsOf(std::int32_t record, std::int32_t cipher, const unsigned char *symbol,
                             std::size_t symbolSize) const;

    /// Whether the symbol of the record is subscribed in any contract: the question of the sender for each record.
    bool isSubscribed(std::int32_t record, std::int32_t cipher, const unsigned char *symbol,
                      std::size_t symbolSize) const {
        return contractsOf(record, cipher, symbol, symbolSize) != 0;
    }

    /// The number of subscribed (record, symbol) pairs; the wildcard of a record counts as one.
    std::size_t size() const {
        return cipherLive_ + stringLive_ + wildcardRecords_;
    }

    bool empty() const {
        return size() == 0;
    }

    /// Forgets everything: a new connection starts with no subscription.
    void clear();

private:
    // The two hash tables use open addressing without deletion: an entry whose contracts are all removed stays as a
    // dead entry (its slot keeps the probe chains) and comes back to life when the key is added again; a rebuild, which
    // the table does when it is 70% used, drops the dead ones.
    struct CipherSlot {
        std::uint64_t key;
        std::uint8_t contracts;
        std::uint8_t used;
    };

    struct StringSlot {
        std::uint64_t hash;
        unsigned char *symbol;
        std::size_t size;
        std::int32_t record;
        std::uint8_t contracts;
        std::uint8_t used;
    };

    bool full() const {
        return size() >= limit_;
    }

    bool failWith(Failure failure) {
        failure_ = failure;
        return false;
    }

    bool applyWildcard(const SubscriptionChange &change);
    bool applyCipher(const SubscriptionChange &change);
    bool applyString(const SubscriptionChange &change, const unsigned char *symbol);
    bool rebuildCiphers();
    bool rebuildStrings();
    const CipherSlot *findCipher(std::uint64_t key) const;
    const StringSlot *findString(std::uint64_t hash, std::int32_t record, const unsigned char *symbol,
                                 std::size_t size) const;

    CipherSlot *cipherSlots_ = nullptr;
    std::size_t cipherCapacity_ = 0; // a power of two, or 0
    std::size_t cipherUsed_ = 0;     // the occupied slots, dead ones included
    std::size_t cipherLive_ = 0;
    StringSlot *stringSlots_ = nullptr;
    std::size_t stringCapacity_ = 0;
    std::size_t stringUsed_ = 0;
    std::size_t stringLive_ = 0;
    /// The wildcard of each record by its number: the mask of contracts.
    std::uint8_t *wildcards_ = nullptr;
    std::size_t wildcardLength_ = 0;
    std::size_t wildcardRecords_ = 0;
    std::size_t limit_ = UNLIMITED;
    std::size_t byteLimit_ = UNLIMITED;
    std::size_t symbolBytes_ = 0;
    Failure failure_ = Failure::NONE;
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_QTP_SUBSCRIPTION_HPP
