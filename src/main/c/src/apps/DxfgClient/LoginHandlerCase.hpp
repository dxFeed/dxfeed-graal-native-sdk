// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "Common.hpp"

#include <dxfg_api.h>

#include "CommandLineParser.hpp"
#include "CommandsContext.hpp"
#include "CommandsRegistry.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dxfg {
namespace login_handler {

// Stands for the application's token service (an HTTP request to an identity provider): it takes time, so it runs on
// a thread of the application, never in the function of the login handler. The sample always gets the same token; a
// real service gives a new one when the old one expires.
struct TokenService {
    std::string token; // the string of the scheme and the value, e.g. `Bearer <token>` (dxfg_v4_AuthToken_valueOf())

    std::string fetch() const {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));

        return token;
    }
};

// The user data of the handler: it must stay valid until the handler is released.
struct LoginContext {
    TokenService service;
    std::mutex mutex;
    std::string lastToken;            // the last token given to the handler; under the mutex
    std::vector<std::thread> workers; // joined after the handler is released; under the mutex

    // A new token from the service, or an empty string when the service gives the token the handler already has: the
    // function is called again with the same token when the server rejected it, and sending a rejected token again
    // would only call the function again.
    std::string fetchNewToken() {
        auto token = service.fetch();
        std::lock_guard<std::mutex> lock(mutex);

        if (token == lastToken) {
            return {};
        }

        lastToken = token;

        return token;
    }
};

// Fetches a token on its own thread and answers the request; the thread attaches itself to the isolate to call the SDK.
inline void answerLater(graal_isolate_t *isolate, LoginContext *context, dxfg_v4_login_request_t *request) {
    graal_isolatethread_t *thread = nullptr;

    if (graal_attach_thread(isolate, &thread) != 0) {
        return; // the request stays unanswered, and the handler fails it when it is released
    }

    const auto value = context->fetchNewToken();
    dxfg_v4_auth_token_t *token = nullptr;

    if (!value.empty() && dxfg_v4_AuthToken_valueOf(thread, value.c_str(), &token) == DXFG_EXECUTE_SUCCESSFULLY) {
        // The token is also the current token of the handler now, sent with the next connections.
        dxfg_v4_LoginRequest_complete(thread, request, token);
        dxfg_v4_JavaObjectHandler_release(thread, &token->handler);
    } else {
        if (!value.empty()) {
            getException(thread); // prints why the token is malformed
        }

        // The connection gets no data until the authentication timeout of the server or a reconnect.
        puts("  login failed: no valid new token");
        dxfg_v4_LoginRequest_fail(thread, request, "no valid new token");
    }

    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);
    graal_detach_thread(thread);
}

// The function of the handler: called on the thread that reads the connection when the handler has no token to send
// or the server rejected it. It must not block, so it only starts the fetch and returns. The request handle is the
// function's to release: here the worker answers and releases it.
inline void onLogin(graal_isolatethread_t *thread, dxfg_v4_login_request_t *request, const char *reason,
                    void *userData) {
    auto *context = static_cast<LoginContext *>(userData);

    printf("  login requested: %s\n", reason != nullptr ? reason : "?");

    std::lock_guard<std::mutex> lock(context->mutex);

    context->workers.emplace_back(answerLater, graal_get_isolate(thread), context, request);
}

inline void onQuotes(graal_isolatethread_t * /*thread*/, dxfg_v4_event_type_list *events, void *userData) {
    auto *count = static_cast<std::atomic<int> *>(userData);

    for (int32_t i = 0; i < events->size; i++) {
        if (events->elements[i]->clazz == DXFG_EVENT_QUOTE) {
            const auto *quote = reinterpret_cast<const dxfg_v4_quote_t *>(events->elements[i]);

            printf("  %s bid %g ask %g\n", quote->market_event.event_symbol, quote->bid_price, quote->ask_price);
            ++*count;
        }
    }
}

// A publisher endpoint on the loopback port that requires the login `demo:secret`, for a run without a server.
struct LocalServer {
    static constexpr const char *ADDRESS = ":7522[auth=demo:secret]";
    static constexpr const char *CLIENT_ADDRESS = "localhost:7522";
    static constexpr const char *TOKEN = "Basic ZGVtbzpzZWNyZXQ="; // Base64 of `demo:secret`

    graal_isolatethread_t *thread;
    dxfg_v4_endpoint_t *endpoint = nullptr;
    dxfg_v4_publisher_t *publisher = nullptr;
    dxfg_v4_quote_t quote{};

    LocalServer(graal_isolatethread_t *thread, const std::string &symbol) : thread(thread) {
        dxfg_v4_DXEndpoint_createWithRole(thread, DXFG_ENDPOINT_ROLE_PUBLISHER, &endpoint);
        dxfg_v4_DXEndpoint_getPublisher(thread, endpoint, &publisher);
        dxfg_v4_DXEndpoint_connect(thread, endpoint, ADDRESS);

        quote.market_event.event_type.clazz = DXFG_EVENT_QUOTE;
        quote.market_event.event_symbol = symbol.c_str();
        quote.bid_price = 100;
        quote.ask_price = 101;
    }

    LocalServer(const LocalServer &) = delete;
    LocalServer &operator=(const LocalServer &) = delete;

    ~LocalServer() {
        dxfg_v4_JavaObjectHandler_release(thread, &publisher->handler);
        dxfg_v4_DXEndpoint_closeAndAwaitTermination(thread, endpoint);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }

    void publish() {
        quote.bid_price += 0.01;
        quote.ask_price += 0.01;

        dxfg_v4_event_type_t *events[] = {&quote.market_event.event_type};
        dxfg_v4_event_type_list list{1, events};

        dxfg_v4_DXPublisher_publishEvents(thread, publisher, &list);
    }
};

} // namespace login_handler

inline Command loginHandlerCase{
    "LoginHandlerCase",
    {"lh"},
    "Connects with a login handler (`[login=callback:<name>]`): the handler has no token at first, so the server's "
    "login request calls its function, which fetches a token on another thread; the token is renewed every 3 seconds "
    "with dxfg_v4_LoginHandler_setToken(). `local` starts a publisher on localhost:7522 that requires a login",
    "lh [<properties>] [local | <address> <token>] [<symbol>] [<seconds>]",
    {"lh local AAPL 10", "lh demo.example.com:7300 \"Bearer <token>\" AAPL 10"},
    [](const Command & /*self*/, graal_isolatethread_t *isolateThread, const std::vector<std::string> &args,
       const dxfg::CommandsContext & /*context*/) {
        using namespace dxfg::login_handler;

        puts("== LoginHandler::BEGIN ==");

        std::size_t argIndex = 0;
        auto address = dxfg::CommandLineParser::parseAddress(args, argIndex, "local");
        const bool local = address == "local";
        LoginContext context;

        context.service.token = local ? LocalServer::TOKEN : dxfg::CommandLineParser::parseString(args, argIndex);

        if (context.service.token.empty()) {
            puts("  an address needs a token, e.g. \"Bearer <token>\"");
            puts("== LoginHandler::END ==");

            return;
        }

        const auto symbol = dxfg::CommandLineParser::parseString(args, argIndex, "AAPL");
        const auto seconds = std::stoi(dxfg::CommandLineParser::parseString(args, argIndex, "10"));
        std::unique_ptr<LocalServer> server = local ? std::make_unique<LocalServer>(isolateThread, symbol) : nullptr;

        if (local) {
            address = LocalServer::CLIENT_ADDRESS;
        }

        // The name is the application's own; it is unique while the handler lives. No initial token: the first login
        // request of the server calls the function.
        dxfg_v4_login_handler_t *handler = nullptr;

        if (dxfg_v4_LoginHandler_new(isolateThread, "sample", nullptr, &onLogin, &context, &handler) !=
            DXFG_EXECUTE_SUCCESSFULLY) {
            getException(isolateThread);
            puts("== LoginHandler::END ==");

            return;
        }

        dxfg_v4_endpoint_t *endpoint = nullptr;
        dxfg_v4_feed_t *feed = nullptr;
        dxfg_v4_subscription_t *subscription = nullptr;
        dxfg_v4_feed_event_listener_t *listener = nullptr;
        dxfg_v4_string_symbol_t quoteSymbol{{STRING}, symbol.c_str()};
        std::atomic<int> quotes{0};

        dxfg_v4_DXEndpoint_createWithRole(isolateThread, DXFG_ENDPOINT_ROLE_FEED, &endpoint);
        dxfg_v4_DXEndpoint_getFeed(isolateThread, endpoint, &feed);
        dxfg_v4_DXFeed_createSubscription(isolateThread, feed, DXFG_EVENT_QUOTE, &subscription);
        dxfg_v4_DXFeedEventListener_new(isolateThread, &onQuotes, &quotes, &listener);
        dxfg_v4_DXFeedSubscription_addEventListener(isolateThread, subscription, listener);
        dxfg_v4_DXFeedSubscription_addSymbol(isolateThread, subscription, &quoteSymbol.supper);

        const auto connectAddress = address + "[login=callback:sample]";

        printf("  connect to %s\n", connectAddress.c_str());

        if (dxfg_v4_DXEndpoint_connect(isolateThread, endpoint, connectAddress.c_str()) != DXFG_EXECUTE_SUCCESSFULLY) {
            getException(isolateThread);
        }

        for (int second = 1; second <= seconds; second++) {
            std::this_thread::sleep_for(std::chrono::seconds(1));

            if (server) {
                server->publish();
            }

            // Renews the token before it expires, here on the main thread: the next connection and the next login
            // request of the server send it; dxfg_v4_DXEndpoint_reconnect() would switch the live connection at once.
            if (second % 3 == 0) {
                const auto value = context.service.fetch();
                dxfg_v4_auth_token_t *token = nullptr;

                if (dxfg_v4_AuthToken_valueOf(isolateThread, value.c_str(), &token) == DXFG_EXECUTE_SUCCESSFULLY) {
                    {
                        std::lock_guard<std::mutex> lock(context.mutex);

                        context.lastToken = value;
                    }

                    dxfg_v4_LoginHandler_setToken(isolateThread, handler, token);
                    dxfg_v4_JavaObjectHandler_release(isolateThread, &token->handler);
                    puts("  token renewed");
                } else {
                    getException(isolateThread);
                }
            }
        }

        printf("  quotes received: %d\n", quotes.load());

        dxfg_v4_DXFeedSubscription_close(isolateThread, subscription);
        dxfg_v4_DXEndpoint_close(isolateThread, endpoint);

        // After the release returns, the function is not running and is not called anymore, so no worker is added
        // later. A worker that answers after the release sets the current token of the handler, which has no
        // connection anymore. The workers use the context, so they finish before it goes away.
        dxfg_v4_JavaObjectHandler_release(isolateThread, &handler->handler);

        std::vector<std::thread> workers;
        {
            std::lock_guard<std::mutex> lock(context.mutex);

            workers.swap(context.workers);
        }

        for (auto &worker : workers) {
            worker.join();
        }

        dxfg_v4_JavaObjectHandler_release(isolateThread, &listener->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &subscription->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &feed->handler);
        dxfg_v4_JavaObjectHandler_release(isolateThread, &endpoint->handler);

        puts("== LoginHandler::END ==");
    }};
} // namespace dxfg
