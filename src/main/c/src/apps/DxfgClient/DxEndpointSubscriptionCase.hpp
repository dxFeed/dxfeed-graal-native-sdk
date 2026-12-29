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
inline Command dxEndpointSubscriptionCase{
    "DxEndpointSubscriptionCase",
    {"es"},
    "",
    "es [<properties>] [<address>]",
    {"es %defaultAddress%"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext &context) {
        using namespace std::chrono_literals;

        puts("== DxEndpointSubscription ==");

        std::size_t argIndex = 0;
        auto address = dxfg::CommandLineParser::parseAddress(args, argIndex, context.getDefaultAddress());

        dxfg_endpoint_t *endpoint{};
        dxfg_v4_DXEndpoint_create(isolateThread, &endpoint);

        dxfg_v4_DXEndpoint_connect(isolateThread, endpoint, address.c_str());

        dxfg_feed_t *feed{};
        dxfg_v4_DXEndpoint_getFeed(isolateThread, endpoint, &feed);
        dxfg_subscription_t *subscriptionQuote{};
        dxfg_v4_DXFeed_createSubscription(isolateThread, feed, DXFG_EVENT_QUOTE, &subscriptionQuote);
        dxfg_feed_event_listener_t *listener{};
        dxfg_v4_DXFeedEventListener_new(isolateThread, &printEvents, nullptr, &listener);

        dxfg_v4_Object_finalize(isolateThread, reinterpret_cast<dxfg_java_object_handler *>(listener), finalize,
                                nullptr);
        dxfg_v4_DXFeedSubscription_addEventListener(isolateThread, subscriptionQuote, listener);

        dxfg_string_symbol_t symbolAAPL;
        symbolAAPL.supper.type = STRING;
        symbolAAPL.symbol = "AAPL";

        dxfg_v4_DXFeedSubscription_setSymbol(isolateThread, subscriptionQuote, &symbolAAPL.supper);

        int32_t containsQuote = 0;
        dxfg_v4_DXFeedSubscription_containsEventType(isolateThread, subscriptionQuote, DXFG_EVENT_QUOTE,
                                                     &containsQuote);

        printf("  contains Quote: %d\n", containsQuote);

        int32_t containsCandle = 0;
        dxfg_v4_DXFeedSubscription_containsEventType(isolateThread, subscriptionQuote, DXFG_EVENT_CANDLE,
                                                     &containsCandle);

        printf("  contains Candle: %d\n", containsCandle);

        std::this_thread::sleep_for(2s);

        dxfg_v4_DXFeedSubscription_close(isolateThread, subscriptionQuote);
        dxfg_v4_DXEndpoint_close(isolateThread, endpoint);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &subscriptionQuote->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &listener->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &feed->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &endpoint->handler);
    }};
} // namespace dxfg
