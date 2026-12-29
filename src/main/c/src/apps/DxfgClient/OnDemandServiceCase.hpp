// Copyright (c) 2025 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "Common.hpp"

#include <dxfg_api.h>

#include "CommandLineParser.hpp"
#include "CommandsContext.hpp"
#include "CommandsRegistry.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace dxfg {
inline Command onDemandServiceCase{
    "OnDemandServiceCase",
    {"ods"},
    "",
    "ods [<properties>] [<onDemandAddress>] [<user> <password>]",
    {"ods %defaultOnDemandAddress%", "ods %defaultOnDemandAddress% %defaultUser% %defaultPassword%"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext &context) {
        using namespace std::chrono_literals;

        puts("== OnDemandService::BEGIN ==");

        std::size_t argIndex = 0;
        auto address = dxfg::CommandLineParser::parseAddress(args, argIndex, context.getDefaultOnDemandAddress());

        dxfg_on_demand_service_t *service{};
        dxfg_v4_OnDemandService_getInstance(isolateThread, &service);
        dxfg_endpoint_t *endpoint{};
        dxfg_v4_OnDemandService_getEndpoint(isolateThread, service, &endpoint);

        auto user = context.getDefaultUser();
        auto password = context.getDefaultPassword();

        if (args.size() == 3) {
            user = CommandLineParser::parseString(args, argIndex, context.getDefaultUser());
            password = CommandLineParser::parseString(args, argIndex, context.getDefaultPassword());
        }

        dxfg_v4_DXEndpoint_user(isolateThread, endpoint, user.c_str());
        dxfg_v4_DXEndpoint_password(isolateThread, endpoint, password.c_str());

        dxfg_v4_DXEndpoint_connect(isolateThread, endpoint, address.c_str());
        dxfg_feed_t *feed{};
        dxfg_v4_DXEndpoint_getFeed(isolateThread, endpoint, &feed);
        dxfg_subscription_t *subscriptionQuote{};
        dxfg_v4_DXFeed_createSubscription(isolateThread, feed, DXFG_EVENT_QUOTE, &subscriptionQuote);
        dxfg_feed_event_listener_t *listener{};
        dxfg_v4_DXFeedEventListener_new(isolateThread, &printEvents, nullptr, &listener);
        dxfg_v4_DXFeedSubscription_addEventListener(isolateThread, subscriptionQuote, listener);
        dxfg_string_symbol_t symbolAAPL;
        symbolAAPL.supper.type = STRING;
        symbolAAPL.symbol = "AAPL";
        dxfg_v4_DXFeedSubscription_setSymbol(isolateThread, subscriptionQuote, &symbolAAPL.supper);
        // 1273171668000 - 2010-05-06 14:47:48.000 EST
        dxfg_v4_OnDemandService_replay(isolateThread, service, 1273171668000);

        std::this_thread::sleep_for(2s);

        dxfg_v4_DXEndpoint_closeAndAwaitTermination(isolateThread, endpoint);
        dxfg_v4_DXFeedSubscription_close(isolateThread, subscriptionQuote);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &subscriptionQuote->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &listener->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &feed->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &endpoint->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &service->handler);
        puts("== OnDemandService::END ==");
    }};
} // namespace dxfg