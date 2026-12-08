// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The login handlers through the C API (dxfg_v4_LoginHandler_new()): a feed endpoint connects with
// `[login=callback:<name>]` to a publisher endpoint on a free loopback port that requires a login (`auth=user:<password>`)
// and gets the quotes once its handler answered the login request of the server, inside the call of the function or
// later from another thread. The current token of the handler is sent without a call when it is new and replaced with
// dxfg_v4_LoginHandler_setToken() before a reconnect; a late or stale answer does not revert a newer token; a released
// handler is not called again. An unknown name fails the connect, a name is unique while its handler lives.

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

#include "Hub.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace dxfg {
namespace test {

namespace {

constexpr auto TIMEOUT = std::chrono::seconds(20);
// How long a check waits for something that must not happen.
constexpr auto QUIET_TIME = std::chrono::seconds(2);
constexpr const char *USER = "user";
constexpr const char *PASSWORD = "secret";
constexpr const char *NEW_PASSWORD = "renewed";
constexpr const char *WRONG_PASSWORD = "wrong";
constexpr const char *SYMBOL = "LOGIN-TEST";

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket INVALID_NATIVE_SOCKET = INVALID_SOCKET;
using SocketAddressLength = int;
#else
using NativeSocket = int;
constexpr NativeSocket INVALID_NATIVE_SOCKET = -1;
using SocketAddressLength = socklen_t;
#endif

// Returns a free port: binds port 0 of the wildcard address, reads the port the OS picked and closes the socket. The
// servers of the tests listen on the wildcard address (":port"), so the port must be free on every local address: a
// port free on the loopback only can be held on another address by a socket of another user, and on macOS the bind of
// the wildcard address then fails with EADDRINUSE.
std::uint16_t findFreeLoopbackPort() {
#ifdef _WIN32
    WSADATA wsaData{};

    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        throw std::runtime_error("findFreeLoopbackPort: WSAStartup failed");
    }
#endif

    const NativeSocket s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = 0; // the OS picks a free port

    SocketAddressLength length = sizeof(address);
    const bool isBound = s != INVALID_NATIVE_SOCKET &&
                         bind(s, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0 &&
                         getsockname(s, reinterpret_cast<sockaddr *>(&address), &length) == 0;

#ifdef _WIN32
    if (s != INVALID_NATIVE_SOCKET) {
        closesocket(s);
    }

    WSACleanup();
#else
    if (s != INVALID_NATIVE_SOCKET) {
        close(s);
    }
#endif

    if (!isBound) {
        throw std::runtime_error("findFreeLoopbackPort: socket() or bind() failed");
    }

    return ntohs(address.sin_port);
}

Isolate &isolate() {
    static Isolate instance;

    return instance;
}

// Waits until the condition holds or the time passes; returns the last result of the condition.
template <typename Duration> bool waitFor(const std::function<bool()> &condition, Duration time) {
    const auto deadline = std::chrono::steady_clock::now() + time;

    while (!condition()) {
        if (std::chrono::steady_clock::now() > deadline) {
            return false;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    return true;
}

bool waitFor(const std::function<bool()> &condition) {
    return waitFor(condition, TIMEOUT);
}

// Takes the exception of the calling thread: the class names and the messages of it and its causes.
std::string takeExceptionText(graal_isolatethread_t *thread) {
    dxfg_v4_exception_t *exception = nullptr;

    if (dxfg_v4_get_and_clear_thread_exception(thread, &exception) != 0 || exception == nullptr) {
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

// A token of the user with the password, released at the end.
struct Token {
    graal_isolatethread_t *thread;
    dxfg_v4_auth_token_t *token = nullptr;

    Token(graal_isolatethread_t *thread, const char *password) : thread(thread) {
        REQUIRE(dxfg_v4_AuthToken_createBasicTokenWithUserAndPassword(thread, USER, password, &token) ==
                DXFG_EXECUTE_SUCCESSFULLY);
    }

    Token(const Token &) = delete;
    Token &operator=(const Token &) = delete;

    ~Token() {
        dxfg_v4_JavaObjectHandler_release(thread, &token->handler);
    }
};

// Answers the request with a token of the user with the password.
int32_t complete(graal_isolatethread_t *thread, dxfg_v4_login_request_t *request, const char *password) {
    dxfg_v4_auth_token_t *token = nullptr;

    if (dxfg_v4_AuthToken_createBasicTokenWithUserAndPassword(thread, USER, password, &token) != 0) {
        return DXFG_EXECUTE_FAIL;
    }

    const int32_t result = dxfg_v4_LoginRequest_complete(thread, request, token);

    dxfg_v4_JavaObjectHandler_release(thread, &token->handler);

    return result;
}

// All the calls of the login functions of the process, counted before the user data is touched: a call after the
// release of its handler would show here even if its user data is freed.
std::atomic<int> allLoginCalls{0};

// The calls of a login function: the reasons and the threads. The answer runs in the call; without an answer the
// request is stored for the test, which answers it and releases it.
class LoginCalls {
    using Answer = std::function<void(graal_isolatethread_t *, dxfg_v4_login_request_t *)>;

    std::mutex mutex_{};
    std::vector<std::string> reasons_{};
    std::vector<std::thread::id> threads_{};
    std::vector<dxfg_v4_login_request_t *> stored_{};
    Answer answer_{};

  public:
    explicit LoginCalls(Answer answer = {}) : answer_(std::move(answer)) {
    }

    LoginCalls(const LoginCalls &) = delete;
    LoginCalls &operator=(const LoginCalls &) = delete;

    ~LoginCalls() {
        for (auto *request : stored_) {
            dxfg_v4_JavaObjectHandler_release(isolate().thread, &request->handler);
        }
    }

    static void onLogin(graal_isolatethread_t *thread, dxfg_v4_login_request_t *request, const char *reason,
                        void *userData) {
        ++allLoginCalls;

        auto *calls = static_cast<LoginCalls *>(userData);
        Answer answer;

        {
            std::lock_guard<std::mutex> lock(calls->mutex_);

            calls->reasons_.emplace_back(reason != nullptr ? reason : "<null>");
            calls->threads_.push_back(std::this_thread::get_id());
            answer = calls->answer_;

            if (!answer) {
                calls->stored_.push_back(request);
            }
        }

        if (answer) {
            answer(thread, request);
            dxfg_v4_JavaObjectHandler_release(thread, &request->handler);
        }
    }

    std::size_t count() {
        std::lock_guard<std::mutex> lock(mutex_);

        return reasons_.size();
    }

    std::string reason(std::size_t index) {
        std::lock_guard<std::mutex> lock(mutex_);

        return index < reasons_.size() ? reasons_[index] : "<no call>";
    }

    std::thread::id threadOf(std::size_t index) {
        std::lock_guard<std::mutex> lock(mutex_);

        return index < threads_.size() ? threads_[index] : std::thread::id{};
    }

    // The oldest stored request, which the caller answers and releases.
    dxfg_v4_login_request_t *take() {
        std::lock_guard<std::mutex> lock(mutex_);

        if (stored_.empty()) {
            return nullptr;
        }

        auto *request = stored_.front();

        stored_.erase(stored_.begin());

        return request;
    }

    void setAnswer(Answer answer) {
        std::lock_guard<std::mutex> lock(mutex_);

        answer_ = std::move(answer);
    }
};

// The answer with a token of the user with the password.
std::function<void(graal_isolatethread_t *, dxfg_v4_login_request_t *)> answerWith(const char *password) {
    return [password](graal_isolatethread_t *thread, dxfg_v4_login_request_t *request) {
        CHECK(complete(thread, request, password) == DXFG_EXECUTE_SUCCESSFULLY);
    };
}

// A login handler, released at the end (or earlier).
struct LoginHandler {
    graal_isolatethread_t *thread;
    dxfg_v4_login_handler_t *handler = nullptr;

    LoginHandler(graal_isolatethread_t *thread, const char *name, LoginCalls &calls,
                 dxfg_v4_auth_token_t *initialToken = nullptr)
        : thread(thread) {
        REQUIRE(dxfg_v4_LoginHandler_new(thread, name, initialToken, &LoginCalls::onLogin, &calls, &handler) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(handler != nullptr);
    }

    LoginHandler(const LoginHandler &) = delete;
    LoginHandler &operator=(const LoginHandler &) = delete;

    ~LoginHandler() {
        release();
    }

    void release() {
        if (handler != nullptr) {
            CHECK(dxfg_v4_JavaObjectHandler_release(thread, &handler->handler) == DXFG_EXECUTE_SUCCESSFULLY);
            handler = nullptr;
        }
    }

    int32_t setToken(dxfg_v4_auth_token_t *token) const {
        return dxfg_v4_LoginHandler_setToken(thread, handler, token);
    }
};

// A publisher endpoint on the port that requires a login of the user with the password; closed and released at the
// end.
struct Server {
    graal_isolatethread_t *thread;
    dxfg_v4_endpoint_t *endpoint = nullptr;
    dxfg_v4_publisher_t *publisher = nullptr;
    dxfg_v4_quote_t quote{};

    Server(graal_isolatethread_t *thread, std::uint16_t port, const char *password) : thread(thread) {
        const std::string address = ":" + std::to_string(port) + "[auth=" + USER + ":" + password + "]";

        REQUIRE(dxfg_v4_DXEndpoint_createWithRole(thread, DXFG_ENDPOINT_ROLE_PUBLISHER, &endpoint) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXEndpoint_getPublisher(thread, endpoint, &publisher) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXEndpoint_connect(thread, endpoint, address.c_str()) == DXFG_EXECUTE_SUCCESSFULLY);

        quote.market_event.event_type.clazz = DXFG_EVENT_QUOTE;
        quote.market_event.event_symbol = SYMBOL;
    }

    Server(const Server &) = delete;
    Server &operator=(const Server &) = delete;

    ~Server() {
        dxfg_v4_JavaObjectHandler_release(thread, &publisher->handler);
        // The port is free for the next server once the endpoint has terminated.
        dxfg_v4_DXEndpoint_closeAndAwaitTermination(thread, endpoint);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }

    void publish() {
        quote.bid_price += 1.0;

        dxfg_v4_event_type_t *events[] = {&quote.market_event.event_type};
        dxfg_v4_event_type_list list{1, events};

        dxfg_v4_DXPublisher_publishEvents(thread, publisher, &list);
    }
};

// Replaces the server with a new one on the same port, so the client connects again. The tests use it rather than
// dxfg_v4_DXEndpoint_reconnect() when the client sends a token that the server already accepted: the basic realm of
// QDS 3.359 (`auth=user:password`) keeps one session per token and closes it with the first connection, so the server
// closes every later connection with that token at once.
void restart(std::unique_ptr<Server> &server, std::uint16_t port, const char *password) {
    graal_isolatethread_t *thread = server->thread;

    server.reset();
    server = std::make_unique<Server>(thread, port, password);
}

// A feed endpoint subscribed to the quotes of the symbol, counting them; closed and released at the end.
struct Client {
    graal_isolatethread_t *thread;
    dxfg_v4_endpoint_t *endpoint = nullptr;
    dxfg_v4_feed_t *feed = nullptr;
    dxfg_v4_subscription_t *subscription = nullptr;
    dxfg_v4_feed_event_listener_t *listener = nullptr;
    std::atomic<int> events{0};

    explicit Client(graal_isolatethread_t *thread) : thread(thread) {
        dxfg_v4_string_symbol_t symbol{{STRING}, SYMBOL};

        REQUIRE(dxfg_v4_DXEndpoint_createWithRole(thread, DXFG_ENDPOINT_ROLE_FEED, &endpoint) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXEndpoint_getFeed(thread, endpoint, &feed) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXFeed_createSubscription(thread, feed, DXFG_EVENT_QUOTE, &subscription) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXFeedEventListener_new(thread, &onEvents, this, &listener) == DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXFeedSubscription_addEventListener(thread, subscription, listener) ==
                DXFG_EXECUTE_SUCCESSFULLY);
        REQUIRE(dxfg_v4_DXFeedSubscription_addSymbol(thread, subscription, &symbol.supper) ==
                DXFG_EXECUTE_SUCCESSFULLY);
    }

    Client(const Client &) = delete;
    Client &operator=(const Client &) = delete;

    ~Client() {
        dxfg_v4_DXEndpoint_close(thread, endpoint);
        dxfg_v4_DXFeedSubscription_close(thread, subscription);
        dxfg_v4_JavaObjectHandler_release(thread, &listener->handler);
        dxfg_v4_JavaObjectHandler_release(thread, &subscription->handler);
        dxfg_v4_JavaObjectHandler_release(thread, &feed->handler);
        dxfg_v4_JavaObjectHandler_release(thread, &endpoint->handler);
    }

    static std::string address(std::uint16_t port, const std::string &name) {
        return "localhost:" + std::to_string(port) + "[login=callback:" + name + ",reconnectDelay=100]";
    }

    int32_t connect(std::uint16_t port, const std::string &name) const {
        return dxfg_v4_DXEndpoint_connect(thread, endpoint, address(port, name).c_str());
    }

    int32_t reconnect() const {
        return dxfg_v4_DXEndpoint_reconnect(thread, endpoint);
    }

    static void onEvents(graal_isolatethread_t *, dxfg_v4_event_type_list *, void *userData) {
        ++static_cast<Client *>(userData)->events;
    }
};

// Publishes quotes until the client gets one, within the time.
template <typename Duration> bool dataFlows(Server &server, Client &client, Duration time) {
    const int before = client.events;

    return waitFor(
        [&] {
            server.publish();

            return client.events > before;
        },
        time);
}

bool dataFlows(Server &server, Client &client) {
    return dataFlows(server, client, TIMEOUT);
}

bool startsWith(const std::string &text, const std::string &prefix) {
    return text.rfind(prefix, 0) == 0;
}

bool contains(const std::string &text, const std::string &part) {
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("A handler without a token answers the login request in its call, then the data flows") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls(answerWith(PASSWORD));
    LoginHandler handler(thread, "inside-the-call", calls);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "inside-the-call") == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dataFlows(server, client));
    CHECK(calls.count() == 1);
    MESSAGE("the reason of the first login request: " << calls.reason(0));
    CHECK(startsWith(calls.reason(0), "LOGIN"));
    CHECK(calls.threadOf(0) != std::this_thread::get_id());
}

TEST_CASE("Another thread answers the login request later") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls;
    LoginHandler handler(thread, "later", calls);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "later") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));

    auto *request = calls.take();
    REQUIRE(request != nullptr);

    std::thread::id completingThread{};
    Attached answering(isolate().isolate, [&](graal_isolatethread_t *attached) {
        completingThread = std::this_thread::get_id();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));

        const int32_t result = complete(attached, request, PASSWORD);

        dxfg_v4_JavaObjectHandler_release(attached, &request->handler);

        return result;
    });

    CHECK(answering.join() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dataFlows(server, client));
    CHECK(calls.count() == 1);
    CHECK(completingThread != calls.threadOf(0));
}

TEST_CASE("A handler with an initial token is not called") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    Token token(thread, PASSWORD);
    LoginCalls calls;
    LoginHandler handler(thread, "initial-token", calls, token.token);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "initial-token") == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dataFlows(server, client));
    CHECK(calls.count() == 0);
}

TEST_CASE("A rejected token leads to a second call with the reason of the server") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    std::atomic<int> answers{0};
    LoginCalls calls([&answers](graal_isolatethread_t *thread, dxfg_v4_login_request_t *request) {
        CHECK(complete(thread, request, answers++ == 0 ? WRONG_PASSWORD : PASSWORD) == DXFG_EXECUTE_SUCCESSFULLY);
    });
    LoginHandler handler(thread, "wrong-then-right", calls);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "wrong-then-right") == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dataFlows(server, client));
    CHECK(calls.count() == 2);
    MESSAGE("the reason after the wrong token: " << calls.reason(1));
    CHECK(contains(calls.reason(1), "Access denied"));
}

TEST_CASE("A token replaced before the server changes its password is sent at the reconnect without a call") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls(answerWith(PASSWORD));
    LoginHandler handler(thread, "replaced", calls);
    auto server = std::make_unique<Server>(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "replaced") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dataFlows(*server, client));
    REQUIRE(calls.count() == 1);

    Token renewed(thread, NEW_PASSWORD);
    CHECK(handler.setToken(renewed.token) == DXFG_EXECUTE_SUCCESSFULLY);

    // The live connection keeps working with the old token.
    CHECK(dataFlows(*server, client));

    server.reset();
    server = std::make_unique<Server>(thread, port, NEW_PASSWORD);

    CHECK(dataFlows(*server, client));
    CHECK(calls.count() == 1);
}

TEST_CASE("A failed request leaves the connection without data until a token and a reconnect") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls([](graal_isolatethread_t *thread, dxfg_v4_login_request_t *request) {
        CHECK(dxfg_v4_LoginRequest_fail(thread, request, "no token for the test") == DXFG_EXECUTE_SUCCESSFULLY);
    });
    LoginHandler handler(thread, "failed", calls);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "failed") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));
    CHECK_FALSE(dataFlows(server, client, QUIET_TIME));

    Token token(thread, PASSWORD);
    CHECK(handler.setToken(token.token) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(client.reconnect() == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(dataFlows(server, client));
    CHECK(calls.count() == 1);

    // A NULL message is allowed.
    LoginCalls nullMessageCalls([](graal_isolatethread_t *thread, dxfg_v4_login_request_t *request) {
        CHECK(dxfg_v4_LoginRequest_fail(thread, request, nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    });
    LoginHandler nullMessageHandler(thread, "failed-without-message", nullMessageCalls);
    Client nullMessageClient(thread);

    REQUIRE(nullMessageClient.connect(port, "failed-without-message") == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(waitFor([&] { return nullMessageCalls.count() == 1; }));
}

TEST_CASE("A NULL token is an error that leaves the request unanswered") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls;
    LoginHandler handler(thread, "null-token", calls);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "null-token") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));

    auto *request = calls.take();
    REQUIRE(request != nullptr);

    CHECK(dxfg_v4_LoginRequest_complete(thread, request, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    CHECK(dxfg_v4_LoginRequest_complete(thread, nullptr, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    CHECK(dxfg_v4_LoginRequest_fail(thread, nullptr, "x") == DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    CHECK(dxfg_v4_LoginHandler_setToken(thread, nullptr, nullptr) == DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));

    CHECK(complete(thread, request, PASSWORD) == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);
    CHECK(dataFlows(server, client));
    CHECK(calls.count() == 1);
}

TEST_CASE("A released handler is not called again and its user data can be freed") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    auto calls = std::make_unique<LoginCalls>(answerWith(PASSWORD));
    LoginHandler handler(thread, "released", *calls);
    auto server = std::make_unique<Server>(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "released") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dataFlows(*server, client));
    REQUIRE(calls->count() == 1);

    handler.release();
    calls.reset();

    const int before = allLoginCalls;

    // The new server rejects the token that the connection keeps, so it asks the released handler for a login.
    server.reset();
    server = std::make_unique<Server>(thread, port, NEW_PASSWORD);

    CHECK_FALSE(dataFlows(*server, client, QUIET_TIME));
    CHECK(allLoginCalls == before);
}

TEST_CASE("The release fails a pending request, so a later answer does not log the connection in") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls;
    LoginHandler handler(thread, "released-pending", calls);
    Server server(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "released-pending") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));

    auto *request = calls.take();
    REQUIRE(request != nullptr);

    handler.release();

    const int before = allLoginCalls;

    // The request already failed: the answer is accepted, but the connection does not get it.
    CHECK(complete(thread, request, PASSWORD) == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);

    CHECK_FALSE(dataFlows(server, client, QUIET_TIME));
    CHECK(allLoginCalls == before);
}

TEST_CASE("An answer after the connection closed sets the token for the next connection") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls;
    LoginHandler handler(thread, "late", calls);
    auto server = std::make_unique<Server>(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "late") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));

    auto *request = calls.take();
    REQUIRE(request != nullptr);

    server.reset();
    CHECK(complete(thread, request, PASSWORD) == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);

    server = std::make_unique<Server>(thread, port, PASSWORD);

    CHECK(dataFlows(*server, client));
    CHECK(calls.count() == 1);
}

TEST_CASE("An answer to a request made before a replacement does not revert the token") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls;
    LoginHandler handler(thread, "stale", calls);
    auto server = std::make_unique<Server>(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "stale") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));

    auto *request = calls.take();
    REQUIRE(request != nullptr);

    Token token(thread, PASSWORD);
    CHECK(handler.setToken(token.token) == DXFG_EXECUTE_SUCCESSFULLY);

    // The connection sends the stale token, the server rejects it, the connection sends the current one.
    CHECK(complete(thread, request, WRONG_PASSWORD) == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);
    CHECK(dataFlows(*server, client));

    // The next connection sends the current token without a call (to a new server, see restart()).
    restart(server, port, PASSWORD);
    CHECK(dataFlows(*server, client));
    CHECK(calls.count() == 1);
}

TEST_CASE("A cleared token leads to a call at the next connection") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    Token token(thread, PASSWORD);
    LoginCalls calls(answerWith(PASSWORD));
    LoginHandler handler(thread, "cleared", calls, token.token);
    auto server = std::make_unique<Server>(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "cleared") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(dataFlows(*server, client));
    REQUIRE(calls.count() == 0);

    CHECK(handler.setToken(nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    restart(server, port, PASSWORD);
    CHECK(dataFlows(*server, client));
    REQUIRE(calls.count() == 1);
    CHECK(startsWith(calls.reason(0), "LOGIN"));
}

TEST_CASE("An answer to a request made before a clear does not bring a token back") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    const auto port = findFreeLoopbackPort();
    LoginCalls calls;
    LoginHandler handler(thread, "cleared-before-answer", calls);
    auto server = std::make_unique<Server>(thread, port, PASSWORD);
    Client client(thread);

    REQUIRE(client.connect(port, "cleared-before-answer") == DXFG_EXECUTE_SUCCESSFULLY);
    REQUIRE(waitFor([&] { return calls.count() == 1; }));

    auto *request = calls.take();
    REQUIRE(request != nullptr);

    CHECK(handler.setToken(nullptr) == DXFG_EXECUTE_SUCCESSFULLY);
    CHECK(complete(thread, request, PASSWORD) == DXFG_EXECUTE_SUCCESSFULLY);
    dxfg_v4_JavaObjectHandler_release(thread, &request->handler);

    // The answer goes to its connection, but the handler keeps no token.
    CHECK(dataFlows(*server, client));

    calls.setAnswer(answerWith(PASSWORD));
    restart(server, port, PASSWORD);
    CHECK(dataFlows(*server, client));
    CHECK(calls.count() == 2);
}

TEST_CASE("A connect with the name of no handler fails and names it") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    Client client(thread);

    CHECK(client.connect(findFreeLoopbackPort(), "missing-handler") == DXFG_EXECUTE_FAIL);

    const std::string exception = takeExceptionText(thread);

    MESSAGE("the exception of the connect: " << exception);
    CHECK(contains(exception, "missing-handler"));
}

TEST_CASE("A name is unique while its handler lives and must fit an address") {
    const auto thread = isolate().thread;
    REQUIRE(thread != nullptr);

    LoginCalls calls;
    dxfg_v4_login_handler_t *second = nullptr;

    {
        LoginHandler first(thread, "unique", calls);

        CHECK(dxfg_v4_LoginHandler_new(thread, "unique", nullptr, &LoginCalls::onLogin, &calls, &second) ==
              DXFG_EXECUTE_FAIL);
        CHECK(contains(takeExceptionText(thread), "unique"));
        CHECK(second == nullptr);
    }

    LoginHandler again(thread, "unique", calls);

    for (const char *name : {"", "with space", "a[b", "a]b", "a(b", "a)b", "a,b"}) {
        CAPTURE(name);
        CHECK(dxfg_v4_LoginHandler_new(thread, name, nullptr, &LoginCalls::onLogin, &calls, &second) ==
              DXFG_EXECUTE_FAIL);
        CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    }

    CHECK(dxfg_v4_LoginHandler_new(thread, nullptr, nullptr, &LoginCalls::onLogin, &calls, &second) ==
          DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    CHECK(dxfg_v4_LoginHandler_new(thread, "no-function", nullptr, nullptr, &calls, &second) == DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    CHECK(dxfg_v4_LoginHandler_new(thread, "no-output", nullptr, &LoginCalls::onLogin, &calls, nullptr) ==
          DXFG_EXECUTE_FAIL);
    CHECK(contains(takeExceptionText(thread), "java.lang.IllegalArgumentException"));
    CHECK(second == nullptr);

    // A failed creation registers no name.
    LoginHandler noFunction(thread, "no-function", calls);
}

} // namespace test
} // namespace dxfg
