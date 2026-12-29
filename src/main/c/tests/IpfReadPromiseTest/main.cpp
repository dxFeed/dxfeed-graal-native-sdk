// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The reads of instrument profiles as promises (dxfg_v4_InstrumentProfileReader_readFromFilePromise() and its variants)
// against an HTTP server on a loopback port: the result, the credentials, the timeouts, the cancel that closes the
// connection, and dxfg_v4_system_shutdown() with a read in flight (in a process of its own, the test suite "TearDown",
// see CMakeLists.txt).

#include "HttpServer.hpp"

#include <doctest.h>
#include <dxfg_api.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace dxfg {
namespace test {

namespace {

constexpr const char *TWO_PROFILES = "#STOCK::=TYPE,SYMBOL,DESCRIPTION\r\n"
                                     "STOCK,AAPL,Apple\r\n"
                                     "STOCK,IBM,IBM\r\n"
                                     "##COMPLETE\r\n";
constexpr std::int32_t TIMEOUT = 5000;

graal_isolatethread_t *isolateThread() {
    static graal_isolatethread_t *thread = [] {
        graal_isolate_t *isolate = nullptr;
        graal_isolatethread_t *result = nullptr;

        return graal_create_isolate(nullptr, &isolate, &result) == 0 ? result : nullptr;
    }();

    return thread;
}

// A promise of a read, released at the end.
struct Read {
    graal_isolatethread_t *thread;
    dxfg_v4_promise_instrument_profiles_t *promise = nullptr;

    explicit Read(graal_isolatethread_t *thread) : thread(thread) {
    }

    Read(graal_isolatethread_t *thread, const std::string &address, std::int32_t readTimeout) : Read(thread) {
        REQUIRE(dxfg_v4_InstrumentProfileReader_readFromFilePromise(thread, address.c_str(), TIMEOUT, readTimeout,
                                                                    &promise) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(promise != nullptr);
    }

    Read(const Read &) = delete;
    Read &operator=(const Read &) = delete;

    ~Read() {
        if (promise != nullptr) {
            dxfg_v4_JavaObjectHandler_release(thread, &promise->base.handler);
        }
    }

    // Waits for the end of the read: the exception text, empty after a success.
    std::string await() const {
        return dxfg_v4_Promise_awaitWithTimeout(thread, &promise->base, 10000) == DXFG_EXECUTE_SUCCESSFULLY
                   ? std::string()
                   : takeExceptionText(thread);
    }

    bool isCancelled() const {
        std::int32_t cancelled = -1;

        REQUIRE(dxfg_v4_Promise_isCancelled(thread, &promise->base, &cancelled) == DXFG_EXECUTE_SUCCESSFULLY);

        return cancelled == 1;
    }

    // The symbols of the profiles of the result.
    std::vector<std::string> symbols() const {
        dxfg_v4_instrument_profile_list *profiles = nullptr;

        REQUIRE(dxfg_v4_Promise_List_InstrumentProfile_getResult(thread, promise, &profiles) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(profiles != nullptr);

        std::vector<std::string> result;

        for (std::int32_t i = 0; i < profiles->size; ++i) {
            const char *symbol = nullptr;

            REQUIRE(dxfg_v4_InstrumentProfile_getSymbol(thread, profiles->elements[i], &symbol) ==
                    DXFG_EXECUTE_SUCCESSFULLY);
            result.emplace_back(symbol);
            REQUIRE(dxfg_v4_String_release(thread, symbol) == DXFG_EXECUTE_SUCCESSFULLY);
        }

        REQUIRE(dxfg_v4_instrument_profile_list_release(thread, profiles) == DXFG_EXECUTE_SUCCESSFULLY);

        return result;
    }
};

const std::vector<std::string> TWO_SYMBOLS{"AAPL", "IBM"};

} // namespace

TEST_CASE("a promise read completes with the profiles of the response") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_PROFILES));
    const Read read(thread, server->address("/all.ipf"), TIMEOUT);

    CHECK(read.await().empty());
    CHECK(read.symbols() == TWO_SYMBOLS);
    // Every call returns a list of its own.
    CHECK(read.symbols() == TWO_SYMBOLS);
    CHECK_MESSAGE(server->requestLine().find("GET /all.ipf ") == 0, server->requestLine());
    CHECK(server->request().find("Authorization") == std::string::npos);
}

TEST_CASE("the user and the password, and the token, reach the server") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    {
        std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_PROFILES));
        Read read(thread);

        REQUIRE(dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordPromise(
                    thread, server->address().c_str(), "john", "secret", TIMEOUT, TIMEOUT, &read.promise) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(read.await().empty());
        CHECK(read.symbols() == TWO_SYMBOLS);
        // The base64 of john:secret.
        CHECK_MESSAGE(server->request().find("Authorization: Basic am9objpzZWNyZXQ=") != std::string::npos,
                      server->request());
    }

    {
        std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_PROFILES));
        dxfg_v4_auth_token_t *token = nullptr;
        Read read(thread);

        REQUIRE(dxfg_v4_AuthToken_createBearerToken(thread, "abc", &token) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_InstrumentProfileReader_readFromFileWithTokenPromise(
                    thread, server->address().c_str(), token, TIMEOUT, TIMEOUT, &read.promise) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &token->handler) == DXFG_EXECUTE_SUCCESSFULLY);
        CHECK(read.await().empty());
        CHECK(read.symbols() == TWO_SYMBOLS);
        CHECK_MESSAGE(server->request().find("Authorization: Bearer abc") != std::string::npos, server->request());
    }
}

TEST_CASE("the read timeout fails a promise read from a server that does not answer") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::silent());
    const auto start = std::chrono::steady_clock::now();
    const Read read(thread, server->address(), 300);
    const auto exception = read.await();

    CHECK_MESSAGE(exception.find("SocketTimeoutException") != std::string::npos, exception);
    // The QD default read timeout is 60 s: a read that ends in 5 s used its own timeout.
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
    CHECK_FALSE(read.isCancelled());
    CHECK(read.symbols().empty());
    CHECK(server->waitClientClosed(std::chrono::seconds(5)));
}

TEST_CASE("the cancel of a promise read closes the connection") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    for (const bool stalls : {false, true}) {
        CAPTURE(stalls);

        std::unique_ptr<HttpServer> server(stalls ? HttpServer::stalling(TWO_PROFILES) : HttpServer::silent());
        const Read read(thread, server->address(), 0);

        REQUIRE(server->waitRequest(std::chrono::seconds(5)));
        // Lets the client read what the server has sent.
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        REQUIRE(dxfg_v4_Promise_cancel(thread, &read.promise->base) == DXFG_EXECUTE_SUCCESSFULLY);

        CHECK(read.isCancelled());
        CHECK(read.symbols().empty());
        CHECK(server->waitClientClosed(std::chrono::seconds(1)));
    }
}

// Another read would take a connection that stays open after the read, and the cancel of the first read could then
// close the connection of the other one.
TEST_CASE("a promise read closes its connection to a server that keeps connections alive") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::keepingAlive(TWO_PROFILES));
    const Read read(thread, server->address(), TIMEOUT);

    CHECK(read.await().empty());
    CHECK(read.symbols() == TWO_SYMBOLS);
    // The JDK closes an idle connection of its keep-alive cache after 5 s.
    CHECK(server->waitClientClosed(std::chrono::seconds(2)));
    CHECK_MESSAGE(server->request().find("Connection: close") != std::string::npos, server->request());
}

TEST_CASE("the credentials of an address are masked in the exception") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    // Nothing listens on the port.
    const Read read(thread, "http://john:secret@127.0.0.1:1/all.ipf", TIMEOUT);
    const auto exception = read.await();

    CHECK_FALSE(exception.empty());
    CHECK_MESSAGE(exception.find("secret") == std::string::npos, exception);
}

TEST_CASE("bad arguments fail a promise read without a crash") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    Read read(thread);
    dxfg_v4_instrument_profile_list *profiles = nullptr;

    const auto refused = [thread](std::int32_t result) {
        return result == DXFG_EXECUTE_FAIL &&
               takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos;
    };

    CHECK(refused(dxfg_v4_InstrumentProfileReader_readFromFilePromise(thread, nullptr, 0, 0, &read.promise)));
    CHECK(refused(dxfg_v4_InstrumentProfileReader_readFromFilePromise(thread, "a.ipf", 0, 0, nullptr)));
    CHECK(refused(dxfg_v4_InstrumentProfileReader_readFromFilePromise(thread, "a.ipf", -1, 0, &read.promise)));
    CHECK(refused(dxfg_v4_InstrumentProfileReader_readFromFilePromise(thread, "a.ipf", 0, -1, &read.promise)));
    CHECK(refused(dxfg_v4_InstrumentProfileReader_readFromFileWithUserAndPasswordPromise(thread, nullptr, "u", "p", 0,
                                                                                        0, &read.promise)));
    CHECK(refused(
        dxfg_v4_InstrumentProfileReader_readFromFileWithTokenPromise(thread, nullptr, nullptr, 0, 0, &read.promise)));
    CHECK(read.promise == nullptr);
    CHECK(refused(dxfg_v4_Promise_List_InstrumentProfile_getResult(thread, nullptr, &profiles)));
    CHECK(profiles == nullptr);
}

// The shutdown cannot be undone for an isolate, so the case runs in a process of its own with an isolate of its own
// (the test suite "TearDown", see CMakeLists.txt).
TEST_CASE("dxfg_v4_system_shutdown cancels a promise read in flight and the isolate tears down" *
          doctest::test_suite("TearDown")) {
    graal_isolate_t *isolate = nullptr;
    graal_isolatethread_t *thread = nullptr;

    REQUIRE(graal_create_isolate(nullptr, &isolate, &thread) == 0);

    std::unique_ptr<HttpServer> server(HttpServer::silent());

    {
        const Read read(thread, server->address(), 0);

        REQUIRE(server->waitRequest(std::chrono::seconds(5)));
        REQUIRE(dxfg_v4_system_shutdown(thread) == DXFG_EXECUTE_SUCCESSFULLY);

        CHECK(read.isCancelled());
        CHECK(server->waitClientClosed(std::chrono::seconds(1)));
    }

    // A thread blocked in graal_tear_down_isolate() cannot be joined, so a watchdog ends the process if it hangs.
    std::promise<void> tearDownReturned;
    auto tearDownDone = tearDownReturned.get_future();
    std::thread watchdog([&tearDownDone] {
        if (tearDownDone.wait_for(std::chrono::seconds(10)) != std::future_status::ready) {
            std::fprintf(stderr, "graal_tear_down_isolate() did not return in time\n");
            std::fflush(stderr);
            std::_Exit(1);
        }
    });

    const int tearDownResult = graal_tear_down_isolate(thread);

    tearDownReturned.set_value();
    watchdog.join();
    CHECK(tearDownResult == 0);
}

} // namespace test
} // namespace dxfg