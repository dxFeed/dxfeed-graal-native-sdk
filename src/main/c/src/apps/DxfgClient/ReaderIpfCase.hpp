// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "Common.hpp"

#include <dxfg_api.h>

#include "CommandLineParser.hpp"
#include "CommandsContext.hpp"
#include "CommandsRegistry.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace dxfg {
inline Command readerIpfCase{
    "ReaderIpfCase",
    {"ri"},
    "",
    "ri [<properties>] [<ipfFilePath>]",
    {"ri %defaultIpfFilePath%"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext &context) {
        puts("== ReaderIpf ==");

        std::size_t argIndex = 0;
        const auto address = dxfg::CommandLineParser::parseAddress(args, argIndex, context.getDefaultIpfFilePath());

        dxfg_instrument_profile_reader_t *reader{};
        dxfg_v4_InstrumentProfileReader_new(isolateThread, &reader);
        dxfg_instrument_profile_list *profiles{};
        dxfg_v4_InstrumentProfileReader_readFromFileAsHandles(isolateThread, reader, address.c_str(), &profiles);

        for (int i = 0; i < profiles->size; ++i) {
            const char *s{};
            dxfg_v4_InstrumentProfile_getSymbol(isolateThread, profiles->elements[i], &s);

            printf("  profile %s\n", s);

            dxfg_v4_String_release(isolateThread, s);
        }

        dxfg_v4_instrument_profile_list_release(isolateThread, profiles);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &reader->handler);
    }};
} // namespace dxfg
