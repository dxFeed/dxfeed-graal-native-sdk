// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The address of a writer with several parts (net_address.hpp): QD's "(a)(b)" splitting, the errors with a position,
// and which part is a tape and which a network part.

#include <doctest.h>

#include "dxfg_v4_qtp_writer.h"
#include "net_address.hpp"

#include <string>
#include <vector>

namespace dxfg::tape::test {

namespace {

std::vector<std::string> split(const char *address, Error &error) {
    RawArray<AddressPart> parts;
    std::vector<std::string> result;

    if (!splitAddress(address, parts, error)) {
        return {"!"};
    }

    for (std::size_t i = 0; i < parts.size(); i++) {
        result.emplace_back(parts[i].begin, parts[i].size);
    }

    return result;
}

std::vector<std::string> split(const char *address) {
    Error error;
    return split(address, error);
}

std::string failure(const char *address) {
    Error error;
    const std::vector<std::string> parts = split(address, error);
    REQUIRE(parts == std::vector<std::string>{"!"});
    CHECK(error.code == DXFG_V4_QTP_ERROR_INVALID_ARGUMENT);
    return error.message;
}

AddressPartKind kind(const char *text) {
    AddressPart part;
    part.begin = text;
    part.size = std::char_traits<char>::length(text);
    return kindOf(part);
}

std::string bare(const char *text) {
    AddressPart part;
    part.begin = text;
    part.size = std::char_traits<char>::length(text);
    const AddressPart result = withoutOptions(part);
    return {result.begin, result.size};
}

} // namespace

TEST_CASE("net address: one part without parentheses is the whole address, trimmed") {
    CHECK(split("tape:a.qds") == std::vector<std::string>{"tape:a.qds"});
    CHECK(split("  a.qds[format=text]\t") == std::vector<std::string>{"a.qds[format=text]"});
    CHECK(split("host:7400") == std::vector<std::string>{"host:7400"});
    // A ')' or '(' later in a single part is the part's own text, as in QD.
    CHECK(split("a(1).qds") == std::vector<std::string>{"a(1).qds"});
}

TEST_CASE("net address: parts in parentheses, with whitespace between them and nested parentheses inside") {
    CHECK(split("(tape:a.qds)(host:7400)") == std::vector<std::string>{"tape:a.qds", "host:7400"});
    CHECK(split(" (tape:a.qds) \n (:7400[bufferSize=1M]) ") ==
          std::vector<std::string>{"tape:a.qds", ":7400[bufferSize=1M]"});
    CHECK(split("(tape:a(1).qds)") == std::vector<std::string>{"tape:a(1).qds"});
    CHECK(split("(tape:a\\).qds)") == std::vector<std::string>{"tape:a\\).qds"});

    std::string many;

    for (int i = 0; i < 40; i++) {
        many += "(:" + std::to_string(7000 + i) + ")";
    }

    CHECK(split(many.c_str()).size() == 40);
}

TEST_CASE("net address: an empty address, an empty part and unbalanced parentheses fail with the position") {
    CHECK(failure("") == "The address is empty");
    CHECK(failure("   ") == "The address is empty");
    CHECK(failure("(tape:a.qds)()") == "The address has an empty part \"()\" at 12: (tape:a.qds)()");
    CHECK(failure("(tape:a.qds)(host:7400") == "The address has '(' without ')' at 12: (tape:a.qds)(host:7400");
    CHECK(failure("(tape:a.qds))") == "The address has ')' without '(' at 12: (tape:a.qds))");
    CHECK(failure("(tape:a.qds)x(host:7400)") ==
          "The address has 'x' outside the parentheses of its parts at 12: (tape:a.qds)x(host:7400)");
}

TEST_CASE("net address: a tape part and a network part") {
    CHECK(kind("tape:a.qds") == AddressPartKind::TAPE);
    CHECK(kind("tape:host:7400") == AddressPartKind::TAPE);
    CHECK(kind("a.qds") == AddressPartKind::TAPE);
    CHECK(kind("a.qds[format=text]") == AddressPartKind::TAPE);
    CHECK(kind("C:\\data\\a.qds") == AddressPartKind::TAPE);
    CHECK(kind("/data/a:7400") == AddressPartKind::TAPE);
    CHECK(kind("dir\\a:7400") == AddressPartKind::TAPE);
    CHECK(kind("7400") == AddressPartKind::TAPE);
    CHECK(kind("host:") == AddressPartKind::TAPE);
    CHECK(kind("host:123456") == AddressPartKind::TAPE);
    CHECK(kind("a:b:7400") == AddressPartKind::TAPE);

    CHECK(kind("host:7400") == AddressPartKind::NETWORK);
    CHECK(kind("127.0.0.1:7400") == AddressPartKind::NETWORK);
    CHECK(kind(":7400") == AddressPartKind::NETWORK);
    CHECK(kind(":0") == AddressPartKind::NETWORK);
    CHECK(kind("host:7400[bufferSize=8M]") == AddressPartKind::NETWORK);
    CHECK(kind("[::1]:7400") == AddressPartKind::NETWORK);
    CHECK(kind("[::1]:7400[bufferSize=8M]") == AddressPartKind::NETWORK);
}

TEST_CASE("net address: the options are the bracket groups at the end of a part") {
    CHECK(bare("host:7400") == "host:7400");
    CHECK(bare("host:7400[bufferSize=8M]") == "host:7400");
    CHECK(bare("a.qds[format=text][compression=zip[level=1]]") == "a.qds");
    CHECK(bare("[::1]:7400[bufferSize=8M]") == "[::1]:7400");
    // An unbalanced group is left to the parser of the part, which names it.
    CHECK(bare("a.qds]") == "a.qds]");
}

} // namespace dxfg::tape::test
