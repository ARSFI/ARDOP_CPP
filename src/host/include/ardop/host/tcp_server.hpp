// The TCP host interface: HostInterfaceNoIPWorks's listeners and streams
// (ARDOP_Win 1.0.2.9: EnableHostLink, tmrTCPListen_Elapsed, the OnConnected
// and OnDataIn handlers, TerminateHostLink).
//
// Two listeners on one address: the command port and the data port (the
// command port + 1).  One host at a time: a new command connection drops
// the old host (both ports), a new data connection replaces the old data
// connection.  Single-threaded and non-blocking: the TNC's loop calls
// poll(), which accepts, reads (handing complete lines and blocks to the
// Handler) and sends what is queued, waiting at most the given time.
// Writes never block; what the socket does not take at once is queued.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "ardop/host/host_link.hpp"

namespace ardop::host {

class TcpHostServer final : public LinkTransport {
public:
    struct Options {
        std::string address = "127.0.0.1";  // MCB.TCPAddress ("TCPIP Address")
        /// MCB.TCPPort ("TCPIP Port"); the data port is this + 1.  0 binds
        /// both to free ports (tests); commandPort()/dataPort() say which.
        std::uint16_t port = 8515;
        /// Not upstream (review 2026-12-07 P5): limits on what a host can
        /// make the TNC hold.  A command line longer than this with no CR
        /// drops the host, as does more than maxQueued bytes of replies a
        /// host is not reading (on the data port only that connection is
        /// closed).  Upstream's buffers grow, and its writes block instead.
        std::size_t maxCommandLine = 64 * 1024;
        std::size_t maxQueued = 16 * 1024 * 1024;
    };

    class Handler {
    public:
        virtual ~Handler() = default;
        /// A line from the command port, without its CR.
        virtual void commandLine(std::string_view line) = 0;
        /// A block from the data port (the host's data to send).
        virtual void dataBlock(std::span<const std::uint8_t> block) = 0;
        /// The host connected its command port (upstream drops the old one first).
        virtual void hostConnected() {}
        /// The command connection closed or failed: upstream sets
        /// Main.blnClosing and ARDOP_Win exits.
        virtual void hostLost() {}
    };

    TcpHostServer(Options options, Handler& handler);
    ~TcpHostServer() override;
    TcpHostServer(const TcpHostServer&) = delete;
    TcpHostServer& operator=(const TcpHostServer&) = delete;

    /// EnableHostLink: open both listeners.  False with `error` set if
    /// either cannot be bound.
    bool listen(std::string& error);
    /// One pass of tmrTCPListen_Elapsed, waiting up to `timeout` for
    /// something to do.  Returns at once after handling anything.
    void poll(std::chrono::milliseconds timeout);
    /// TerminateHostLink: drop the host (both ports); keep listening.
    void dropHost();
    /// Stop listening and drop the host.
    void close();

    [[nodiscard]] std::uint16_t commandPort() const noexcept;
    [[nodiscard]] std::uint16_t dataPort() const noexcept;
    /// Bytes queued for sending on each port.
    [[nodiscard]] std::size_t commandBacklog() const noexcept;
    [[nodiscard]] std::size_t dataBacklog() const noexcept;

    // LinkTransport
    [[nodiscard]] bool commandConnected() const override;
    [[nodiscard]] bool dataConnected() const override;
    bool writeCommand(std::span<const std::uint8_t> bytes) override;
    bool writeData(std::span<const std::uint8_t> bytes) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace ardop::host
