// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The history endpoint against an HTTP server on a loopback port: the connect and read timeouts of the builder, the
// checks of their arguments, the URL encoding of the query values, and the promise requests: their result, the cancel
// and the await timeout that close the connection, the executors that run them, and dxfg_v4_system_shutdown() with a
// request in flight (in a process of its own, the test suite "TearDown", see CMakeLists.txt).

#ifdef _WIN32
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    include <winsock2.h>
#else
#    include <arpa/inet.h>
#    include <netinet/in.h>
#    include <sys/select.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif

#include <doctest.h>
#include <dxfg_api.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>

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

#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0;
#endif

constexpr std::int64_t FROM = 1767225600000LL; // 2026-01-01T00:00:00Z
constexpr std::int64_t TO = 1767398400000LL;   // 2026-01-03T00:00:00Z

constexpr const char *TWO_CANDLES = "==STREAM_DATA\r\n"
                                    "=Candle\tEventSymbol\tTime\tSequence\tCount\tOpen\tHigh\tLow\tClose\tVolume\r\n"
                                    "Candle\tAAPL{=d}\t20260101-000000+0000\t0\t1\t10\t12\t9\t11\t100\r\n"
                                    "Candle\tAAPL{=d}\t20260102-000000+0000\t0\t1\t11\t13\t10\t12\t200\r\n";

graal_isolatethread_t *isolateThread() {
    static graal_isolatethread_t *thread = [] {
        graal_isolate_t *isolate = nullptr;
        graal_isolatethread_t *result = nullptr;

        return graal_create_isolate(nullptr, &isolate, &result) == 0 ? result : nullptr;
    }();

    return thread;
}

// An HTTP server on a loopback port for one request: it notes the request line, then answers it with a body, stays
// silent, or sends the headers and half of the body (stalls), and in the last two cases waits until the client closes
// the connection.
class HttpServer {
    enum class Mode { ANSWER, SILENT, STALL };

    NativeSocket listener_ = INVALID_NATIVE_SOCKET;
    std::uint16_t port_ = 0;
    Mode mode_;
    std::string body_;
    std::mutex mutex_{};
    std::string requestLine_{};
    std::atomic<bool> stop_{false};
    std::atomic<bool> clientClosed_{false};
    std::thread thread_{};

    HttpServer(Mode mode, std::string body) : mode_(mode), body_(std::move(body)) {
#ifdef _WIN32
        WSADATA wsaData{};

        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            throw std::runtime_error("HttpServer: WSAStartup failed");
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
            getsockname(listener_, reinterpret_cast<sockaddr *>(&address), &length) != 0 || listen(listener_, 1) != 0) {
            throw std::runtime_error("HttpServer: socket(), bind() or listen() failed");
        }

        port_ = ntohs(address.sin_port);
        thread_ = std::thread([this] { serve(); });
    }

  public:
    static HttpServer *answering(const std::string &body) {
        return new HttpServer(Mode::ANSWER, body);
    }

    static HttpServer *silent() {
        return new HttpServer(Mode::SILENT, {});
    }

    static HttpServer *stalling(const std::string &body) {
        return new HttpServer(Mode::STALL, body);
    }

    HttpServer(const HttpServer &) = delete;
    HttpServer &operator=(const HttpServer &) = delete;

    ~HttpServer() {
        stop_ = true;
#ifndef _WIN32
        // Closing a listening socket does not wake a thread blocked in accept() on Linux and macOS.
        shutdown(listener_, SHUT_RDWR);
#endif
        closeSocket(listener_);

        if (thread_.joinable()) {
            thread_.join();
        }
    }

    std::string address() const {
        return "http://127.0.0.1:" + std::to_string(port_) + "/candles";
    }

    std::string requestLine() {
        std::lock_guard<std::mutex> lock(mutex_);

        return requestLine_;
    }

    // Waits until the request line has arrived.
    bool waitRequest(std::chrono::milliseconds timeout) {
        for (auto end = std::chrono::steady_clock::now() + timeout; std::chrono::steady_clock::now() < end;) {
            if (!requestLine().empty()) {
                return true;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return !requestLine().empty();
    }

    bool waitClientClosed(std::chrono::milliseconds timeout) const {
        for (auto end = std::chrono::steady_clock::now() + timeout; std::chrono::steady_clock::now() < end;) {
            if (clientClosed_) {
                return true;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return clientClosed_;
    }

  private:
    void serve() {
        const NativeSocket client = accept(listener_, nullptr, nullptr);

        if (client == INVALID_NATIVE_SOCKET) {
            return;
        }

#ifdef SO_NOSIGPIPE
        // macOS has no MSG_NOSIGNAL: a send after the client closed must fail, not raise SIGPIPE.
        int noSigPipe = 1;

        setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &noSigPipe, sizeof(noSigPipe));
#endif

        if (readRequest(client)) {
            const std::string headers = "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=UTF-8\r\nContent-Length: " +
                                        std::to_string(body_.size()) + "\r\nConnection: close\r\n\r\n";

            if (mode_ == Mode::ANSWER) {
                sendAll(client, headers + body_);
            } else {
                if (mode_ == Mode::STALL) {
                    sendAll(client, headers + body_.substr(0, body_.size() / 2));
                }

                while (!stop_ && !isClosedByClient(client)) {
                }
            }
        }

        clientClosed_ = true;
        closeSocket(client);
    }

    // Waits up to 100 ms for the client: it sends nothing after the request, so a readable socket means it closed.
    static bool isClosedByClient(NativeSocket client) {
        fd_set readable;

        FD_ZERO(&readable);
        FD_SET(client, &readable);

        timeval timeout{0, 100000};

        if (select(static_cast<int>(client + 1), &readable, nullptr, nullptr, &timeout) <= 0) {
            return false;
        }

        char byte = 0;

        return recv(client, &byte, 1, 0) <= 0;
    }

    bool readRequest(NativeSocket client) {
        std::string request;
        char byte = 0;

        while (request.size() < 4 || request.compare(request.size() - 4, 4, "\r\n\r\n") != 0) {
            if (recv(client, &byte, 1, 0) != 1) {
                return false;
            }

            request.push_back(byte);
        }

        std::lock_guard<std::mutex> lock(mutex_);

        requestLine_ = request.substr(0, request.find("\r\n"));

        return true;
    }

    static bool sendAll(NativeSocket client, const std::string &data) {
        for (std::size_t sent = 0; sent < data.size();) {
            const auto n = ::send(client, data.data() + sent, static_cast<int>(data.size() - sent), SEND_FLAGS);

            if (n <= 0) {
                return false;
            }

            sent += static_cast<std::size_t>(n);
        }

        return true;
    }
};

// Takes the exception of the calling thread: the class names and the messages of it and its causes.
std::string takeExceptionText(graal_isolatethread_t *thread) {
    dxfg_v4_exception_t *exception = nullptr;

    if (dxfg_v4_get_and_clear_thread_exception(thread, &exception) != DXFG_EXECUTE_SUCCESSFULLY ||
        exception == nullptr) {
        return {};
    }

    std::string text;

    for (const dxfg_v4_exception_t *e = exception; e != nullptr; e = e->cause) {
        text += std::string(e->class_name != nullptr ? e->class_name : "") + ": " +
                (e->message != nullptr ? e->message : "") + "\n";
    }

    dxfg_v4_Exception_release(thread, exception);

    return text;
}

// A builder of a text endpoint without compression, released at the end.
struct Builder {
    graal_isolatethread_t *thread;
    dxfg_v4_history_endpoint_builder_t *builder = nullptr;

    Builder(graal_isolatethread_t *thread, const std::string &address) : thread(thread) {
        REQUIRE(dxfg_v4_HistoryEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withAddress(thread, builder, address.c_str()) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withCompression(thread, builder,
                                                                DXFG_HISTORY_ENDPOINT_COMPRESSION_NONE) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withFormat(thread, builder, DXFG_HISTORY_ENDPOINT_FORMAT_TEXT) ==
                DXFG_EXECUTE_SUCCESSFULLY);
    }

    Builder(const Builder &) = delete;
    Builder &operator=(const Builder &) = delete;

    ~Builder() {
        dxfg_v4_JavaObjectHandler_release(thread, &builder->handler);
    }
};

// The result of a request for the candles of a symbol: the number of the events, or -1 and the exception text.
struct Result {
    std::int32_t size = -1;
    std::string exception{};
};

Result getCandles(graal_isolatethread_t *thread, dxfg_v4_history_endpoint_builder_t *builder, const char *symbolName) {
    dxfg_v4_history_endpoint_t *endpoint = nullptr;

    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_build(thread, builder, &endpoint) == DXFG_EXECUTE_SUCCESSFULLY);

    dxfg_string_symbol_t symbol{{STRING}, symbolName};
    dxfg_v4_event_type_list *events = nullptr;
    Result result{};

    if (dxfg_v4_HistoryEndpoint_getTimeSeries(thread, endpoint, DXFG_EVENT_CANDLE, &symbol.supper, FROM, TO,
                                              &events) == DXFG_EXECUTE_SUCCESSFULLY) {
        result.size = events->size;
        REQUIRE(dxfg_v4_event_type_list_release(thread, events) == DXFG_EXECUTE_SUCCESSFULLY);
    } else {
        result.exception = takeExceptionText(thread);
    }

    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler) == DXFG_EXECUTE_SUCCESSFULLY);

    return result;
}

// An endpoint built from a builder and its promise of the candles of AAPL{=d}, both released at the end.
struct PromiseRequest {
    graal_isolatethread_t *thread;
    dxfg_v4_history_endpoint_t *endpoint = nullptr;
    dxfg_v4_promise_events_t *promise = nullptr;

    PromiseRequest(graal_isolatethread_t *thread, dxfg_v4_history_endpoint_builder_t *builder) : thread(thread) {
        REQUIRE(dxfg_v4_HistoryEndpoint_Builder_build(thread, builder, &endpoint) == DXFG_EXECUTE_SUCCESSFULLY);

        dxfg_string_symbol_t symbol{{STRING}, "AAPL{=d}"};

        REQUIRE(dxfg_v4_HistoryEndpoint_getTimeSeriesPromise(thread, endpoint, DXFG_EVENT_CANDLE, &symbol.supper, FROM,
                                                             TO, &promise) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(promise != nullptr);
    }

    PromiseRequest(const PromiseRequest &) = delete;
    PromiseRequest &operator=(const PromiseRequest &) = delete;

    ~PromiseRequest() {
        if (promise != nullptr) {
            dxfg_v4_JavaObjectHandler_release(thread, &promise->base.handler);
        }

        if (endpoint != nullptr) {
            dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
        }
    }

    dxfg_v4_promise_t *base() const {
        return &promise->base;
    }

    bool isDone() const {
        std::int32_t done = -1;

        REQUIRE(dxfg_v4_Promise_isDone(thread, base(), &done) == DXFG_EXECUTE_SUCCESSFULLY);

        return done == 1;
    }

    bool isCancelled() const {
        std::int32_t cancelled = -1;

        REQUIRE(dxfg_v4_Promise_isCancelled(thread, base(), &cancelled) == DXFG_EXECUTE_SUCCESSFULLY);

        return cancelled == 1;
    }

    // The number of the events of the result: 0 if the promise has no result.
    std::int32_t resultSize() const {
        dxfg_v4_event_type_list *events = nullptr;

        REQUIRE(dxfg_v4_Promise_List_EventType_getResult(thread, promise, &events) == DXFG_EXECUTE_SUCCESSFULLY);

        const std::int32_t size = events->size;

        REQUIRE(dxfg_v4_event_type_list_release(thread, events) == DXFG_EXECUTE_SUCCESSFULLY);

        return size;
    }
};

// An executor released at the end.
struct Executor {
    graal_isolatethread_t *thread;
    dxfg_v4_executor_t *executor = nullptr;

    explicit Executor(graal_isolatethread_t *thread) : thread(thread) {
    }

    Executor(const Executor &) = delete;
    Executor &operator=(const Executor &) = delete;

    ~Executor() {
        if (executor != nullptr) {
            dxfg_v4_JavaObjectHandler_release(thread, &executor->handler);
        }
    }
};

} // namespace

TEST_CASE("a text request without compression returns the candles of the response") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_CANDLES));
    Builder builder(thread, server->address());

    const auto result = getCandles(thread, builder.builder, "AAPL{=d}");

    CHECK_MESSAGE(result.size == 2, result.exception);
}

TEST_CASE("the read timeout fails a request to a server that does not answer") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::silent());
    Builder builder(thread, server->address());

    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withReadTimeout(thread, builder.builder, 300) ==
            DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withConnectTimeout(thread, builder.builder, 5000) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    const auto start = std::chrono::steady_clock::now();
    const auto result = getCandles(thread, builder.builder, "AAPL{=d}");
    const auto elapsed = std::chrono::steady_clock::now() - start;

    CHECK(result.size == -1);
    CHECK_MESSAGE(result.exception.find("SocketTimeoutException") != std::string::npos, result.exception);
    // The QD default read timeout is 60 s: a request that ends in 2 s used the timeout of the builder.
    CHECK(elapsed < std::chrono::seconds(2));
    CHECK(server->waitClientClosed(std::chrono::seconds(5)));
}

TEST_CASE("a negative timeout fails with IllegalArgumentException") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_v4_history_endpoint_builder_t *builder = nullptr;

    REQUIRE(dxfg_v4_HistoryEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);

    CHECK(dxfg_v4_HistoryEndpoint_Builder_withConnectTimeout(thread, builder, -1) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);
    CHECK(dxfg_v4_HistoryEndpoint_Builder_withReadTimeout(thread, builder, -1) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);

    // Zero means no timeout and is accepted.
    CHECK(dxfg_v4_HistoryEndpoint_Builder_withConnectTimeout(thread, builder, 0) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dxfg_v4_HistoryEndpoint_Builder_withReadTimeout(thread, builder, 0) == DXFG_EXECUTE_SUCCESSFULLY);

    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &builder->handler) == DXFG_EXECUTE_SUCCESSFULLY);
}

TEST_CASE("a NULL builder fails the timeout setters without a crash") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    CHECK(dxfg_v4_HistoryEndpoint_Builder_withConnectTimeout(thread, nullptr, 1000) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);
    CHECK(dxfg_v4_HistoryEndpoint_Builder_withReadTimeout(thread, nullptr, 1000) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);
}

TEST_CASE("a symbol with an ampersand and a space reaches the server URL-encoded") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::answering({}));
    Builder builder(thread, server->address());

    // The empty body has no events; the request line is the point.
    getCandles(thread, builder.builder, "A&B C");

    const auto requestLine = server->requestLine();

    CHECK_MESSAGE(requestLine.find("symbols=A%26B+C&") != std::string::npos, requestLine);
    CHECK_MESSAGE(requestLine.find("records=Candle&") != std::string::npos, requestLine);
}

TEST_CASE("a promise request completes with the candles of the response") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_CANDLES));
    Builder builder(thread, server->address());
    PromiseRequest request(thread, builder.builder);

    CHECK_MESSAGE(dxfg_v4_Promise_await(thread, request.base()) == DXFG_EXECUTE_SUCCESSFULLY,
                  takeExceptionText(thread));
    CHECK(request.resultSize() == 2);
}

TEST_CASE("the cancel of a promise request closes the connection to a server that does not answer") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::silent());
    Builder builder(thread, server->address());
    PromiseRequest request(thread, builder.builder);

    REQUIRE(server->waitRequest(std::chrono::seconds(5)));
    REQUIRE(dxfg_v4_Promise_cancel(thread, request.base()) == DXFG_EXECUTE_SUCCESSFULLY);

    CHECK(request.isCancelled());
    CHECK(server->waitClientClosed(std::chrono::seconds(1)));
}

TEST_CASE("dxfg_v4_Promise_awaitWithTimeout cancels a promise request and closes the connection") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::silent());
    Builder builder(thread, server->address());
    PromiseRequest request(thread, builder.builder);

    CHECK(dxfg_v4_Promise_awaitWithTimeout(thread, request.base(), 500) == DXFG_EXECUTE_FAIL);

    const auto exception = takeExceptionText(thread);

    CHECK_MESSAGE(exception.find("CancellationException") != std::string::npos, exception);
    CHECK(request.isCancelled());
    CHECK(server->waitClientClosed(std::chrono::seconds(1)));
}

TEST_CASE("the cancel of a promise request with a stalled body returns at once and closes the connection") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::stalling(TWO_CANDLES));
    Builder builder(thread, server->address());
    PromiseRequest request(thread, builder.builder);

    REQUIRE(server->waitRequest(std::chrono::seconds(5)));
    // Lets the client read the headers and the first half of the body.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    const auto start = std::chrono::steady_clock::now();

    REQUIRE(dxfg_v4_Promise_cancel(thread, request.base()) == DXFG_EXECUTE_SUCCESSFULLY);

    const auto elapsed = std::chrono::steady_clock::now() - start;

    CHECK(elapsed < std::chrono::milliseconds(500));
    CHECK(request.isCancelled());
    CHECK(server->waitClientClosed(std::chrono::seconds(1)));
}

TEST_CASE("a pool of one thread runs the next promise request after a cancelled one") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    Executor executor(thread);

    REQUIRE(dxfg_v4_Executors_newFixedThreadPool(thread, 1, "HistoryEndpointTest", &executor.executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    std::unique_ptr<HttpServer> silentServer(HttpServer::silent());
    Builder silentBuilder(thread, silentServer->address());

    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withExecutor(thread, silentBuilder.builder, executor.executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    PromiseRequest stalled(thread, silentBuilder.builder);

    REQUIRE(silentServer->waitRequest(std::chrono::seconds(5)));
    REQUIRE(dxfg_v4_Promise_cancel(thread, stalled.base()) == DXFG_EXECUTE_SUCCESSFULLY);

    std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_CANDLES));
    Builder builder(thread, server->address());

    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withExecutor(thread, builder.builder, executor.executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    PromiseRequest request(thread, builder.builder);

    // The only thread of the pool is free again only if the cancel ended the first request.
    CHECK_MESSAGE(dxfg_v4_Promise_awaitWithTimeout(thread, request.base(), 5000) == DXFG_EXECUTE_SUCCESSFULLY,
                  takeExceptionText(thread));
    CHECK(request.resultSize() == 2);
    CHECK(silentServer->waitClientClosed(std::chrono::seconds(1)));
}

TEST_CASE("a NULL executor selects the default pool") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_CANDLES));
    Builder builder(thread, server->address());

    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withExecutor(thread, builder.builder, nullptr) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    PromiseRequest request(thread, builder.builder);

    CHECK_MESSAGE(dxfg_v4_Promise_awaitWithTimeout(thread, request.base(), 5000) == DXFG_EXECUTE_SUCCESSFULLY,
                  takeExceptionText(thread));
    CHECK(request.resultSize() == 2);
}

TEST_CASE("an executor on a queue runs a promise request when its tasks are processed") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    Executor executor(thread);

    REQUIRE(dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_new(thread, &executor.executor) == DXFG_EXECUTE_SUCCESSFULLY);

    std::unique_ptr<HttpServer> server(HttpServer::answering(TWO_CANDLES));
    Builder builder(thread, server->address());

    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_withExecutor(thread, builder.builder, executor.executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    PromiseRequest request(thread, builder.builder);

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    CHECK_FALSE(request.isDone());
    CHECK(server->requestLine().empty());

    // The task runs the request on this thread and completes the promise before the call returns.
    REQUIRE(dxfg_v4_ExecutorBaseOnConcurrentLinkedQueue_processAllPendingTasks(thread, executor.executor) ==
            DXFG_EXECUTE_SUCCESSFULLY);

    CHECK(request.isDone());
    CHECK(request.resultSize() == 2);
}

TEST_CASE("NULL arguments fail the promise request and the executor setter without a crash") {
    auto *thread = isolateThread();

    REQUIRE(thread != nullptr);

    dxfg_v4_history_endpoint_builder_t *builder = nullptr;
    dxfg_v4_history_endpoint_t *endpoint = nullptr;

    REQUIRE(dxfg_v4_HistoryEndpoint_newBuilder(thread, &builder) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_HistoryEndpoint_Builder_build(thread, builder, &endpoint) == DXFG_EXECUTE_SUCCESSFULLY);

    dxfg_string_symbol_t symbol{{STRING}, "AAPL{=d}"};
    dxfg_v4_promise_events_t *promise = nullptr;

    CHECK(dxfg_v4_HistoryEndpoint_getTimeSeriesPromise(thread, endpoint, DXFG_EVENT_CANDLE, &symbol.supper, FROM, TO,
                                                       nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);
    CHECK(dxfg_v4_HistoryEndpoint_getTimeSeriesPromise(thread, nullptr, DXFG_EVENT_CANDLE, &symbol.supper, FROM, TO,
                                                       &promise) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);
    CHECK(dxfg_v4_HistoryEndpoint_getTimeSeriesPromise(thread, endpoint, DXFG_EVENT_CANDLE, nullptr, FROM, TO,
                                                       &promise) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);
    CHECK(promise == nullptr);
    CHECK(dxfg_v4_HistoryEndpoint_Builder_withExecutor(thread, nullptr, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(takeExceptionText(thread).find("IllegalArgumentException") != std::string::npos);

    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler) == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dxfg_v4_JavaObjectHandler_release(thread, &builder->handler) == DXFG_EXECUTE_SUCCESSFULLY);
}

// The shutdown cannot be undone for an isolate, so the case runs in a process of its own with an isolate of its own
// (the test suite "TearDown", see CMakeLists.txt).
TEST_CASE("dxfg_v4_system_shutdown cancels a promise request in flight and the isolate tears down" *
          doctest::test_suite("TearDown")) {
    graal_isolate_t *isolate = nullptr;
    graal_isolatethread_t *thread = nullptr;

    REQUIRE(graal_create_isolate(nullptr, &isolate, &thread) == 0);

    std::unique_ptr<HttpServer> server(HttpServer::silent());

    {
        Builder builder(thread, server->address());
        PromiseRequest request(thread, builder.builder);

        REQUIRE(server->waitRequest(std::chrono::seconds(5)));
        REQUIRE(dxfg_v4_system_shutdown(thread) == DXFG_EXECUTE_SUCCESSFULLY);

        CHECK(request.isCancelled());
        CHECK(server->waitClientClosed(std::chrono::seconds(1)));
    }

    // The threads of the default pool, and any thread that the socket I/O of the requests starts, must not keep the
    // isolate alive. A thread blocked in graal_tear_down_isolate() cannot be joined, so a watchdog ends the process if
    // it hangs.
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
