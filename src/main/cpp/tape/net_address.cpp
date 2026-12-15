// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#include "net_address.hpp"

#include "dxfg_v4_tape.h"

#include <cstring>

namespace dxfg::tape {

namespace {

constexpr char TAPE_PREFIX[] = "tape:";
constexpr char ESCAPE = '\\';
constexpr std::size_t MAX_PORT_DIGITS = 5;

bool isSpace(char c) {
    // QD trims and skips the characters up to ' ' (String.trim and the check c > ' ').
    return static_cast<unsigned char>(c) <= ' ';
}

bool addPart(RawArray<AddressPart> &parts, const char *address, std::size_t begin, std::size_t end, Error &error) {
    if (begin == end) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has an empty part \"()\" at %zu: %s", begin - 1,
                  address);
        return false;
    }

    AddressPart part;
    part.begin = address + begin;
    part.size = end - begin;
    part.offset = begin;

    if (!parts.push(part)) {
        error.set(DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY, "No memory for the parts of the address %s", address);
        return false;
    }

    return true;
}

} // namespace

bool splitAddress(const char *address, RawArray<AddressPart> &parts, Error &error) {
    parts.clear();
    std::size_t begin = 0;
    std::size_t end = std::strlen(address);

    while (begin < end && isSpace(address[begin])) {
        begin++;
    }

    while (end > begin && isSpace(address[end - 1])) {
        end--;
    }

    if (begin == end) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address is empty");
        return false;
    }

    if (address[begin] != '(') {
        return addPart(parts, address, begin, end, error);
    }

    std::size_t depth = 0;
    std::size_t partBegin = 0;

    for (std::size_t i = begin; i < end; i++) {
        const char c = address[i];

        if (c == '(') {
            if (depth++ == 0) {
                partBegin = i + 1;
            }
        } else if (c == ')') {
            if (depth == 0) {
                error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has ')' without '(' at %zu: %s", i,
                          address);
                return false;
            }

            if (--depth == 0 && !addPart(parts, address, partBegin, i, error)) {
                return false;
            }
        } else if (depth == 0 && !isSpace(c)) {
            error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT,
                      "The address has '%c' outside the parentheses of its parts at %zu: %s", c, i, address);
            return false;
        } else if (c == ESCAPE) {
            i++;
        }
    }

    if (depth != 0) {
        error.set(DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT, "The address has '(' without ')' at %zu: %s", partBegin - 1,
                  address);
        return false;
    }

    return true;
}

AddressPart withoutOptions(const AddressPart &part) {
    AddressPart result = part;

    // The bracket groups at the end, with brackets of their own inside, as the options of a tape (writer.cpp).
    while (result.size > 0 && result.begin[result.size - 1] == ']') {
        std::size_t open = result.size - 1;
        std::size_t depth = 1;

        while (open > 0 && depth > 0) {
            open--;

            if (result.begin[open] == ']') {
                depth++;
            } else if (result.begin[open] == '[') {
                depth--;
            }
        }

        if (depth != 0) {
            break;
        }

        result.size = open;
    }

    return result;
}

AddressPartKind kindOf(const AddressPart &part) {
    if (part.size >= sizeof(TAPE_PREFIX) - 1 && std::memcmp(part.begin, TAPE_PREFIX, sizeof(TAPE_PREFIX) - 1) == 0) {
        return AddressPartKind::TAPE;
    }

    const AddressPart address = withoutOptions(part);
    std::size_t digits = 0;

    while (digits < address.size && address.begin[address.size - 1 - digits] >= '0' &&
           address.begin[address.size - 1 - digits] <= '9') {
        digits++;
    }

    if (digits == 0 || digits > MAX_PORT_DIGITS || digits == address.size ||
        address.begin[address.size - 1 - digits] != ':') {
        return AddressPartKind::TAPE;
    }

    const std::size_t hostSize = address.size - 1 - digits;

    if (hostSize >= 2 && address.begin[0] == '[' && address.begin[hostSize - 1] == ']') {
        return AddressPartKind::NETWORK;
    }

    for (std::size_t i = 0; i < hostSize; i++) {
        const char c = address.begin[i];

        if (c == ':' || c == '/' || c == ESCAPE || c == '[' || c == ']' || isSpace(c)) {
            return AddressPartKind::TAPE;
        }
    }

    return AddressPartKind::NETWORK;
}

} // namespace dxfg::tape
