// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The credentials in the texts of an exception that a connect leaves for C (dxfg_catch_exception.h): QD puts a
// malformed address into the message of its exception, and the SDK masks the password, the token and the userinfo in
// the message and the printed stack trace of the exception and of its causes. The secrets are fake: every one
// contains SECRET.

#include <doctest.h>
#include <dxfg_api.h>

#include "Hub.hpp"

#include <string>
#include <vector>

namespace dxfg {
namespace test {

namespace {

constexpr auto SECRET = "SECRET";
constexpr auto MASK = "****";

// A malformed address with credentials: the connect fails with an exception whose message has the address.
const std::vector<std::string> MALFORMED_ADDRESSES{
    "127.0.0.1:1[password=SECRET-PASSWORD",
    "127.0.0.1:1[user=bob,password=SECRET-PASSWORD",
    "127.0.0.1:1[login=entitle:SECRET-TOKEN",
    "127.0.0.1:1[token=SECRET-TOKEN",
    "https://bob:SECRET-PASSWORD",
};

// The texts of the exception and of its causes, joined; the class names are not texts.
std::string texts(const dxfg_exception_t *exception) {
    std::string result;

    for (auto *current = exception; current != nullptr; current = current->cause) {
        result += current->message != nullptr ? current->message : "";
        result += "\n";
        result += current->print_stack_trace != nullptr ? current->print_stack_trace : "";
        result += "\n";
    }

    return result;
}

// One isolate for the process.
graal_isolatethread_t *isolateThread() {
    static const Isolate isolate;

    return isolate.thread;
}

void checkMasked(const std::string &address, const std::string &text) {
    INFO(address << " -> " << text);
    CHECK(text.find(SECRET) == std::string::npos);
    CHECK(text.find(MASK) != std::string::npos);
}

} // namespace

TEST_CASE("The exception of a connect to a malformed address has the credentials masked") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    for (const auto &address : MALFORMED_ADDRESSES) {
        dxfg_v4_endpoint_t *endpoint = nullptr;

        REQUIRE(dxfg_v4_DXEndpoint_createWithRole(thread, DXFG_ENDPOINT_ROLE_FEED, &endpoint) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXEndpoint_connect(thread, endpoint, address.c_str()) == DXFG_EXECUTE_FAIL);

        dxfg_v4_exception_t *exception = nullptr;

        REQUIRE(dxfg_v4_get_and_clear_thread_exception(thread, &exception) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(exception != nullptr);
        CHECK(exception->class_name != nullptr);
        CHECK(exception->stack_trace->size > 0); // The frames stay.
        checkMasked(address, texts(exception));
        REQUIRE(dxfg_v4_Exception_release(thread, exception) == DXFG_EXECUTE_SUCCESSFULLY);

        dxfg_v4_DXEndpoint_close(thread, endpoint);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }
}

TEST_CASE("The exception of a connect of an endpoint of dxfg_v4_DXEndpoint_create has the credentials masked") {
    const auto thread = isolateThread();
    REQUIRE(thread != nullptr);

    for (const auto &address : MALFORMED_ADDRESSES) {
        dxfg_endpoint_t *endpoint = nullptr;

        REQUIRE(dxfg_v4_DXEndpoint_create(thread, &endpoint) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(endpoint != nullptr);
        REQUIRE(dxfg_v4_DXEndpoint_connect(thread, endpoint, address.c_str()) == DXFG_EXECUTE_FAIL);

        dxfg_exception_t *exception = nullptr;

        REQUIRE(dxfg_v4_get_and_clear_thread_exception(thread, &exception) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(exception != nullptr);
        checkMasked(address, texts(exception));
        dxfg_v4_Exception_release(thread, exception);

        dxfg_v4_DXEndpoint_close(thread, endpoint);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }
}

} // namespace test
} // namespace dxfg
