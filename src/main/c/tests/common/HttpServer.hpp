// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

// An HTTP server on a loopback port for the tests of the requests with timeouts and a cancel, and the text of the
// exception of the calling thread. Include it before the other headers: winsock2.h must come before windows.h.

#pragma once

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

#include <dxfg_api.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace dxfg {
namespace test {

#ifdef _WIN32
using NativeSocket = SOCKET;
constexpr NativeSocket INVALID_NATIVE_SOCKET = INVALID_SOCKET;
using SocketAddressLength = int;

inline void closeSocket(NativeSocket s) {
    closesocket(s);
}
#else
using NativeSocket = int;
constexpr NativeSocket INVALID_NATIVE_SOCKET = -1;
using SocketAddressLength = socklen_t;

inline void closeSocket(NativeSocket s) {
    close(s);
}
#endif

#ifdef MSG_NOSIGNAL
constexpr int SEND_FLAGS = MSG_NOSIGNAL;
#else
constexpr int SEND_FLAGS = 0;
#endif

// An HTTP server on a loopback port for one request: it notes the request, then answers it with a body, stays
// silent, or sends the headers and half of the body (stalls), or answers it and keeps the connection open without a
// Connection header; in the last three cases it waits until the client closes the connection.
class HttpServer {
    enum class Mode { ANSWER, SILENT, STALL, KEEP_ALIVE };

    NativeSocket listener_ = INVALID_NATIVE_SOCKET;
    std::uint16_t port_ = 0;
    Mode mode_;
    std::string body_;
    std::mutex mutex_{};
    std::string request_{};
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

    static HttpServer *keepingAlive(const std::string &body) {
        return new HttpServer(Mode::KEEP_ALIVE, body);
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

    std::string address(const std::string &path = "/candles") const {
        return "http://127.0.0.1:" + std::to_string(port_) + path;
    }

    // The request line and the headers, empty until the request has arrived.
    std::string request() {
        std::lock_guard<std::mutex> lock(mutex_);

        return request_;
    }

    std::string requestLine() {
        const auto text = request();

        return text.substr(0, text.find("\r\n"));
    }

    // Waits until the request has arrived.
    bool waitRequest(std::chrono::milliseconds timeout) {
        for (auto end = std::chrono::steady_clock::now() + timeout; std::chrono::steady_clock::now() < end;) {
            if (!request().empty()) {
                return true;
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return !request().empty();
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
            const std::string headers = "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=UTF-8\r\n"
                                        "Content-Length: " +
                                        std::to_string(body_.size()) +
                                        (mode_ == Mode::KEEP_ALIVE ? "" : "\r\nConnection: close") + "\r\n\r\n";

            if (mode_ == Mode::ANSWER) {
                sendAll(client, headers + body_);
            } else {
                if (mode_ == Mode::STALL) {
                    sendAll(client, headers + body_.substr(0, body_.size() / 2));
                } else if (mode_ == Mode::KEEP_ALIVE) {
                    sendAll(client, headers + body_);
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

        request_ = request;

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
inline std::string takeExceptionText(graal_isolatethread_t *thread) {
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

} // namespace test
} // namespace dxfg
