// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The timeouts of the ORCS requests and the close of the service as the way to cancel a request, against a loopback
// port that takes the connection and never answers: the client has a connection but no RMI peer, so its requests wait
// to be sent. The requests that a server has got are covered by the Java test PriceLevelServiceHolderTest.

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <winsock2.h>
#else
#    include <arpa/inet.h>
#    include <netinet/in.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif

#include <doctest.h>
#include <dxfg_api.h>

#include <chrono>
#include <cstdint>
#include <future>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace dxfg {
namespace test {

namespace {

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket INVALID_NATIVE_SOCKET = INVALID_SOCKET;
using SocketAddressLength = int;

void closeSocket(NativeSocket s) {
    closesocket(s);
}
#else
using NativeSocket = int;
constexpr NativeSocket INVALID_NATIVE_SOCKET = -1;
using SocketAddressLength = socklen_t;

void closeSocket(NativeSocket s) {
    close(s);
}
#endif

using Clock = std::chrono::steady_clock;

constexpr auto TIMEOUT = std::chrono::seconds(20);

// Listens on a loopback port and never accepts: the system completes the connections of the backlog.
class SilentServer {
    NativeSocket listener_ = INVALID_NATIVE_SOCKET;
    std::uint16_t port_ = 0;

  public:
    SilentServer() {
#ifdef _WIN32
        WSADATA wsaData{};

        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            throw std::runtime_error("SilentServer: WSAStartup failed");
        }
#endif

        listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;

        SocketAddressLength length = sizeof(address);

        if (listener_ == INVALID_NATIVE_SOCKET ||
            bind(listener_, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 ||
            getsockname(listener_, reinterpret_cast<sockaddr *>(&address), &length) != 0 || listen(listener_, 5) != 0) {
            throw std::runtime_error("SilentServer: socket(), bind() or listen() failed");
        }

        port_ = ntohs(address.sin_port);
    }

    SilentServer(const SilentServer &) = delete;
    SilentServer &operator=(const SilentServer &) = delete;

    ~SilentServer() {
        closeSocket(listener_);
    }

    std::string address() const {
        return "127.0.0.1:" + std::to_string(port_);
    }
};

struct Isolate {
    graal_isolate_t *isolate = nullptr;
    graal_isolatethread_t *thread = nullptr;

    Isolate() {
        REQUIRE(graal_create_isolate(nullptr, &isolate, &thread) == 0);
    }

    Isolate(const Isolate &) = delete;
    Isolate &operator=(const Isolate &) = delete;

    ~Isolate() {
        CHECK(graal_tear_down_isolate(thread) == 0);
    }
};

struct Outcome {
    int32_t result = DXFG_EXECUTE_SUCCESSFULLY;
    std::string exceptionClass{};
    // The message of the cause: a RuntimeRMIException has none of its own.
    std::string causeMessage{};
    std::chrono::milliseconds elapsed{0};
};

Outcome takeOutcome(graal_isolatethread_t *thread, int32_t result) {
    Outcome outcome{};
    dxfg_v4_exception_t *exception = nullptr;

    outcome.result = result;

    if (dxfg_v4_get_and_clear_thread_exception(thread, &exception) == DXFG_EXECUTE_SUCCESSFULLY &&
        exception != nullptr) {
        outcome.exceptionClass = exception->class_name == nullptr ? "" : exception->class_name;
        outcome.causeMessage =
            exception->cause == nullptr || exception->cause->message == nullptr ? "" : exception->cause->message;
        dxfg_v4_Exception_release(thread, exception);
    }

    return outcome;
}

// Requests the order sources on the calling thread and tells how it ended.
Outcome requestSources(graal_isolatethread_t *thread, dxfg_v4_price_level_service_t *service) {
    dxfg_v4_auth_order_source_t *sources = nullptr;
    const auto start = Clock::now();
    const auto result = dxfg_v4_PriceLevelService_getAuthOrderSource(thread, service, &sources);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    auto outcome = takeOutcome(thread, result);

    outcome.elapsed = elapsed;

    return outcome;
}

// The same for the orders: the client serializes a candle symbol for the server.
Outcome requestOrders(graal_isolatethread_t *thread, dxfg_v4_price_level_service_t *service) {
    dxfg_v4_symbol_t *symbol = nullptr;
    dxfg_v4_indexed_event_source_t *source = nullptr;
    dxfg_v4_event_type_list *orders = nullptr;

    REQUIRE(dxfg_v4_Symbol_new(thread, "AAPL{=d,gr=1}", CANDLE, &symbol) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_IndexedEventSource_new(thread, "NTV", &source) == DXFG_EXECUTE_SUCCESSFULLY);

    auto outcome =
        takeOutcome(thread, dxfg_v4_PriceLevelService_getOrders(thread, service, symbol, source, 0, 1, &orders));

    CHECK(dxfg_v4_IndexedEventSource_release(thread, source) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_Symbol_release(thread, symbol) == DXFG_EXECUTE_SUCCESSFULLY);

    return outcome;
}

void checkRmiError(const Outcome &outcome, const std::string &message) {
    INFO(outcome.exceptionClass, ": ", outcome.causeMessage);
    CHECK(outcome.result == DXFG_EXECUTE_FAIL);
    CHECK(outcome.exceptionClass == "com.devexperts.rmi.RuntimeRMIException");
    CHECK(outcome.causeMessage.find(message) != std::string::npos);
}

} // namespace

TEST_CASE("a request that cannot be sent fails after the sending timeout") {
    const SilentServer server;
    const Isolate isolate;
    auto *thread = isolate.thread;
    dxfg_v4_price_level_service_t *service = nullptr;

    REQUIRE(dxfg_v4_PriceLevelService_new(thread, server.address().c_str(), &service) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_PriceLevelService_setRequestSendingTimeout(thread, service, 500) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_PriceLevelService_setRequestRunningTimeout(thread, service, 500) == DXFG_EXECUTE_SUCCESSFULLY);

    const auto outcome = requestSources(thread, service);

    checkRmiError(outcome, "Could not send request within timeout");
    CHECK(outcome.elapsed >= std::chrono::milliseconds(450));
    CHECK(outcome.elapsed < TIMEOUT);
    checkRmiError(requestOrders(thread, service), "Could not send request within timeout");

    CHECK(dxfg_v4_PriceLevelService_close(thread, service) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_JavaObjectHandler_release(thread, &service->handler) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("close releases a request in progress on another thread") {
    const SilentServer server;
    const Isolate isolate;
    auto *thread = isolate.thread;
    dxfg_v4_price_level_service_t *service = nullptr;

    REQUIRE(dxfg_v4_PriceLevelService_new(thread, server.address().c_str(), &service) == DXFG_EXECUTE_SUCCESSFULLY);
    // No limit: only the close can end the request.
    REQUIRE(dxfg_v4_PriceLevelService_setRequestSendingTimeout(thread, service, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_PriceLevelService_setRequestRunningTimeout(thread, service, 0) == DXFG_EXECUTE_SUCCESSFULLY);

    std::packaged_task<Outcome()> task([&isolate, service] {
        graal_isolatethread_t *requestThread = nullptr;

        if (graal_attach_thread(isolate.isolate, &requestThread) != 0) {
            return Outcome{};
        }

        const auto outcome = requestSources(requestThread, service);

        graal_detach_thread(requestThread);

        return outcome;
    });
    auto result = task.get_future();
    std::thread requestThread(std::move(task));

    // RMI checks short timeouts once a second.
    CHECK(result.wait_for(std::chrono::milliseconds(2500)) == std::future_status::timeout);
    CHECK(dxfg_v4_PriceLevelService_close(thread, service) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(result.wait_for(TIMEOUT) == std::future_status::ready);
    // A request that still hangs blocks the join: CTest ends the process by its timeout.
    requestThread.join();
    checkRmiError(result.get(), "cancelled");

    // A request after the close fails too.
    checkRmiError(requestSources(thread, service), "");
    CHECK(dxfg_v4_JavaObjectHandler_release(thread, &service->handler) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("a negative timeout and a NULL service are refused") {
    const SilentServer server;
    const Isolate isolate;
    auto *thread = isolate.thread;
    dxfg_v4_price_level_service_t *service = nullptr;

    REQUIRE(dxfg_v4_PriceLevelService_new(thread, server.address().c_str(), &service) == DXFG_EXECUTE_SUCCESSFULLY);

    for (const auto setTimeout : {&dxfg_v4_PriceLevelService_setRequestSendingTimeout,
                                  &dxfg_v4_PriceLevelService_setRequestRunningTimeout}) {
        auto outcome = takeOutcome(thread, setTimeout(thread, service, -1));

        CHECK(outcome.result == DXFG_EXECUTE_FAIL);
        CHECK(outcome.exceptionClass == "java.lang.IllegalArgumentException");

        outcome = takeOutcome(thread, setTimeout(thread, nullptr, 1));

        CHECK(outcome.result == DXFG_EXECUTE_FAIL);
        CHECK(outcome.exceptionClass == "java.lang.IllegalArgumentException");
    }

    CHECK(dxfg_v4_PriceLevelService_close(thread, service) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_JavaObjectHandler_release(thread, &service->handler) == DXFG_EXECUTE_SUCCESSFULLY);
}

} // namespace test
} // namespace dxfg
