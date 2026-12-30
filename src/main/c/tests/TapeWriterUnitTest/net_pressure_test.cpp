// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The pressure of a network part (net_part.hpp) against the fake peer of net_peer.hpp: a peer that reads nothing for a
// while lets the socket and then the ring fill up; the part conflates the Quotes per key and drops the records that are
// not conflatable. Every wait is a wait until a condition with a deadline.

#include <doctest.h>

#include "net_peer.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace dxfg::tape::test {

using namespace peer;

namespace {

std::int32_t recordIndex(const char *name) {
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        if (std::strcmp(scheme::RECORDS[i].name, name) == 0) {
            return i;
        }
    }

    FAIL("No record " << name);
    return -1;
}

// The symbols of the filler Quotes, which keep the sender busy: 4000 keys of letters only, so that each is a cipher.
std::string filler(int k) {
    const int key = k % 4000;
    std::string symbol = "F";

    for (int value = key, i = 0; i < 3; i++, value /= 26) {
        symbol += static_cast<char>('A' + value % 26);
    }

    return symbol;
}

// A part that connects to the fake peer, which subscribes to every Quote.
struct PressureRig {
    HubRig rig;
    // The records that the part had sent when the peer forgot what it had received.
    std::uint64_t sentBase = 0;

    explicit PressureRig(std::size_t bufferSize, const scheme::Record *records = scheme::RECORDS,
                         const NetPartTiming &timing = fastTiming())
        : rig(configOf(bufferSize, records), true, timing) {
        REQUIRE(rig.accept());
        rig.greet();
        subscribeToEverything(rig.wire);
        // The subscription is applied once a record comes through.
        REQUIRE(rig.wire.waitFor([&] {
            rig.push("MARK", 0);
            rig.part.endBatch();
            return !rig.wire.received.empty();
        }));
        drain();
        forget();
    }

    static NetPartConfig configOf(std::size_t bufferSize, const scheme::Record *records) {
        NetPartConfig config;
        config.bufferSize = bufferSize;
        config.records = records;
        return config;
    }

    NetPartCounters counters() const {
        return rig.part.counters();
    }

    // What grows while the part is under pressure: the records it conflated, holds in its table or dropped for it.
    std::uint64_t pressure() const {
        const NetPartCounters counters = rig.part.counters();
        return counters.conflated + counters.conflationTableSize + counters.droppedPressure;
    }

    // The peer reads nothing meanwhile: pushes filler Quotes, and after every `every` of them the next value of `key`
    // when a sequence is given, until the part is under pressure.
    void fillUntilPressure(int &k, const std::string &key = std::string(), int *sequence = nullptr, int every = 64) {
        const std::uint64_t start = pressure();
        const std::int64_t giveUp = nowMillis() + 30000;

        while (pressure() == start) {
            REQUIRE(nowMillis() < giveUp);

            for (int i = 0; i < 256; i++) {
                rig.push(filler(k++), 0);

                if (sequence != nullptr && k % every == 0) {
                    rig.push(key, ++*sequence);
                }
            }

            rig.part.endBatch();
        }
    }

    // For a peer that has read little so far (its receive window has not grown) and reads nothing meanwhile: pushes more
    // keys than the socket buffers of both ends hold, so that the table cannot leave. The pressure alone does not tell
    // that: the ring also fills while the sender waits for a processor, and then the sender may still send all of it.
    void fillTheSocket() {
        for (int i = 0; i < 300000; i++) {
            std::string symbol = "G";

            for (int value = i, j = 0; j < 4; j++, value /= 26) {
                symbol += static_cast<char>('A' + value % 26);
            }

            rig.push(symbol, 0);

            if (i % 256 == 255) {
                rig.part.endBatch();
            }
        }

        rig.part.endBatch();
    }

    // The peer reads until the part has counted every record pushed through the rig (nothing is left in its ring or
    // table) and has every record that the part sent.
    void drain() {
        REQUIRE(rig.wire.waitFor([&] { return countedRecords(counters()) == rig.pushed; }, 60000));
        REQUIRE(rig.wire.waitFor([&] { return rig.wire.received.size() == counters().sent - sentBase; }, 60000));
    }

    void forget() {
        sentBase = counters().sent;
        rig.wire.received.clear();
    }

    // Whether the values of the key that the peer received only grow; the last of them.
    bool ordered(const std::string &key, int &last) const {
        last = -1;
        bool ordered = true;

        for (const Received &item : rig.wire.received) {
            if (item.symbol == key) {
                ordered = ordered && item.sequence > last;
                last = item.sequence;
            }
        }

        return ordered;
    }
};

} // namespace

TEST_CASE("pressure: the values of a key reach the peer oldest first, before and after the ring fills, and the latest "
          "one arrives") {
    // A ring that holds more records than a round of the sender takes, so that the table must wait for the older
    // values of its keys that the ring still holds when the pressure starts.
    PressureRig rig(std::size_t{1} << 20);
    int sequence = 0;
    int k = 0;

    for (int round = 0; round < 3; round++) {
        INFO("round " << round);
        rig.fillUntilPressure(k, "AAPL", &sequence);

        // Under pressure: the values of the key among the filler, which the table conflates.
        for (int i = 0; i < 2000; i++) {
            rig.rig.push("AAPL", ++sequence);
            rig.rig.push(filler(k++), 0);
        }

        rig.rig.part.endBatch();
        CHECK(rig.counters().conflationTableSize > 0);
        rig.drain();
        CHECK(rig.counters().conflationTableSize == 0);
    }

    int last = -1;
    CHECK(rig.ordered("AAPL", last));
    CHECK(last == sequence);
    const NetPartCounters counters = rig.counters();
    CHECK(counters.conflated > 0);
    CHECK(counters.droppedPressure == 0);
    CHECK(counters.droppedNoConnection == 0);
    CHECK(countedRecords(counters) == rig.rig.pushed);
}

TEST_CASE("pressure: it ends once the table is sent and the ring is at most half full; then the records go out in the "
          "order of the calls") {
    PressureRig rig(std::size_t{64} << 10);
    int k = 0;
    rig.fillUntilPressure(k);
    rig.fillTheSocket();
    CHECK(rig.rig.part.underPressure());
    // The table size counter rises under pressure and returns to 0 once the table is sent.
    CHECK(rig.counters().conflationTableSize > 0);
    rig.drain();
    CHECK(rig.counters().conflationTableSize == 0);
    REQUIRE(waitUntil([&] { return !rig.rig.part.underPressure(); }));

    rig.forget();

    for (int i = 0; i < 500; i++) {
        rig.rig.push(filler(i), i);
    }

    rig.rig.part.endBatch();
    rig.drain();
    REQUIRE(rig.rig.wire.received.size() == 500);
    bool inOrder = true;

    for (int i = 0; i < 500; i++) {
        inOrder = inOrder && rig.rig.wire.received[static_cast<std::size_t>(i)].sequence == i &&
                  rig.rig.wire.received[static_cast<std::size_t>(i)].symbol == filler(i);
    }

    CHECK(inOrder);
    CHECK_FALSE(rig.rig.part.underPressure());
}

TEST_CASE("pressure: records that are not conflatable, as records built at run time, are dropped and never conflated") {
    PressureRig rig(std::size_t{64} << 10, dropOnlyRecords());
    int sequence = 0;
    int k = 0;
    rig.fillUntilPressure(k, "AAPL", &sequence, 16);

    for (int i = 0; i < 2000; i++) {
        rig.rig.push("AAPL", ++sequence);
        rig.rig.push(filler(k++), 0);
    }

    rig.rig.part.endBatch();
    rig.drain();
    // A drop never reorders what is left.
    int last = -1;
    CHECK(rig.ordered("AAPL", last));
    const NetPartCounters counters = rig.counters();
    CHECK(counters.droppedPressure > 0);
    CHECK(counters.conflated == 0);
    CHECK(counters.conflationTableSize == 0);
    CHECK(countedRecords(counters) == rig.rig.pushed);
}

TEST_CASE("pressure: a ring that records which are not conflatable keep busy does not hold the table back") {
    PressureRig rig(std::size_t{64} << 10);
    const std::int32_t timeAndSale = recordIndex("TimeAndSale");
    REQUIRE_FALSE(scheme::RECORDS[timeAndSale].conflatable);
    // TimeAndSale records, which the peer did not subscribe to: the sender takes them from the ring and filters them.
    Bytes fields(16, 0);
    EncodedRecord stream;
    stream.record = timeAndSale;
    stream.cipher = encoding::pentaCipher("AAPL", 4);
    stream.fields = fields.data();
    stream.fieldsSize = fields.size();
    int k = 0;
    rig.fillUntilPressure(k);

    // Another thread is the caller from here on: a flood of TimeAndSale, and for half a second the values of a key.
    QuoteSource key("KEY", 0);
    const std::size_t fieldCount = key.fields.size();
    std::atomic<bool> stop{false};
    std::atomic<bool> keyDone{false};
    std::atomic<int> lastKey{0};
    std::uint64_t pushedByCaller = 0;
    std::thread caller([&] {
        const std::int64_t start = nowMillis();
        int sequence = 0;

        while (!stop.load()) {
            for (int i = 0; i < 64; i++) {
                rig.rig.part.push(stream);
            }

            pushedByCaller += 64;

            if (!keyDone.load()) {
                sequence++;

                for (std::size_t i = 0; i < static_cast<std::size_t>(SEQUENCE_FIELDS); i++) {
                    key.fields[fieldCount - 1 - i] = static_cast<unsigned char>((sequence >> (6 * i)) & 0x3F);
                }

                rig.rig.part.push(key.record);
                pushedByCaller++;
                lastKey.store(sequence);
                keyDone.store(nowMillis() - start >= 500 || sequence == MAX_SEQUENCE);
            }

            rig.rig.part.endBatch();
        }
    });

    // The peer reads while the flood goes on: the latest value of the key arrives in time.
    const bool arrived = rig.rig.wire.waitFor(
        [&] {
            if (!keyDone.load()) {
                return false;
            }

            for (auto item = rig.rig.wire.received.rbegin(); item != rig.rig.wire.received.rend(); ++item) {
                if (item->symbol == "KEY") {
                    return item->sequence == lastKey.load();
                }
            }

            return false;
        },
        10000);
    stop.store(true);
    caller.join();
    CHECK(arrived);
    rig.rig.pushed += pushedByCaller;
    rig.drain();
    int last = -1;
    CHECK(rig.ordered("KEY", last));
    CHECK(last == lastKey.load());
    CHECK(countedRecords(rig.counters()) == rig.rig.pushed);
}

TEST_CASE("pressure: a part closed under pressure counts the keys of its table as dropped for no connection") {
    NetPartTiming timing = fastTiming();
    timing.lingerMillis = 0;
    PressureRig rig(std::size_t{64} << 10, scheme::RECORDS, timing);
    int k = 0;
    rig.fillUntilPressure(k);

    rig.fillTheSocket();
    REQUIRE(rig.counters().conflationTableSize > 0);
    const std::uint64_t droppedBefore = rig.counters().droppedNoConnection;

    // No linger: the part ends the connection with the table full, and the sender may be stuck in the middle of a
    // table that it took.
    rig.rig.part.close();

    const NetPartCounters counters = rig.counters();
    CHECK(counters.conflationTableSize == 0);
    CHECK(counters.droppedNoConnection > droppedBefore);
    CHECK(countedRecords(counters) == rig.rig.pushed);
    CHECK_FALSE(rig.rig.part.underPressure());
}

TEST_CASE("pressure: a peer that goes away under pressure leaves no table and no pressure for the next connection") {
    PressureRig rig(std::size_t{64} << 10);
    int k = 0;
    rig.fillUntilPressure(k);
    rig.fillTheSocket();
    REQUIRE(rig.counters().conflationTableSize > 0);
    const std::uint64_t droppedBefore = rig.counters().droppedNoConnection;

    // The hub goes down while the part is under pressure.
    rig.rig.wire.reset();
    REQUIRE(waitUntil([&] { return rig.rig.part.state() != NetPartState::STREAMING; }));
    // The sender ends the pressure last: the state and the counters can be final a moment before that.
    REQUIRE(waitUntil([&] {
        const NetPartCounters counters = rig.counters();
        return counters.conflationTableSize == 0 && countedRecords(counters) == rig.rig.pushed &&
               !rig.rig.part.underPressure();
    }));
    CHECK(rig.counters().droppedNoConnection > droppedBefore);
    // What the part sent to the peer that went away.
    rig.sentBase = rig.counters().sent;

    // The hub comes back: the new connection streams, with no pressure left over.
    REQUIRE(rig.rig.accept());
    rig.rig.greet();
    subscribeToEverything(rig.rig.wire);
    REQUIRE(rig.rig.wire.waitFor([&] {
        rig.rig.push("MARK", 0);
        rig.rig.part.endBatch();
        return !rig.rig.wire.received.empty();
    }));
    rig.drain();
    CHECK_FALSE(rig.rig.part.underPressure());
    CHECK(rig.counters().conflationTableSize == 0);
    CHECK(countedRecords(rig.counters()) == rig.rig.pushed);
}

TEST_CASE("pressure: the generated scheme conflates the ticker records without a time and drops the others") {
    for (const char *name : {"Quote", "Trade", "Summary", "Profile", "Quote&A"}) {
        INFO(name);
        CHECK(scheme::RECORDS[recordIndex(name)].conflatable);
    }

    for (const char *name : {"TimeAndSale", "Order", "Candle"}) {
        INFO(name);
        CHECK_FALSE(scheme::RECORDS[recordIndex(name)].conflatable);
    }

    // A record with a time is never conflatable: its symbol is not the whole key.
    for (std::int32_t i = 0; i < scheme::RECORD_COUNT; i++) {
        INFO(scheme::RECORDS[i].name);
        CHECK_FALSE((scheme::RECORDS[i].conflatable && scheme::RECORDS[i].hasTime));
    }
}

} // namespace dxfg::tape::test
