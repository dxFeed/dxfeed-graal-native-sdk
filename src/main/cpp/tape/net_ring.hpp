// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_NET_RING_HPP
#define DXFG_TAPE_NET_RING_HPP

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef _MSC_VER
#    include <intrin.h>
#endif

namespace dxfg::tape {

namespace ring_detail {

// The two positions of the ring are read by the thread that does not own them: through these only. A position is below
// 2^31, so it fits a 32-bit atomic that every target has.
inline std::uint32_t loadAcquire(const std::uint32_t *value) {
#if defined(_MSC_VER)
#    if (defined(_M_IX86) || defined(_M_X64)) && !defined(_M_ARM64EC)
    // Loads are acquire loads on x86; the barrier stops the compiler only.
    const auto loaded = static_cast<std::uint32_t>(__iso_volatile_load32(reinterpret_cast<const volatile int *>(value)));
    _ReadWriteBarrier();
    return loaded;
#    else
    return static_cast<std::uint32_t>(_InterlockedCompareExchange(
        reinterpret_cast<volatile long *>(const_cast<std::uint32_t *>(value)), 0, 0));
#    endif
#else
    return __atomic_load_n(value, __ATOMIC_ACQUIRE);
#endif
}

inline void storeRelease(std::uint32_t *value, std::uint32_t newValue) {
#if defined(_MSC_VER)
#    if (defined(_M_IX86) || defined(_M_X64)) && !defined(_M_ARM64EC)
    // Stores are release stores on x86; the barrier stops the compiler only.
    _ReadWriteBarrier();
    __iso_volatile_store32(reinterpret_cast<volatile int *>(value), static_cast<int>(newValue));
#    else
    _InterlockedExchange(reinterpret_cast<volatile long *>(value), static_cast<long>(newValue));
#    endif
#else
    __atomic_store_n(value, newValue, __ATOMIC_RELEASE);
#endif
}

} // namespace ring_detail

/// The result of NetRing::push().
enum class RingPush : std::uint8_t {
    /// The record is in the ring.
    OK,
    /// The ring has no room for it now; nothing changed. The consumer may free room: try again later.
    FULL,
    /// The record is longer than NetRing::maxRecordSize(): it never fits, whatever the consumer does.
    TOO_LARGE,
};

/// A ring of bytes for one producer thread and one consumer thread: the caller of a network part hands records
/// to its sender through it. The records are of any size up to maxRecordSize(), each framed with its length, and each
/// goes in whole and comes out whole in one contiguous piece (a record that would cross the end of the memory goes to
/// its start instead, and the consumer skips the gap), so neither side reassembles anything.
///
/// Nothing blocks and nothing makes a system call: push() copies the record or says at once that there is no room.
/// The memory is allocated once, by init(), with malloc. Nothing uses exceptions or the C++ runtime.
///
/// Threads. Exactly one thread calls push() (the producer) and exactly one calls peek(), pop() and discard() (the
/// consumer); the two may be different threads at any time. usedBytes(), capacity(), isPastHalf() and maxRecordSize()
/// may be called by any thread, and usedBytes() and isPastHalf() give a value that the other side may change at once.
/// init() and release() run with no other call in progress, and the memory of a ring is visible to the other thread
/// only through what the caller publishes about the ring itself (a thread start, a lock).
///
/// The positions are published with release stores and read with acquire loads: the consumer sees the bytes of a
/// record when it sees the producer's position past them, and the producer reuses the bytes of a record when it sees
/// the consumer's position past them.
class NetRing {
  public:
    NetRing() = default;
    NetRing(const NetRing &) = delete;
    NetRing &operator=(const NetRing &) = delete;

    ~NetRing() {
        release();
    }

    /// The smallest capacity that init() accepts, and the largest.
    static constexpr std::size_t MIN_CAPACITY = 64;
    static constexpr std::size_t MAX_CAPACITY = 0x40000000;

    /// Allocates a ring of at least `capacity` bytes (rounded down to a multiple of 4, which holds the framing too:
    /// each record takes 4 bytes more than its size rounded up to a multiple of 4). False, and the ring unusable, for a
    /// capacity out of MIN_CAPACITY..MAX_CAPACITY or no memory. A ring that is initialised already is released first.
    bool init(std::size_t capacity) {
        release();

        if (capacity < MIN_CAPACITY || capacity > MAX_CAPACITY) {
            return false;
        }

        capacity &= ~std::size_t{3};
        memory_ = static_cast<unsigned char *>(std::malloc(capacity));

        if (memory_ == nullptr) {
            return false;
        }

        capacity_ = static_cast<std::uint32_t>(capacity);
        // A record that needs room in the middle of an empty ring may have to wait for the gap at its end, so only the
        // half of the ring that is free whatever the position is guaranteed: the two parts of the ring around the
        // position cannot both be shorter than that.
        maxRecordSize_ = static_cast<std::uint32_t>(((capacity - FRAME) / 2 - FRAME) & ~std::size_t{3});
        head_ = 0;
        tail_ = 0;
        pending_ = 0;
        pushed_ = 0;
        popped_ = 0;
        return true;
    }

    /// Frees the memory. Everything in the ring is lost.
    void release() {
        std::free(memory_);
        memory_ = nullptr;
        capacity_ = 0;
        maxRecordSize_ = 0;
        head_ = 0;
        tail_ = 0;
        pending_ = 0;
        pushed_ = 0;
        popped_ = 0;
    }

    /// The size of the memory, 0 before init().
    std::size_t capacity() const {
        return capacity_;
    }

    /// The size of the largest record that push() takes: a record up to this fits an empty ring whatever the position
    /// in it; a larger one is TOO_LARGE. It is about the half of the capacity.
    std::size_t maxRecordSize() const {
        return maxRecordSize_;
    }

    /// The producer: copies a record into the ring. OK, FULL when there is no room now (nothing changed), TOO_LARGE for
    /// a record longer than maxRecordSize(). A record of size 0 is allowed.
    RingPush push(const void *data, std::size_t size) {
        // Before init() the limit is 0 and the memory is none: nothing is taken.
        if (memory_ == nullptr || size > maxRecordSize_) {
            return RingPush::TOO_LARGE;
        }

        const std::uint32_t need = FRAME + roundUp(static_cast<std::uint32_t>(size));
        const std::uint32_t head = head_;
        const std::uint32_t tail = ring_detail::loadAcquire(&tail_);
        // One frame stays free, so that a full ring is told from an empty one by the positions.
        const std::uint32_t used = head >= tail ? head - tail : capacity_ - (tail - head);
        const std::uint32_t room = capacity_ - FRAME - used;
        const std::uint32_t toEnd = capacity_ - head;
        std::uint32_t at = head;

        if (need <= toEnd) {
            if (need > room) {
                return RingPush::FULL;
            }
        } else {
            // The record goes to the start of the memory, and the gap up to the end is skipped.
            if (toEnd + need > room) {
                return RingPush::FULL;
            }

            putFrame(head, GAP);
            at = 0;
        }

        putFrame(at, static_cast<std::uint32_t>(size));

        if (size > 0) {
            std::memcpy(memory_ + at + FRAME, data, size);
        }

        const std::uint32_t next = at + need;
        ring_detail::storeRelease(&head_, next == capacity_ ? 0 : next);
        pushed_++;
        return RingPush::OK;
    }

    /// The producer: the records that push() took since init(). A record numbered n by it (counting from 0) has left the
    /// ring once the consumer's poppedCount() is past n.
    std::uint64_t pushedCount() const {
        return pushed_;
    }

    /// The consumer: the records that pop() and discard() released since init().
    std::uint64_t poppedCount() const {
        return popped_;
    }

    /// The consumer: the next record, or nullptr when the ring is empty. The bytes stay valid, and the producer does
    /// not reuse them, until pop(). Calling peek() again before pop() gives the same record.
    const unsigned char *peek(std::size_t &size) {
        const std::uint32_t head = ring_detail::loadAcquire(&head_);
        std::uint32_t tail = tail_;

        if (tail == head) {
            size = 0;
            return nullptr;
        }

        std::uint32_t length = frameAt(tail);

        if (length == GAP) {
            // The rest of the memory is a gap: the record is at its start. The producer wrote both before it moved
            // its position, so the record is there.
            tail = 0;
            ring_detail::storeRelease(&tail_, 0);
            length = frameAt(0);
        }

        pending_ = FRAME + roundUp(length);
        size = length;
        return memory_ + tail + FRAME;
    }

    /// The consumer: releases the record that peek() returned, for the producer to reuse. Only after a peek() that
    /// returned a record.
    void pop() {
        const std::uint32_t next = tail_ + pending_;
        pending_ = 0;
        popped_++;
        ring_detail::storeRelease(&tail_, next == capacity_ ? 0 : next);
    }

    /// The consumer: drops all the records the ring holds now and tells how many (a record that the producer adds
    /// meanwhile may stay). Used when the connection ends and what waits for it is lost.
    std::size_t discard() {
        const std::uint32_t head = ring_detail::loadAcquire(&head_);
        std::uint32_t tail = tail_;
        std::size_t count = 0;

        while (tail != head) {
            const std::uint32_t length = frameAt(tail);

            if (length == GAP) {
                tail = 0;
                continue;
            }

            count++;
            tail += FRAME + roundUp(length);

            if (tail == capacity_) {
                tail = 0;
            }
        }

        pending_ = 0;
        popped_ += count;
        ring_detail::storeRelease(&tail_, tail);
        return count;
    }

    /// The bytes that the records hold in the ring now, with their framing and the gaps: a value that the other side
    /// may have changed already.
    std::size_t usedBytes() const {
        const std::uint32_t head = ring_detail::loadAcquire(&head_);
        const std::uint32_t tail = ring_detail::loadAcquire(&tail_);
        return head >= tail ? head - tail : capacity_ - (tail - head);
    }

    /// Whether more than the half of the memory is in use (usedBytes()): the producer's cue to wake the consumer.
    bool isPastHalf() const {
        return usedBytes() > capacity_ / 2;
    }

  private:
    // The frame of a record: its size in a 32-bit word. GAP, which no size can be, stands for "the rest of the memory
    // is skipped".
    static constexpr std::uint32_t FRAME = 4;
    static constexpr std::uint32_t GAP = 0xFFFFFFFFu;
    static constexpr std::size_t CACHE_LINE = 64;

    static std::uint32_t roundUp(std::uint32_t size) {
        return (size + 3) & ~std::uint32_t{3};
    }

    void putFrame(std::uint32_t at, std::uint32_t value) {
        std::memcpy(memory_ + at, &value, sizeof(value));
    }

    std::uint32_t frameAt(std::uint32_t at) const {
        std::uint32_t value = 0;
        std::memcpy(&value, memory_ + at, sizeof(value));
        return value;
    }

    unsigned char *memory_ = nullptr;
    std::uint32_t capacity_ = 0;
    std::uint32_t maxRecordSize_ = 0;
    // The producer writes head_, the consumer tail_ and pending_; each reads the other's position by acquire. The
    // positions sit a cache line apart, so that the two threads do not fight over one line. Only clang warns of an
    // unused private field, and GCC before 11 rejects [[maybe_unused]] on a field, so the attribute is clang's.
#if defined(__clang__)
    [[maybe_unused]]
#endif
    unsigned char padBefore_[CACHE_LINE] = {};
    std::uint32_t head_ = 0;
    // The producer's count of the records it pushed: the producer's own, beside its position.
    std::uint64_t pushed_ = 0;
#if defined(__clang__)
    [[maybe_unused]]
#endif
    unsigned char padBetween_[CACHE_LINE] = {};
    std::uint32_t tail_ = 0;
    // The bytes of the record that peek() returned.
    std::uint32_t pending_ = 0;
    // The consumer's count of the records it released.
    std::uint64_t popped_ = 0;
#if defined(__clang__)
    [[maybe_unused]]
#endif
    unsigned char padAfter_[CACHE_LINE] = {};
};

} // namespace dxfg::tape

#endif // DXFG_TAPE_NET_RING_HPP
