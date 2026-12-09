// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// The sockets of the network parts (net_socket.hpp): the forms of an address, a connection over the loopback with big
// transfers, the time outs, and the calls that another thread wakes with shutdown(). The cases use the loopback only.

#include <doctest.h>

#include "net_socket.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace dxfg::tape::test {

#ifndef DXFG_TAPE_NO_NETWORK

namespace {

using Clock = std::chrono::steady_clock;

// Long enough for a loaded machine, short enough to fail a hang: the limit of every wait of these cases.
constexpr std::int32_t LIMIT_MILLIS = 20000;

std::int64_t millisSince(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

void sleepMillis(int millis) {
    std::this_thread::sleep_for(std::chrono::milliseconds(millis));
}

// A connection over the loopback: the listener, the end that connected and the end that was accepted.
struct Pair {
    NetSocket listener;
    NetSocket client;
    NetSocket server;

    bool open() {
        Error error;

        if (!listener.listen("127.0.0.1:0", error)) {
            MESSAGE("listen: " << error.message);
            return false;
        }

        const std::string address = "127.0.0.1:" + std::to_string(listener.port());

        if (!client.connect(address.c_str(), LIMIT_MILLIS, error)) {
            MESSAGE("connect: " << error.message);
            return false;
        }

        if (listener.accept(server, LIMIT_MILLIS, error) != NetResult::OK) {
            MESSAGE("accept: " << error.message);
            return false;
        }

        return true;
    }
};

std::vector<std::uint8_t> pattern(std::size_t size, std::uint32_t seed) {
    std::vector<std::uint8_t> bytes(size);
    std::uint32_t state = seed;

    for (std::uint8_t &value : bytes) {
        state = state * 1664525u + 1013904223u;
        value = static_cast<std::uint8_t>(state >> 24);
    }

    return bytes;
}

// Reads exactly size bytes; false when the socket ends before.
bool receiveAll(NetSocket &socket, std::vector<std::uint8_t> &bytes, std::size_t size) {
    bytes.clear();
    bytes.reserve(size);
    std::vector<std::uint8_t> chunk(64 * 1024);

    while (bytes.size() < size) {
        std::size_t received = 0;
        Error error;

        if (socket.receive(chunk.data(), chunk.size(), received, LIMIT_MILLIS, error) != NetResult::OK) {
            MESSAGE("receive: " << error.message);
            return false;
        }

        bytes.insert(bytes.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(received));
    }

    return true;
}

// Waits until a flag is set by another thread; false after the limit.
bool waitFlag(const std::atomic<bool> &flag, int millis) {
    const Clock::time_point start = Clock::now();

    while (!flag.load() && millisSince(start) < millis) {
        sleepMillis(5);
    }

    return flag.load();
}

#    ifndef _WIN32
volatile std::sig_atomic_t pipeSignals = 0;

extern "C" void countPipeSignal(int) {
    pipeSignals = pipeSignals + 1;
}
#    endif

} // namespace

TEST_CASE("net: the forms of an address") {
    NetAddress address;
    Error error;

    SUBCASE("host:port") {
        REQUIRE(NetAddress::parse("example.org:7400", true, address, error));
        CHECK(std::string(address.host) == "example.org");
        CHECK(address.port == 7400);
        REQUIRE(NetAddress::parse("127.0.0.1:1", true, address, error));
        CHECK(std::string(address.host) == "127.0.0.1");
        CHECK(address.port == 1);
        REQUIRE(NetAddress::parse("host:65535", true, address, error));
        CHECK(address.port == 65535);
    }

    SUBCASE(":port listens on all the interfaces") {
        REQUIRE(NetAddress::parse(":7400", false, address, error));
        CHECK(std::string(address.host).empty());
        CHECK(address.port == 7400);
        REQUIRE(NetAddress::parse(":0", false, address, error));
        CHECK(address.port == 0);
        REQUIRE(NetAddress::parse("localhost:0", false, address, error));
        CHECK(std::string(address.host) == "localhost");
    }

    SUBCASE("an IPv6 address in brackets") {
        REQUIRE(NetAddress::parse("[::1]:7400", true, address, error));
        CHECK(std::string(address.host) == "::1");
        CHECK(address.port == 7400);
    }

    SUBCASE("a bad address fails with a message") {
        const char *const bad[] = {
            "host",           // no port
            "host:",          // an empty port
            ":abc",           // not a number
            ":70000",         // too big
            "host:70000",     //
            "host:-1",        // a sign
            "host:12x",       // a trailing symbol
            "host:99999999999999999999", // overflow of the number
            "",               // empty
            "[::1]",          // brackets without a port
            "[::1]7400",      // brackets without a colon
            "[host]:7400",    // brackets around a name
            "[]:7400",        // empty brackets
            "::1:7400",       // an IPv6 address without brackets
            "a:b:7400",       // more than one colon
        };

        for (const char *text : bad) {
            CAPTURE(text);
            error.clear();
            CHECK_FALSE(NetAddress::parse(text, false, address, error));
            CHECK(error.code != 0);
            CHECK(std::strlen(error.message) > 0);
        }
    }

    SUBCASE("connect needs a host and a port") {
        const char *const bad[] = {":7400", "host:0", "[::1]:0", ""};

        for (const char *text : bad) {
            CAPTURE(text);
            error.clear();
            CHECK_FALSE(NetAddress::parse(text, true, address, error));
            CHECK(std::strlen(error.message) > 0);
        }
    }

    SUBCASE("a NULL address and a host that is too long") {
        CHECK_FALSE(NetAddress::parse(nullptr, true, address, error));
        const std::string longHost(NetAddress::HOST_SIZE, 'h');
        CHECK_FALSE(NetAddress::parse((longHost + ":1").c_str(), true, address, error));
        const std::string fits(NetAddress::HOST_SIZE - 1, 'h');
        CHECK(NetAddress::parse((fits + ":1").c_str(), true, address, error));
    }

    SUBCASE("a bad address fails connect and listen without a socket") {
        NetSocket socket;
        CHECK_FALSE(socket.connect("host", 1000, error));
        CHECK(std::strlen(error.message) > 0);
        CHECK_FALSE(socket.isOpen());
        error.clear();
        CHECK_FALSE(socket.listen("host:", error));
        CHECK(std::strlen(error.message) > 0);
        CHECK_FALSE(socket.isOpen());
    }
}

TEST_CASE("net: :0 listens on a free port and reports it") {
    Error error;
    NetSocket listener;
    REQUIRE_MESSAGE(listener.listen(":0", error), error.message);
    CHECK(listener.isOpen());
    CHECK(listener.port() > 0);
    CHECK(listener.port() <= 65535);

    // The port takes clients, by the address of the loopback.
    NetSocket client;
    const std::string address = "127.0.0.1:" + std::to_string(listener.port());
    REQUIRE_MESSAGE(client.connect(address.c_str(), LIMIT_MILLIS, error), error.message);
    NetSocket server;
    CHECK(listener.accept(server, LIMIT_MILLIS, error) == NetResult::OK);
    CHECK(server.isOpen());
    CHECK(server.port() == 0);

    // Another listener of the same port is refused, with a message.
    NetSocket second;
    const std::string again = ":" + std::to_string(listener.port());
    CHECK_FALSE(second.listen(again.c_str(), error));
    CHECK_FALSE(second.isOpen());
    CHECK(std::string(error.message).find("Cannot listen") == 0);

    // Two listeners of port 0 get two ports.
    NetSocket other;
    REQUIRE(other.listen(":0", error));
    CHECK(other.port() != listener.port());
}

TEST_CASE("net: a listener takes an IPv6 address in brackets") {
    Error error;
    NetSocket listener;

    if (!listener.listen("[::1]:0", error)) {
        MESSAGE("No IPv6 on this host: " << error.message);
        return;
    }

    NetSocket client;
    const std::string address = "[::1]:" + std::to_string(listener.port());
    REQUIRE_MESSAGE(client.connect(address.c_str(), LIMIT_MILLIS, error), error.message);
    NetSocket server;
    REQUIRE(listener.accept(server, LIMIT_MILLIS, error) == NetResult::OK);
    CHECK(client.send("ab", 2, LIMIT_MILLIS, error) == NetResult::OK);
    char buffer[8];
    std::size_t received = 0;
    CHECK(server.receive(buffer, sizeof(buffer), received, LIMIT_MILLIS, error) == NetResult::OK);
    CHECK(received == 2);
}

TEST_CASE("net: 1 MiB goes over the loopback intact") {
    Pair pair;
    REQUIRE(pair.open());
    const std::vector<std::uint8_t> sent = pattern(1024 * 1024, 1);
    std::atomic<int> sendResult{-1};

    std::thread sender([&] {
        Error error;
        sendResult = static_cast<int>(pair.client.send(sent.data(), sent.size(), LIMIT_MILLIS, error));
    });

    std::vector<std::uint8_t> got;
    const bool complete = receiveAll(pair.server, got, sent.size());
    sender.join();
    CHECK(sendResult.load() == static_cast<int>(NetResult::OK));
    REQUIRE(complete);
    CHECK(got == sent);
}

TEST_CASE("net: both directions work at the same time") {
    Pair pair;
    REQUIRE(pair.open());
    const std::vector<std::uint8_t> toServer = pattern(3 * 1024 * 1024 + 17, 2);
    const std::vector<std::uint8_t> toClient = pattern(2 * 1024 * 1024 + 5, 3);
    std::atomic<int> results{0};
    std::vector<std::uint8_t> serverGot;
    std::vector<std::uint8_t> clientGot;
    bool serverComplete = false;
    bool clientComplete = false;

    std::thread clientSender([&] {
        Error error;
        results += pair.client.send(toServer.data(), toServer.size(), LIMIT_MILLIS, error) == NetResult::OK ? 1 : 0;
    });
    std::thread serverSender([&] {
        Error error;
        results += pair.server.send(toClient.data(), toClient.size(), LIMIT_MILLIS, error) == NetResult::OK ? 1 : 0;
    });
    std::thread serverReceiver([&] { serverComplete = receiveAll(pair.server, serverGot, toServer.size()); });
    clientComplete = receiveAll(pair.client, clientGot, toClient.size());
    clientSender.join();
    serverSender.join();
    serverReceiver.join();
    CHECK(results.load() == 2);
    REQUIRE(serverComplete);
    REQUIRE(clientComplete);
    CHECK(serverGot == toServer);
    CHECK(clientGot == toClient);
}

TEST_CASE("net: an empty send is done at once") {
    Pair pair;
    REQUIRE(pair.open());
    Error error;
    CHECK(pair.client.send(nullptr, 0, 0, error) == NetResult::OK);
}

TEST_CASE("net: connect to a closed port fails without a hang") {
    Error error;
    int port = 0;

    {
        // A port that was free a moment ago.
        NetSocket listener;
        REQUIRE(listener.listen("127.0.0.1:0", error));
        port = listener.port();
    }

    NetSocket client;
    const std::string address = "127.0.0.1:" + std::to_string(port);
    const Clock::time_point start = Clock::now();
    CHECK_FALSE(client.connect(address.c_str(), LIMIT_MILLIS, error));
    CHECK(millisSince(start) < LIMIT_MILLIS);
    CHECK_FALSE(client.isOpen());
    CHECK(std::string(error.message).find("Cannot connect to 127.0.0.1:") == 0);
    MESSAGE(error.message);

    // The socket can connect again after a failure.
    NetSocket listener;
    REQUIRE(listener.listen("127.0.0.1:0", error));
    const std::string good = "127.0.0.1:" + std::to_string(listener.port());
    CHECK_MESSAGE(client.connect(good.c_str(), LIMIT_MILLIS, error), error.message);
}

TEST_CASE("net: connect to a name that is not an address of a host fails with a message") {
    Error error;
    NetSocket client;
    // A name with a symbol that no host name has: the resolver refuses it without a query.
    CHECK_FALSE(client.connect("bad host name:7400", 2000, error));
    CHECK_FALSE(client.isOpen());
    CHECK(std::strlen(error.message) > 0);
}

TEST_CASE("net: the calls of a closed socket and of an open one fail with a message") {
    Error error;
    NetSocket socket;
    char buffer[4];
    std::size_t received = 7;
    CHECK(socket.send("a", 1, 0, error) == NetResult::FAILED);
    CHECK(socket.receive(buffer, sizeof(buffer), received, 0, error) == NetResult::FAILED);
    CHECK(received == 0);
    NetSocket accepted;
    CHECK(socket.accept(accepted, 0, error) == NetResult::FAILED);
    // These never fail: a socket that is not open is closed already.
    socket.shutdown();
    socket.close();
    socket.close();

    Pair pair;
    REQUIRE(pair.open());
    CHECK_FALSE(pair.client.connect("127.0.0.1:1", 100, error));
    CHECK_FALSE(pair.client.listen(":0", error));
    CHECK(pair.client.isOpen());
    CHECK(pair.client.receive(buffer, 0, received, 0, error) == NetResult::FAILED);
    CHECK(pair.listener.accept(pair.client, 0, error) == NetResult::FAILED);

    // A closed socket opens again.
    pair.client.close();
    CHECK_FALSE(pair.client.isOpen());
    const std::string address = "127.0.0.1:" + std::to_string(pair.listener.port());
    CHECK_MESSAGE(pair.client.connect(address.c_str(), LIMIT_MILLIS, error), error.message);
    NetSocket second;
    CHECK(pair.listener.accept(second, LIMIT_MILLIS, error) == NetResult::OK);

    // A shut down socket, once closed, is not shut down any more.
    pair.client.shutdown();
    CHECK(pair.client.send("a", 1, 0, error) == NetResult::CLOSED);
    pair.client.close();
    CHECK_MESSAGE(pair.client.connect(address.c_str(), LIMIT_MILLIS, error), error.message);
    CHECK(pair.client.send("a", 1, LIMIT_MILLIS, error) == NetResult::OK);
}

TEST_CASE("net: a shutdown request is terminal for connect, and close clears it") {
    Error error;
    NetSocket listener;
    // All the interfaces: "localhost" may resolve to several addresses (IPv6 first, then IPv4), and any of them reaches
    // the listener, so a connect that ignores the request would succeed on one of them.
    REQUIRE(listener.listen(":0", error));
    const std::string address = "localhost:" + std::to_string(listener.port());

    NetSocket client;
    client.shutdown();
    CHECK_FALSE(client.connect(address.c_str(), LIMIT_MILLIS, error));
    CHECK_FALSE(client.isOpen());
    CHECK(std::string(error.message).find("shut down") != std::string::npos);

    // Nothing was dialled, and the request still stands for the next call.
    NetSocket accepted;
    CHECK(listener.accept(accepted, 300, error) == NetResult::TIMEOUT);
    CHECK_FALSE(client.connect(address.c_str(), LIMIT_MILLIS, error));
    CHECK_FALSE(client.isOpen());

    // close() clears the request: the socket connects.
    client.close();
    CHECK_MESSAGE(client.connect(address.c_str(), LIMIT_MILLIS, error), error.message);
    CHECK(client.isOpen());
    CHECK(listener.accept(accepted, LIMIT_MILLIS, error) == NetResult::OK);
}

TEST_CASE("net: listen keeps a shutdown request, and close clears it") {
    Error error;
    NetSocket listener;
    listener.shutdown();
    REQUIRE(listener.listen(":0", error));

    // The request made before listen() stands: accept() does not wait.
    NetSocket accepted;
    const Clock::time_point start = Clock::now();
    CHECK(listener.accept(accepted, LIMIT_MILLIS, error) == NetResult::CLOSED);
    CHECK(millisSince(start) < 1000);

    listener.close();
    REQUIRE(listener.listen(":0", error));
    CHECK(listener.accept(accepted, 100, error) == NetResult::TIMEOUT);
}

TEST_CASE("net: a receive time out is not an error, and the socket stays usable") {
    Pair pair;
    REQUIRE(pair.open());
    Error error;
    char buffer[16];
    std::size_t received = 5;

    const Clock::time_point start = Clock::now();
    CHECK(pair.client.receive(buffer, sizeof(buffer), received, 150, error) == NetResult::TIMEOUT);
    const std::int64_t waited = millisSince(start);
    CHECK(received == 0);
    CHECK(waited >= 120);
    CHECK(waited < 5000);

    // Zero does not wait.
    CHECK(pair.client.receive(buffer, sizeof(buffer), received, 0, error) == NetResult::TIMEOUT);

    // The socket works after the time outs.
    REQUIRE(pair.server.send("hello", 5, LIMIT_MILLIS, error) == NetResult::OK);
    REQUIRE(pair.client.receive(buffer, sizeof(buffer), received, LIMIT_MILLIS, error) == NetResult::OK);
    CHECK(received == 5);
    CHECK(std::memcmp(buffer, "hello", 5) == 0);
    CHECK(pair.client.receive(buffer, sizeof(buffer), received, 50, error) == NetResult::TIMEOUT);
}

TEST_CASE("net: accept has a time limit, and shutdown of the listener wakes it") {
    Error error;
    NetSocket listener;
    REQUIRE(listener.listen("127.0.0.1:0", error));
    NetSocket accepted;
    CHECK(listener.accept(accepted, 100, error) == NetResult::TIMEOUT);
    CHECK_FALSE(accepted.isOpen());
    CHECK(listener.accept(accepted, 0, error) == NetResult::TIMEOUT);

    std::atomic<bool> entered{false};
    std::atomic<bool> done{false};
    std::atomic<int> result{-1};
    std::thread waiter([&] {
        Error waiterError;
        NetSocket other;
        entered = true;
        result = static_cast<int>(listener.accept(other, -1, waiterError));
        done = true;
    });
    // The thread is at the call (or a moment from it): a short sleep lets the call block, so that the wake-up of a wait
    // in progress is what the case exercises.
    REQUIRE(waitFlag(entered, LIMIT_MILLIS));
    sleepMillis(100);
    CHECK_FALSE(done.load());
    listener.shutdown();
    CHECK(waitFlag(done, 5000));
    waiter.join();
    CHECK(result.load() == static_cast<int>(NetResult::CLOSED));
}

TEST_CASE("net: shutdown from another thread wakes a blocked receive") {
    Pair pair;
    REQUIRE(pair.open());
    std::atomic<bool> entered{false};
    std::atomic<bool> done{false};
    std::atomic<int> result{-1};
    std::size_t received = 9;
    std::string message;

    std::thread receiver([&] {
        Error error;
        char buffer[16];
        entered = true;
        result = static_cast<int>(pair.client.receive(buffer, sizeof(buffer), received, -1, error));
        message = error.message;
        done = true;
    });
    REQUIRE(waitFlag(entered, LIMIT_MILLIS));
    sleepMillis(100);
    CHECK_FALSE(done.load());
    pair.client.shutdown();
    CHECK(waitFlag(done, 5000));
    receiver.join();
    CHECK(result.load() == static_cast<int>(NetResult::CLOSED));
    CHECK(received == 0);
    CHECK(message.find("shut down") != std::string::npos);

    // A second shutdown does no harm, and the handle is still ours until close().
    pair.client.shutdown();
    CHECK(pair.client.isOpen());
    pair.client.close();
    CHECK_FALSE(pair.client.isOpen());
}

TEST_CASE("net: shutdown from another thread wakes a blocked send") {
    Pair pair;
    REQUIRE(pair.open());
    // The peer never reads: the send fills the buffers of both sockets, then blocks.
    const std::vector<std::uint8_t> big(256u * 1024 * 1024, 0x5A);
    std::atomic<bool> entered{false};
    std::atomic<bool> done{false};
    std::atomic<int> result{-1};

    std::thread sender([&] {
        Error error;
        entered = true;
        result = static_cast<int>(pair.client.send(big.data(), big.size(), -1, error));
        done = true;
    });
    REQUIRE(waitFlag(entered, LIMIT_MILLIS));
    // The send needs time to fill the buffers of both sockets and to block.
    sleepMillis(500);
    CHECK_FALSE(done.load());
    pair.client.shutdown();
    CHECK(waitFlag(done, 5000));
    sender.join();
    CHECK(result.load() == static_cast<int>(NetResult::CLOSED));
}

TEST_CASE("net: a send has a time limit") {
    Pair pair;
    REQUIRE(pair.open());
    const std::vector<std::uint8_t> big(256u * 1024 * 1024, 0x33);
    Error error;
    const Clock::time_point start = Clock::now();
    CHECK(pair.client.send(big.data(), big.size(), 300, error) == NetResult::TIMEOUT);
    CHECK(millisSince(start) >= 250);
    CHECK(millisSince(start) < 10000);
}

TEST_CASE("net: the peer closes in order: its bytes arrive, then the end of the stream") {
    Pair pair;
    REQUIRE(pair.open());
    Error error;
    REQUIRE(pair.server.send("abc", 3, LIMIT_MILLIS, error) == NetResult::OK);
    pair.server.close();

    char buffer[16];
    std::size_t received = 0;
    REQUIRE(pair.client.receive(buffer, sizeof(buffer), received, LIMIT_MILLIS, error) == NetResult::OK);
    CHECK(received == 3);
    CHECK(pair.client.receive(buffer, sizeof(buffer), received, LIMIT_MILLIS, error) == NetResult::CLOSED);
    CHECK(received == 0);
    CHECK(std::string(error.message).find("closed") != std::string::npos);
    // The end of the stream stays the end.
    CHECK(pair.client.receive(buffer, sizeof(buffer), received, 0, error) == NetResult::CLOSED);
}

TEST_CASE("net: a send to a peer that closed is an error and raises no signal") {
#    ifndef _WIN32
    pipeSignals = 0;
    struct sigaction action;
    std::memset(&action, 0, sizeof(action));
    action.sa_handler = countPipeSignal;
    sigemptyset(&action.sa_mask);
    struct sigaction previous;
    REQUIRE(sigaction(SIGPIPE, &action, &previous) == 0);
#    endif

    {
        Pair pair;
        REQUIRE(pair.open());
        Error error;
        // The peer closes with a byte unread, so that it answers a later write with a reset.
        REQUIRE(pair.client.send("x", 1, LIMIT_MILLIS, error) == NetResult::OK);
        sleepMillis(100);
        pair.server.close();

        const std::vector<std::uint8_t> chunk(4096, 0x77);
        NetResult result = NetResult::OK;
        const Clock::time_point start = Clock::now();

        while (result == NetResult::OK && millisSince(start) < 10000) {
            result = pair.client.send(chunk.data(), chunk.size(), 1000, error);
            sleepMillis(5);
        }

        CHECK(result == NetResult::FAILED);
        CHECK(std::string(error.message).find("Cannot send") == 0);
        MESSAGE(error.message);

        // The first failure of a reset connection is a reset; the writes after it are broken pipes, the ones that
        // raise SIGPIPE where the send does not forbid it.
        for (int attempt = 0; attempt < 3; ++attempt) {
            CHECK(pair.client.send(chunk.data(), chunk.size(), 1000, error) == NetResult::FAILED);
        }
    }

#    ifndef _WIN32
    sigaction(SIGPIPE, &previous, nullptr);
    CHECK(pipeSignals == 0);
#    endif
}

#else // DXFG_TAPE_NO_NETWORK

TEST_CASE("net: every call fails where the system has no network part") {
    Error error;
    NetSocket socket;
    CHECK_FALSE(socket.connect("localhost:7400", 100, error));
    CHECK(std::string(error.message).find("iOS") != std::string::npos);
    CHECK_FALSE(socket.listen(":0", error));
    CHECK(std::string(error.message).find("iOS") != std::string::npos);
    CHECK_FALSE(socket.isOpen());
    NetSocket accepted;
    CHECK(socket.accept(accepted, 0, error) == NetResult::FAILED);
    CHECK(socket.send("a", 1, 0, error) == NetResult::FAILED);
    char buffer[4];
    std::size_t received = 1;
    CHECK(socket.receive(buffer, sizeof(buffer), received, 0, error) == NetResult::FAILED);
    CHECK(received == 0);
    socket.shutdown();
    socket.close();
}

#endif

} // namespace dxfg::tape::test
