// A blocking TCP client for the host interface tests: connects to
// 127.0.0.1, sends bytes, reads with a deadline while the test drives the
// server's poll() between reads.
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ardop::test {

class TcpClient {
public:
#ifdef _WIN32
    using Socket = SOCKET;
    using IoSize = int;
    static constexpr Socket kNone = INVALID_SOCKET;
#else
    using Socket = int;
    using IoSize = std::size_t;
    static constexpr Socket kNone = -1;
#endif

    TcpClient() = default;
    TcpClient(const TcpClient&) = delete;
    TcpClient& operator=(const TcpClient&) = delete;
    ~TcpClient() { close(); }

    /// Connect to 127.0.0.1:port (the server's listen backlog accepts it
    /// before the server's poll() does).
    bool connect(std::uint16_t port) {
#ifdef _WIN32
        static const bool started = [] {
            WSADATA d;
            return ::WSAStartup(MAKEWORD(2, 2), &d) == 0;
        }();
        if (!started) return false;
#endif
        s_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s_ == kNone) return false;
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::connect(s_, reinterpret_cast<const sockaddr*>(&a), sizeof a) != 0) {
            close();
            return false;
        }
#ifdef _WIN32
        u_long on = 1;
        ::ioctlsocket(s_, FIONBIO, &on);
#else
        ::fcntl(s_, F_SETFL, ::fcntl(s_, F_GETFL, 0) | O_NONBLOCK);
#endif
        return true;
    }

    void close() {
        if (s_ == kNone) return;
#ifdef _WIN32
        ::closesocket(s_);
#else
        ::close(s_);
#endif
        s_ = kNone;
    }

    [[nodiscard]] bool open() const noexcept { return s_ != kNone; }

    void send(std::span<const std::uint8_t> bytes) {
        std::size_t done = 0;
        while (done < bytes.size()) {
            const auto n = ::send(s_, reinterpret_cast<const char*>(bytes.data() + done),
                                  static_cast<IoSize>(bytes.size() - done), 0);
            if (n <= 0) return;
            done += static_cast<std::size_t>(n);
        }
    }
    void send(std::string_view text) {
        send(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    }

    /// Whatever has arrived (non-blocking); `closed` set at end of stream.
    std::vector<std::uint8_t> drain() {
        std::vector<std::uint8_t> out;
        std::uint8_t buffer[4096];
        for (;;) {
            const auto n = ::recv(s_, reinterpret_cast<char*>(buffer), static_cast<IoSize>(sizeof buffer), 0);
            if (n == 0) closed = true;
            if (n <= 0) break;
            out.insert(out.end(), buffer, buffer + n);
        }
        return out;
    }

    bool closed = false;

private:
    Socket s_ = kNone;
};

/// Run `step` (one server poll) until `done` or the deadline.
inline bool pollUntil(const std::function<void()>& step, const std::function<bool()>& done,
                      std::chrono::milliseconds limit = std::chrono::milliseconds(3000)) {
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!done()) {
        if (std::chrono::steady_clock::now() > end) return false;
        step();
    }
    return true;
}

}  // namespace ardop::test
