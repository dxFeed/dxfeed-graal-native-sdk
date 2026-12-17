// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The conflation table of a network part under pressure (net_conflation.hpp): the latest value of each key, the order
// of the first puts (a larger value moves its entry to the end), the memory that replaced values leave, and the reuse
// after clear() and swap().

#include <doctest.h>

#include "net_conflation.hpp"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dxfg::tape::test {

namespace {

std::string textOf(const unsigned char *data, std::size_t size) {
    return std::string(reinterpret_cast<const char *>(data), size);
}

NetConflation::Put putText(NetConflation &table, std::int32_t record, std::int32_t cipher, const std::string &symbol,
                           const std::string &value) {
    return table.put(record, cipher, reinterpret_cast<const unsigned char *>(symbol.data()), symbol.size(),
                     reinterpret_cast<const unsigned char *>(value.data()), value.size());
}

// The entries in the order of next(): (record, cipher, symbol) and the value.
struct Item {
    std::int32_t record;
    std::int32_t cipher;
    std::string symbol;
    std::string value;

    bool operator==(const Item &other) const {
        return record == other.record && cipher == other.cipher && symbol == other.symbol && value == other.value;
    }
};

std::vector<Item> itemsOf(const NetConflation &table) {
    std::vector<Item> items;
    std::size_t cursor = 0;
    NetConflation::Entry entry;

    while (table.next(cursor, entry)) {
        items.push_back(Item{entry.record, entry.cipher, textOf(entry.symbol, entry.symbolSize),
                             textOf(entry.value, entry.valueSize)});
    }

    return items;
}

} // namespace

TEST_CASE("conflation: a newer value of a key replaces the older one; the keys are the record and the symbol") {
    NetConflation table;
    CHECK(table.empty());
    CHECK(putText(table, 1, 100, "", "a1") == NetConflation::Put::ADDED);
    // Another record with the same cipher, and string symbols of the same record.
    CHECK(putText(table, 2, 100, "", "b1") == NetConflation::Put::ADDED);
    CHECK(putText(table, 1, 0, "IBM", "c1") == NetConflation::Put::ADDED);
    CHECK(putText(table, 1, 0, "IBM.X", "d1") == NetConflation::Put::ADDED);
    // An empty string symbol is a key of its own.
    CHECK(putText(table, 1, 0, "", "e1") == NetConflation::Put::ADDED);
    CHECK(table.size() == 5);

    CHECK(putText(table, 1, 100, "", "a2") == NetConflation::Put::REPLACED);
    CHECK(putText(table, 1, 0, "IBM", "c2") == NetConflation::Put::REPLACED);
    // The symbol bytes do not count when the cipher is not 0.
    CHECK(putText(table, 2, 100, "ignored", "b2") == NetConflation::Put::REPLACED);
    CHECK(table.size() == 5);

    const std::vector<Item> expected{{1, 100, "", "a2"},
                                     {2, 100, "", "b2"},
                                     {1, 0, "IBM", "c2"},
                                     {1, 0, "IBM.X", "d1"},
                                     {1, 0, "", "e1"}};
    CHECK(itemsOf(table) == expected);
}

TEST_CASE("conflation: values of any size; a larger value moves its entry to the end, one that fits does not") {
    NetConflation table;
    const std::string large(1000, 'x');
    CHECK(putText(table, 1, 7, "", "small") == NetConflation::Put::ADDED);
    CHECK(putText(table, 1, 0, "K", "kk") == NetConflation::Put::ADDED);
    // A larger value than the room of the entry: the entry moves to the end of the block.
    CHECK(putText(table, 1, 7, "", large) == NetConflation::Put::REPLACED);
    // A smaller one takes the room in place, and an empty one too.
    CHECK(putText(table, 1, 0, "K", "v") == NetConflation::Put::REPLACED);
    CHECK(putText(table, 1, 0, "K", "") == NetConflation::Put::REPLACED);
    const std::vector<Item> items = itemsOf(table);
    REQUIRE(items.size() == 2);
    // The moved entry comes after the one that stayed.
    CHECK(items[0] == Item{1, 0, "K", ""});
    CHECK(items[1] == Item{1, 7, "", large});
}

TEST_CASE("conflation: many keys and growing values against a model, then clear() and swap() reuse the memory") {
    NetConflation table;
    std::map<std::pair<int, std::string>, std::string> model;
    std::uint64_t random = 12345;
    const auto next = [&random]() {
        random = random * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<std::uint32_t>(random >> 33);
    };

    for (int i = 0; i < 50000; i++) {
        const int key = static_cast<int>(next() % 3000);
        const std::string symbol = key % 2 == 0 ? "S" + std::to_string(key) : "";
        const std::int32_t cipher = key % 2 == 0 ? 0 : 1000 + key;
        // Values that grow now and then, so that entries move and the block is compacted.
        const std::size_t size = next() % (i < 25000 ? 40 : 400);
        const std::string value(size, static_cast<char>('a' + i % 26));
        const bool known = model.count({key, symbol}) != 0;
        const NetConflation::Put put = putText(table, key % 5, cipher, symbol, value);
        REQUIRE(put == (known ? NetConflation::Put::REPLACED : NetConflation::Put::ADDED));
        model[{key, symbol}] = value;
    }

    CHECK(table.size() == model.size());
    std::size_t count = 0;

    for (const Item &item : itemsOf(table)) {
        const int key = item.cipher != 0 ? item.cipher - 1000 : std::stoi(item.symbol.substr(1));
        const auto found = model.find({key, item.symbol});
        REQUIRE(found != model.end());
        CHECK(found->second == item.value);
        CHECK(item.record == key % 5);
        count++;
    }

    CHECK(count == model.size());
    // The replaced values do not keep the block larger than twice the live entries (each at most its head, a symbol of
    // up to 16 bytes and the room of a value of 400 bytes with an eighth more) plus the slots and the least compaction.
    const std::size_t live = model.size() * (64 + 16 + 456);
    CHECK(table.memoryBytes() < 2 * live + (std::size_t{512} << 10));

    // swap() hands the entries over; clear() empties a table and keeps it usable.
    NetConflation other;
    other.swap(table);
    CHECK(table.empty());
    CHECK(other.size() == model.size());
    other.clear();
    CHECK(other.empty());
    CHECK(itemsOf(other).empty());
    CHECK(putText(other, 1, 0, "S2", "again") == NetConflation::Put::ADDED);
    CHECK(putText(other, 1, 0, "S2", "again2") == NetConflation::Put::REPLACED);
    CHECK(itemsOf(other) == std::vector<Item>{{1, 0, "S2", "again2"}});
    CHECK(putText(table, 3, 9, "", "fresh") == NetConflation::Put::ADDED);
    CHECK(table.size() == 1);
    other.release();
    CHECK(other.empty());
    CHECK(putText(other, 1, 0, "S2", "after release") == NetConflation::Put::ADDED);
}

} // namespace dxfg::tape::test
