// Port of HostInterfaceNoIPWorks's TCP listeners and streams (ARDOP_Win
// 1.0.2.9) on BSD sockets / Winsock, non-blocking, driven by poll().

#include "ardop/host/tcp_server.hpp"

#include <cstring>
#include <functional>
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
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace ardop::host {

namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
using PollFd = WSAPOLLFD;
void closeSocket(Socket s) { ::closesocket(s); }
int pollSockets(PollFd* fds, std::size_t n, int timeoutMs) {
    return ::WSAPoll(fds, static_cast<ULONG>(n), timeoutMs);
}
bool wouldBlock() {
    const int e = ::WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINTR;
}
bool setNonBlocking(Socket s) {
    u_long on = 1;
    return ::ioctlsocket(s, FIONBIO, &on) == 0;
}
using IoSize = int;
int sendFlags() { return 0; }

struct WinsockInit {
    bool ok = false;
    WinsockInit() {
        WSADATA data;
        ok = ::WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    ~WinsockInit() {
        if (ok) ::WSACleanup();
    }
};
#else
using Socket = int;
constexpr Socket kNoSocket = -1;
using PollFd = pollfd;
void closeSocket(Socket s) { ::close(s); }
int pollSockets(PollFd* fds, std::size_t n, int timeoutMs) {
    return ::poll(fds, static_cast<nfds_t>(n), timeoutMs);
}
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
bool setNonBlocking(Socket s) {
    const int flags = ::fcntl(s, F_GETFL, 0);
    return flags >= 0 && ::fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
}
using IoSize = std::size_t;
int sendFlags() {
#ifdef MSG_NOSIGNAL
    return MSG_NOSIGNAL;
#else
    return 0;
#endif
}
#endif

void noSigPipe([[maybe_unused]] Socket s) {
#ifdef SO_NOSIGPIPE
    int on = 1;
    ::setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
}

std::string lastError(std::string_view what) {
#ifdef _WIN32
    return std::string(what) + " (WSA error " + std::to_string(::WSAGetLastError()) + ")";
#else
    return std::string(what) + " (" + std::strerror(errno) + ")";
#endif
}

std::uint16_t boundPort(Socket s) {
    sockaddr_storage addr{};
    socklen_t len = sizeof addr;
    if (::getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len) != 0) return 0;
    if (addr.ss_family == AF_INET) return ntohs(reinterpret_cast<sockaddr_in*>(&addr)->sin_port);
    if (addr.ss_family == AF_INET6) return ntohs(reinterpret_cast<sockaddr_in6*>(&addr)->sin6_port);
    return 0;
}

/// One accepted connection: the socket and what is still to be sent.
struct Connection {
    Socket socket = kNoSocket;
    std::vector<std::uint8_t> out;

    [[nodiscard]] bool open() const noexcept { return socket != kNoSocket; }
    void close() {
        if (open()) closeSocket(socket);
        socket = kNoSocket;
        out.clear();
    }
    /// Send what the socket takes now; false if the connection failed.
    bool flush() {
        while (!out.empty()) {
            const auto n = ::send(socket, reinterpret_cast<const char*>(out.data()), static_cast<IoSize>(out.size()),
                                  sendFlags());
            if (n < 0) return wouldBlock();
            out.erase(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(n));
        }
        return true;
    }
};

}  // namespace

struct TcpHostServer::Impl {
#ifdef _WIN32
    WinsockInit winsock;
#endif
    Options options;
    Handler& handler;
    Socket commandListener = kNoSocket;
    Socket dataListener = kNoSocket;
    std::uint16_t commandPort = 0, dataPort = 0;
    Connection command, data;
    bool lostPending = false;  // a write found the command connection gone
    CommandFramer commandFramer;
    DataFramer dataFramer;

    Impl(Options o, Handler& h)
        : options(std::move(o)),
          handler(h),
          commandFramer([this](std::string_view line) { handler.commandLine(line); }),
          dataFramer([this](std::span<const std::uint8_t> block) { handler.dataBlock(block); }) {}

    ~Impl() { closeAll(); }

    void closeAll() {
        command.close();
        data.close();
        if (commandListener != kNoSocket) closeSocket(commandListener);
        if (dataListener != kNoSocket) closeSocket(dataListener);
        commandListener = dataListener = kNoSocket;
    }

    bool openListener(std::uint16_t port, Socket& out, std::uint16_t& bound, std::string& error) {
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV | AI_PASSIVE;
        addrinfo* found = nullptr;
        const auto service = std::to_string(port);
        if (::getaddrinfo(options.address.c_str(), service.c_str(), &hints, &found) != 0 || found == nullptr) {
            error = "not an IP address: " + options.address;  // IPAddress.Parse
            return false;
        }
        const Socket s = ::socket(found->ai_family, found->ai_socktype, found->ai_protocol);
        if (s == kNoSocket) {
            ::freeaddrinfo(found);
            error = lastError("socket");
            return false;
        }
#ifndef _WIN32
        // Restarting the TNC must not wait for TIME_WAIT (.NET's TcpListener
        // does not set this, but Windows does not hold the port either).
        int on = 1;
        ::setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#else
        BOOL exclusive = TRUE;
        ::setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof exclusive);
#endif
        const bool ok = ::bind(s, found->ai_addr, static_cast<socklen_t>(found->ai_addrlen)) == 0 &&
                        ::listen(s, SOMAXCONN) == 0 && setNonBlocking(s);
        ::freeaddrinfo(found);
        if (!ok) {
            error = lastError(options.address + ":" + service);
            closeSocket(s);
            return false;
        }
        out = s;
        bound = boundPort(s);
        return true;
    }

    Socket acceptFrom(Socket listener) {
        const Socket s = ::accept(listener, nullptr, nullptr);
        if (s == kNoSocket) return kNoSocket;
        setNonBlocking(s);
        noSigPipe(s);
        int on = 1;  // replies are short lines: don't hold them back
        ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);
        return s;
    }

    void dropHost() {
        // TerminateHostLink: close both; the listeners stay.
        lostPending = false;
        command.close();
        data.close();
        commandFramer.reset();
        dataFramer.reset();
    }

    void lostCommand() {
        dropHost();
        handler.hostLost();
    }

    /// Read what is there; false at end of stream or on an error.
    static bool readSome(Connection& c, const std::function<void(std::span<const std::uint8_t>)>& feed) {
        std::uint8_t buffer[4096];
        const auto n = ::recv(c.socket, reinterpret_cast<char*>(buffer), static_cast<IoSize>(sizeof buffer), 0);
        if (n == 0) return false;
        if (n < 0) return wouldBlock();
        feed(std::span<const std::uint8_t>(buffer, static_cast<std::size_t>(n)));
        return true;
    }

    void poll(std::chrono::milliseconds timeout) {
        PollFd fds[4]{};
        std::size_t n = 0;
        const auto add = [&](Socket s, bool wantWrite) -> int {
            if (s == kNoSocket) return -1;
            fds[n].fd = s;
            fds[n].events = static_cast<short>(POLLIN | (wantWrite ? POLLOUT : 0));
            return static_cast<int>(n++);
        };
        const int cl = add(commandListener, false), dl = add(dataListener, false);
        const int cc = add(command.socket, !command.out.empty()), dc = add(data.socket, !data.out.empty());
        if (lostPending) {  // reported here, not inside the Modem's call that wrote
            lostPending = false;
            handler.hostLost();
        }
        if (n == 0) return;
        if (pollSockets(fds, n, static_cast<int>(timeout.count())) <= 0) return;
        const auto ready = [&](int i, short what) {
            return i >= 0 && (fds[static_cast<std::size_t>(i)].revents & what) != 0;
        };
        constexpr short kGone = POLLERR | POLLHUP;

        // Sends first, then reads (the order upstream's single pass gives
        // no meaning to).
        if (ready(cc, POLLOUT) && !command.flush()) return lostCommand();
        if (ready(dc, POLLOUT) && !data.flush()) data.close();

        if (ready(cc, POLLIN | kGone)) {
            if (!readSome(command, [this](auto bytes) { commandFramer.feed(bytes); })) return lostCommand();
            // A "line" that never ends is not a host speaking the protocol.
            if (command.open() && commandFramer.pending() > options.maxCommandLine) return lostCommand();
        }
        if (data.open() && ready(dc, POLLIN | kGone)) {
            // objTCPIPData_OnDataIn logs a lost data connection and goes on;
            // here it is closed, so the host is no longer HostConnected.
            if (!readSome(data, [this](auto bytes) { dataFramer.feed(bytes); })) {
                data.close();
                dataFramer.reset();
            }
        }
        if (ready(cl, POLLIN)) {
            if (const Socket s = acceptFrom(commandListener); s != kNoSocket) {
                // objTCPIPCmd_OnConnected: a host already connected is
                // dropped (TerminateHostLink, both ports) first.
                if (command.open()) dropHost();
                command.socket = s;
                handler.hostConnected();
            }
        }
        if (ready(dl, POLLIN)) {
            if (const Socket s = acceptFrom(dataListener); s != kNoSocket) {
                // objTCPIPData_OnConnected: the new stream replaces the old
                // and the inbound buffer is emptied.
                data.close();
                dataFramer.reset();
                data.socket = s;
            }
        }
    }

    bool write(Connection& c, std::span<const std::uint8_t> bytes, bool isCommand) {
        if (!c.open()) return false;
        c.out.insert(c.out.end(), bytes.begin(), bytes.end());
        // A host that has stopped reading is treated as gone once too much
        // is waiting for it, rather than queueing without end.
        if (!c.flush() || c.out.size() > options.maxQueued) {
            if (isCommand) {
                dropHost();
                lostPending = true;
            } else {
                c.close();
                dataFramer.reset();
            }
            return false;
        }
        return true;
    }
};

TcpHostServer::TcpHostServer(Options options, Handler& handler)
    : impl_(std::make_unique<Impl>(std::move(options), handler)) {}

TcpHostServer::~TcpHostServer() = default;

bool TcpHostServer::listen(std::string& error) {
    auto& d = *impl_;
#ifdef _WIN32
    if (!d.winsock.ok) {
        error = "WSAStartup failed";
        return false;
    }
#endif
    d.closeAll();
    const std::uint16_t port = d.options.port;
    if (port == 65535) {
        error = "no data port above 65535";
        return false;
    }
    if (!d.openListener(port, d.commandListener, d.commandPort, error)) return false;
    // Port 0 (tests): any free port for each.
    if (!d.openListener(port == 0 ? 0 : static_cast<std::uint16_t>(port + 1), d.dataListener, d.dataPort, error)) {
        d.closeAll();
        return false;
    }
    return true;
}

void TcpHostServer::poll(std::chrono::milliseconds timeout) { impl_->poll(timeout); }
void TcpHostServer::dropHost() { impl_->dropHost(); }
void TcpHostServer::close() { impl_->closeAll(); }

std::uint16_t TcpHostServer::commandPort() const noexcept { return impl_->commandPort; }
std::uint16_t TcpHostServer::dataPort() const noexcept { return impl_->dataPort; }
std::size_t TcpHostServer::commandBacklog() const noexcept { return impl_->command.out.size(); }
std::size_t TcpHostServer::dataBacklog() const noexcept { return impl_->data.out.size(); }

bool TcpHostServer::commandConnected() const { return impl_->command.open(); }
bool TcpHostServer::dataConnected() const { return impl_->data.open(); }

bool TcpHostServer::writeCommand(std::span<const std::uint8_t> bytes) {
    return impl_->write(impl_->command, bytes, true);
}
bool TcpHostServer::writeData(std::span<const std::uint8_t> bytes) { return impl_->write(impl_->data, bytes, false); }

}  // namespace ardop::host
