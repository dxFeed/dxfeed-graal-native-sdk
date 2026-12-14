// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The ring that hands records from the caller to the sender of a network part (net_ring.hpp): the order and the content
// of the records, the wrap around the end of the memory with records of mixed sizes, a full ring that refuses at once,
// the limit on a record, the discard of everything, and a producer and a consumer on two threads.

#include <doctest.h>

#include "net_ring.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace dxfg::tape::test {

namespace {

using Bytes = std::vector<unsigned char>;

// A record whose bytes follow from its number and size, so that a reader checks it without keeping a copy.
Bytes recordOf(std::uint64_t number, std::size_t size) {
    Bytes bytes(size);

    for (std::size_t i = 0; i < size; i++) {
        bytes[i] = static_cast<unsigned char>(number * 31 + i * 7);
    }

    if (size >= sizeof(number)) {
        std::memcpy(bytes.data(), &number, sizeof(number));
    }

    return bytes;
}

bool matches(const unsigned char *data, std::size_t size, std::uint64_t number, std::size_t expectedSize) {
    if (size != expectedSize) {
        return false;
    }

    const Bytes expected = recordOf(number, expectedSize);
    return size == 0 || std::memcmp(data, expected.data(), size) == 0;
}

// The size of the record of a number: from 8 up to a few hundred bytes, not a multiple of the word.
std::size_t sizeOf(std::uint64_t number, std::size_t limit) {
    const std::size_t size = 8 + static_cast<std::size_t>(number * 2654435761u % 211);
    return size < limit ? size : limit;
}

std::uint64_t numberOf(const unsigned char *data) {
    std::uint64_t number = 0;
    std::memcpy(&number, data, sizeof(number));
    return number;
}

} // namespace

TEST_CASE("ring: init takes a capacity in its range and nothing else") {
    NetRing ring;
    CHECK(ring.capacity() == 0);
    CHECK_FALSE(ring.init(0));
    CHECK_FALSE(ring.init(NetRing::MIN_CAPACITY - 1));
    CHECK_FALSE(ring.init(NetRing::MAX_CAPACITY + 1));
    CHECK_FALSE(ring.init(static_cast<std::size_t>(-1)));
    CHECK(ring.capacity() == 0);
    CHECK(ring.maxRecordSize() == 0);

    // A ring that is not initialised holds nothing, and refuses a record.
    std::size_t size = 1;
    CHECK(ring.peek(size) == nullptr);
    CHECK(size == 0);
    CHECK(ring.push("x", 1) == RingPush::TOO_LARGE);

    REQUIRE(ring.init(1000));
    CHECK(ring.capacity() == 1000);
    REQUIRE(ring.init(1002)); // rounded down to a multiple of 4
    CHECK(ring.capacity() == 1000);
    CHECK(ring.maxRecordSize() > 0);
    CHECK(ring.maxRecordSize() <= ring.capacity() / 2);
    CHECK(ring.usedBytes() == 0);
}

TEST_CASE("ring: records come out in order and whole") {
    NetRing ring;
    REQUIRE(ring.init(4096));

    for (std::uint64_t number = 0; number < 10; number++) {
        const Bytes record = recordOf(number, 8 + number * 3);
        REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);
    }

    for (std::uint64_t number = 0; number < 10; number++) {
        std::size_t size = 0;
        const unsigned char *data = ring.peek(size);
        REQUIRE(data != nullptr);
        CHECK(matches(data, size, number, 8 + number * 3));

        // A peek again gives the same record.
        std::size_t again = 0;
        CHECK(ring.peek(again) == data);
        CHECK(again == size);
        ring.pop();
    }

    std::size_t size = 0;
    CHECK(ring.peek(size) == nullptr);
    CHECK(ring.usedBytes() == 0);
}

TEST_CASE("ring: a record of no bytes is a record") {
    NetRing ring;
    REQUIRE(ring.init(256));
    REQUIRE(ring.push(nullptr, 0) == RingPush::OK);
    const Bytes record = recordOf(5, 9);
    REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);

    std::size_t size = 99;
    const unsigned char *data = ring.peek(size);
    REQUIRE(data != nullptr);
    CHECK(size == 0);
    ring.pop();
    data = ring.peek(size);
    REQUIRE(data != nullptr);
    CHECK(matches(data, size, 5, 9));
    ring.pop();
    CHECK(ring.peek(size) == nullptr);
}

TEST_CASE("ring: records of mixed sizes wrap around the end of the memory, whole and in order") {
    // A small ring and records of many sizes: the position meets the end of the memory in every way, with the room for
    // the record there, with a gap that is the frame only, and with a longer gap.
    static constexpr std::size_t CAPACITIES[] = {64, 100, 256, 1000, 1024};

    for (const std::size_t capacity : CAPACITIES) {
        NetRing ring;
        REQUIRE(ring.init(capacity));
        std::uint64_t pushed = 0;
        std::uint64_t popped = 0;
        std::uint32_t state = static_cast<std::uint32_t>(capacity);
        const std::size_t limit = ring.maxRecordSize();

        for (int step = 0; step < 20000; step++) {
            state = state * 1664525u + 1013904223u;

            // Push while there is room, then drain some, so that the ring fills and empties at all the positions.
            if ((state >> 28) < 9) {
                const std::size_t size = limit >= 8 ? 8 + ((state >> 8) % (limit - 7)) : limit;
                const Bytes record = recordOf(pushed, size);

                if (ring.push(record.data(), record.size()) == RingPush::OK) {
                    pushed++;
                }
            } else {
                std::size_t size = 0;
                const unsigned char *data = ring.peek(size);

                if (data != nullptr) {
                    REQUIRE(size >= 8);
                    const std::uint64_t number = numberOf(data);
                    REQUIRE(number == popped);
                    REQUIRE(matches(data, size, number, size));
                    ring.pop();
                    popped++;
                }
            }
        }

        // The rest.
        for (;;) {
            std::size_t size = 0;
            const unsigned char *data = ring.peek(size);

            if (data == nullptr) {
                break;
            }

            REQUIRE(numberOf(data) == popped);
            REQUIRE(matches(data, size, popped, size));
            ring.pop();
            popped++;
        }

        CHECK(popped == pushed);
        CHECK(pushed > 100);
        CHECK(ring.usedBytes() == 0);
    }
}

TEST_CASE("ring: a full ring refuses at once and takes a record again after a pop") {
    NetRing ring;
    REQUIRE(ring.init(512));
    const Bytes record = recordOf(0, 40);
    std::size_t count = 0;

    const auto start = std::chrono::steady_clock::now();

    while (ring.push(record.data(), record.size()) == RingPush::OK) {
        count++;
        REQUIRE(count < 1000);
    }

    // A refusal is an answer, not a wait: this takes microseconds, the limit only catches a block.
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    CHECK(count >= 8); // 512 bytes of records of 44
    CHECK(ring.isPastHalf());

    // Refused again, and the same, with nothing changed.
    const std::size_t used = ring.usedBytes();
    CHECK(ring.push(record.data(), record.size()) == RingPush::FULL);
    CHECK(ring.usedBytes() == used);

    // A pop frees 44 bytes, but a record of that size needs the gap at the end of the memory too, so it is refused;
    // a small one fits before the end.
    std::size_t size = 0;
    const unsigned char *data = ring.peek(size);
    REQUIRE(data != nullptr);
    ring.pop();
    CHECK(ring.push(record.data(), record.size()) == RingPush::FULL);
    const Bytes small = recordOf(1, 20);
    CHECK(ring.push(small.data(), small.size()) == RingPush::OK);

    // All of them are there, in order: count - 1 records as pushed, then the small one.
    std::size_t seen = 0;

    while (ring.peek(size) != nullptr) {
        CHECK(size == (seen + 1 == count ? small.size() : record.size()));
        ring.pop();
        seen++;
    }

    CHECK(seen == count);
}

TEST_CASE("ring: a record up to maxRecordSize fits an empty ring at every position, a larger one never") {
    static constexpr std::size_t CAPACITIES[] = {64, 128, 1000};

    for (const std::size_t capacity : CAPACITIES) {
        NetRing ring;
        REQUIRE(ring.init(capacity));
        const std::size_t limit = ring.maxRecordSize();
        REQUIRE(limit >= 8);

        // Move the position along the ring in steps of one small record, and at each place push the largest record.
        for (std::size_t step = 0; step < capacity / 4 + 2; step++) {
            const Bytes biggest = recordOf(step, limit);
            REQUIRE(ring.push(biggest.data(), biggest.size()) == RingPush::OK);

            std::size_t size = 0;
            const unsigned char *data = ring.peek(size);
            REQUIRE(data != nullptr);
            CHECK(matches(data, size, step, limit));
            ring.pop();

            const Bytes small = recordOf(step, 1);
            REQUIRE(ring.push(small.data(), small.size()) == RingPush::OK);
            REQUIRE(ring.peek(size) != nullptr);
            ring.pop();
        }

        const Bytes tooBig = recordOf(0, limit + 1);
        CHECK(ring.push(tooBig.data(), tooBig.size()) == RingPush::TOO_LARGE);
        const Bytes huge = recordOf(0, capacity + 100);
        CHECK(ring.push(huge.data(), huge.size()) == RingPush::TOO_LARGE);
        CHECK(ring.push(huge.data(), capacity) == RingPush::TOO_LARGE);
        CHECK(ring.usedBytes() == 0);
    }
}

TEST_CASE("ring: discard drops what the ring holds and counts the records") {
    NetRing ring;
    REQUIRE(ring.init(512));

    SUBCASE("an empty ring") {
        CHECK(ring.discard() == 0);
    }

    SUBCASE("records of the first lap") {
        for (std::uint64_t number = 0; number < 7; number++) {
            const Bytes record = recordOf(number, 20);
            REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);
        }

        std::size_t size = 0;
        REQUIRE(ring.peek(size) != nullptr);
        ring.pop();
        REQUIRE(ring.peek(size) != nullptr);
        ring.pop();
        CHECK(ring.discard() == 5);
        CHECK(ring.peek(size) == nullptr);
        CHECK(ring.usedBytes() == 0);
        CHECK(ring.discard() == 0);
    }

    SUBCASE("records across the end of the memory, with a gap") {
        // Records of 60 (framed 64) take eight to the full ring minus one; move the position so that the next record
        // does not fit before the end, then fill up.
        std::uint64_t number = 0;

        for (int i = 0; i < 5; i++) {
            const Bytes record = recordOf(number++, 60);
            REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);
        }

        std::size_t size = 0;

        for (int i = 0; i < 5; i++) {
            REQUIRE(ring.peek(size) != nullptr);
            ring.pop();
        }

        // The position is at 320 of 512; a record of 200 does not fit in the 192 that are left, and goes to the start.
        const Bytes big = recordOf(number++, 200);
        REQUIRE(ring.push(big.data(), big.size()) == RingPush::OK);
        const Bytes next = recordOf(number++, 100);
        REQUIRE(ring.push(next.data(), next.size()) == RingPush::OK);
        CHECK(ring.discard() == 2);
        CHECK(ring.peek(size) == nullptr);

        // The ring works after it, at the new position.
        for (std::uint64_t i = 0; i < 40; i++) {
            const Bytes record = recordOf(i, 30 + i);
            REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);
            const unsigned char *data = ring.peek(size);
            REQUIRE(data != nullptr);
            CHECK(matches(data, size, i, 30 + i));
            ring.pop();
        }
    }

    SUBCASE("a full ring takes records again") {
        const Bytes record = recordOf(1, 50);
        std::size_t count = 0;

        while (ring.push(record.data(), record.size()) == RingPush::OK) {
            count++;
        }

        CHECK(ring.discard() == count);
        CHECK(ring.usedBytes() == 0);
        CHECK_FALSE(ring.isPastHalf());
        CHECK(ring.push(record.data(), record.size()) == RingPush::OK);
    }
}

TEST_CASE("ring: the fill level tells when more than half is in use") {
    NetRing ring;
    REQUIRE(ring.init(1024));
    CHECK(ring.usedBytes() == 0);
    CHECK_FALSE(ring.isPastHalf());

    const Bytes record = recordOf(0, 28); // framed: 32 bytes
    std::size_t pushed = 0;

    for (; pushed < 16; pushed++) {
        REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);
        CHECK(ring.usedBytes() == (pushed + 1) * 32);
    }

    // 16 records of 32 bytes are exactly the half: not past it.
    CHECK_FALSE(ring.isPastHalf());
    REQUIRE(ring.push(record.data(), record.size()) == RingPush::OK);
    CHECK(ring.isPastHalf());

    std::size_t size = 0;
    REQUIRE(ring.peek(size) != nullptr);
    ring.pop();
    CHECK_FALSE(ring.isPastHalf());
}

TEST_CASE("ring: a producer and a consumer on two threads keep the order and the content") {
    // A million records of changing sizes through a ring that is full much of the time: the producer spins on a full
    // ring, the consumer on an empty one; every record is checked by number and by bytes.
    constexpr std::uint64_t TOTAL = 1000000;

    static constexpr std::size_t CAPACITIES[] = {std::size_t{1} << 10, std::size_t{1} << 16};

    for (const std::size_t capacity : CAPACITIES) {
        NetRing ring;
        REQUIRE(ring.init(capacity));
        const std::size_t limit = ring.maxRecordSize();
        std::atomic<bool> failed{false};
        std::atomic<std::uint64_t> received{0};
        std::atomic<std::uint64_t> refusals{0};

        std::thread consumer([&] {
            std::uint64_t expected = 0;

            while (expected < TOTAL && !failed.load()) {
                std::size_t size = 0;
                const unsigned char *data = ring.peek(size);

                if (data == nullptr) {
                    std::this_thread::yield();
                    continue;
                }

                if (size < 8 || numberOf(data) != expected || !matches(data, size, expected, sizeOf(expected, limit))) {
                    failed.store(true);
                    return;
                }

                ring.pop();
                expected++;
                received.store(expected);
            }
        });

        std::thread producer([&] {
            for (std::uint64_t number = 0; number < TOTAL && !failed.load(); number++) {
                const Bytes record = recordOf(number, sizeOf(number, limit));
                RingPush result = ring.push(record.data(), record.size());

                while (result == RingPush::FULL && !failed.load()) {
                    refusals.fetch_add(1);
                    std::this_thread::yield();
                    result = ring.push(record.data(), record.size());
                }

                if (result != RingPush::OK) {
                    failed.store(true);
                    return;
                }
            }
        });

        producer.join();
        consumer.join();
        CHECK_FALSE(failed.load());
        CHECK(received.load() == TOTAL);
        CHECK(ring.usedBytes() == 0);
        // The small ring was full at times, which is what the case is about.
        if (capacity < 4096) {
            CHECK(refusals.load() > 0);
        }
    }
}

TEST_CASE("ring: a discard by the consumer while the producer goes on loses no record that it does not count") {
    // The producer pushes numbered records; the consumer pops some, discards the rest now and then and counts what it
    // saw: popped plus discarded plus what is left at the end is what was pushed, and the popped ones are in order.
    constexpr std::uint64_t TOTAL = 200000;
    NetRing ring;
    REQUIRE(ring.init(1 << 12));
    std::atomic<std::uint64_t> pushed{0};
    std::atomic<bool> done{false};
    std::uint64_t popped = 0;
    std::uint64_t discarded = 0;
    std::uint64_t last = 0;
    bool ordered = true;
    bool first = true;

    std::thread producer([&] {
        for (std::uint64_t number = 0; number < TOTAL; number++) {
            const Bytes record = recordOf(number, sizeOf(number, ring.maxRecordSize()));

            while (ring.push(record.data(), record.size()) == RingPush::FULL) {
                std::this_thread::yield();
            }

            pushed.store(number + 1);
        }

        done.store(true);
    });

    std::uint64_t round = 0;

    for (;;) {
        const bool finished = done.load();
        std::size_t size = 0;
        const unsigned char *data = ring.peek(size);

        if (data == nullptr) {
            if (finished) {
                break;
            }

            std::this_thread::yield();
            continue;
        }

        const std::uint64_t number = numberOf(data);
        ordered = ordered && (first || number > last) && matches(data, size, number, sizeOf(number, ring.maxRecordSize()));
        last = number;
        first = false;
        ring.pop();
        popped++;

        if (++round % 5000 == 0) {
            discarded += ring.discard();
        }
    }

    producer.join();
    discarded += ring.discard();
    CHECK(ordered);
    CHECK(popped + discarded == TOTAL);
    CHECK(pushed.load() == TOTAL);
}

} // namespace dxfg::tape::test
