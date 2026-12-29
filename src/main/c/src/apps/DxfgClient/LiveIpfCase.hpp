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

inline void instrumentProfileUpdateListenerCallback(graal_isolatethread_t *thread, dxfg_iterable_ip_t *profiles,
                                                    void * /* user_data */) {
    int32_t hasNext = 0;

    while (dxfg_v4_Iterable_InstrumentProfile_hasNext(thread, profiles, &hasNext) == DXFG_EXECUTE_SUCCESSFULLY &&
           hasNext == 1) {
        dxfg_instrument_profile_t *profile{};
        dxfg_v4_Iterable_InstrumentProfile_nextHandle(thread, profiles, &profile);

        if (!profile) {
            getException(thread);
        }

        const char *s{};
        dxfg_v4_InstrumentProfile_getSymbol(thread, profile, &s);

        printf("  Profile %s\n", s);

        dxfg_v4_String_release(thread, s);
        dxfg_v4_InstrumentProfile_release(thread, profile);
    }
}

inline void instrumentProfileUpdateListenerCallback2(graal_isolatethread_t *thread, dxfg_iterable_ip_t *profiles,
                                                    void * /* user_data */) {
    int32_t hasNext = 0;

    while (dxfg_v4_Iterable_InstrumentProfile_hasNext(thread, profiles, &hasNext) == DXFG_EXECUTE_SUCCESSFULLY &&
           hasNext == 1) {
        dxfg_instrument_profile2_t* profile{};
        auto result = dxfg_v4_Iterable_InstrumentProfile_next(thread, profiles, &profile);

        if (result != DXFG_EXECUTE_SUCCESSFULLY) {
            getException(thread);
        }

        printf("  Profile %s\n", profile->symbol);

        dxfg_v4_instrument_profile_data_release(thread, profile);
    }
}

inline void ipfPropertyChangeListenerCallback(graal_isolatethread_t * /* thread */,
                                              dxfg_ipf_connection_state_t old_state,
                                              dxfg_ipf_connection_state_t new_state, void * /* user_data */) {
    printf("  IPF stateChangeListener %d -> %d\n", old_state, new_state);
}

inline Command liveIpfCase{
    "LiveIpfCase",
    {"li"},
    "",
    "li [<properties>] [<address>]",
    {"li %defaultIpfAddress%", "li -DLiveIpfCase.variant=2 %defaultIpfAddress%"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext &context) {
        puts("== LiveIpf ==");

        std::size_t argIndex = 0;
        auto address = dxfg::CommandLineParser::parseAddress(args, argIndex, context.getDefaultIpfAddress());

        dxfg_ipf_collector_t *collector{};
        dxfg_v4_InstrumentProfileCollector_new(isolateThread, &collector);
        dxfg_ipf_connection_t *connection{};
        dxfg_v4_InstrumentProfileConnection_createConnection(isolateThread, address.c_str(), collector, &connection);

        auto printState = [&] {
            dxfg_ipf_connection_state_t state{};
            dxfg_v4_InstrumentProfileConnection_getState(isolateThread, connection, &state);
            printf("  InstrumentProfileCollector state %d\n", state);
        };

        printState();

        dxfg_ipf_update_listener_t *listener{};

        auto systemProperties = context.getSystemProperties();

        if (systemProperties.count("LiveIpfCase.variant") > 0 && systemProperties.at("LiveIpfCase.variant") == "2") {
            dxfg_v4_InstrumentProfileUpdateListener_new(isolateThread, &instrumentProfileUpdateListenerCallback2,
                                                        nullptr, &listener);

        } else {
            dxfg_v4_InstrumentProfileUpdateListener_new(isolateThread, &instrumentProfileUpdateListenerCallback,
                                                        nullptr, &listener);
        }

        dxfg_v4_Object_finalize(isolateThread, reinterpret_cast<dxfg_java_object_handler *>(listener), &finalize,
                                nullptr);
        dxfg_v4_InstrumentProfileCollector_addUpdateListener(isolateThread, collector, listener);

        dxfg_ipf_connection_state_change_listener_t *listenerState{};
        dxfg_v4_IpfPropertyChangeListener_new(isolateThread, &ipfPropertyChangeListenerCallback, nullptr,
                                              &listenerState);

        dxfg_v4_Object_finalize(isolateThread, reinterpret_cast<dxfg_java_object_handler *>(listenerState), &finalize,
                                nullptr);
        dxfg_v4_InstrumentProfileConnection_addStateChangeListener(isolateThread, connection, listenerState);
        dxfg_v4_InstrumentProfileConnection_start(isolateThread, connection);
        printState();
        int32_t completed = 0;
        dxfg_v4_InstrumentProfileConnection_waitUntilCompleted(isolateThread, connection, 30000, &completed);
        printState();
        dxfg_v4_InstrumentProfileConnection_close(isolateThread, connection);
        printState();
        dxfg_v4_JavaObjectHandler_release(isolateThread, &collector->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &connection->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &listener->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &listenerState->handler);
    }};
} // namespace dxfg