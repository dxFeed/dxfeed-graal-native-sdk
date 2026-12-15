// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#ifndef DXFG_TAPE_NET_ADDRESS_HPP
#define DXFG_TAPE_NET_ADDRESS_HPP

#include "error.hpp"
#include "qtp_subscription.hpp"

#include <cstddef>

/// The address of a writer: one part, or several in QD's syntax "(a)(b)...", where each part is a tape or a network
/// part. Like the rest of the writer, this code needs no C++ runtime library.
namespace dxfg::tape {

/// One part of an address: the text between its parentheses (or the whole address of one part), as a view into the
/// address.
struct AddressPart {
    const char *begin = nullptr;
    std::size_t size = 0;
    /// Where the part begins in the address, for the errors that name a position.
    std::size_t offset = 0;
};

/// What a part writes to.
enum class AddressPartKind {
    /// A tape: "tape:file[options]", or a file name with no "tape:" (the address of the tape writer of before).
    TAPE,
    /// A network part: "host:port[options]" connects to a peer, ":port[options]" listens for one.
    NETWORK,
};

/// Splits an address into its parts as QD's QDConfig.splitParenthesisSeparatedString does. The address is trimmed of
/// leading and trailing whitespace; one that does not start with '(' is a single part. Otherwise it is a list of
/// parenthesized parts with nothing but whitespace between them; a backslash escapes the next character, and the
/// parentheses inside a part nest. False with the error (DXFG_V4_TAPE_ERROR_INVALID_ARGUMENT and the position) for an
/// unbalanced parenthesis, a character outside the parentheses, an empty part or an empty address, and
/// DXFG_V4_TAPE_ERROR_OUT_OF_MEMORY when there is no memory for the list.
bool splitAddress(const char *address, RawArray<AddressPart> &parts, Error &error);

/// The kind of a part: TAPE when it starts with "tape:", NETWORK when it is "host:port" or ":port", optionally
/// followed by its options in brackets, where the port is 1 to 5 digits and the host has no '/', '\\' or space (an IPv6
/// host is in brackets, "[::1]:7400"); TAPE otherwise, so every tape address of before keeps its meaning. A file whose
/// name looks like "host:port" is written as a tape with "tape:" in front.
AddressPartKind kindOf(const AddressPart &part);

/// The part without its options: the bracket groups at its end ("host:port" of "host:port[bufferSize=8M]"), as a part
/// of the same view.
AddressPart withoutOptions(const AddressPart &part);

} // namespace dxfg::tape

#endif // DXFG_TAPE_NET_ADDRESS_HPP
