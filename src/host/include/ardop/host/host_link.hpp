// The host link's framing: HostInterfaceNoIPWorks's TCP byte streams
// (ARDOP_Win 1.0.2.9), without the sockets.
//
// Command port: lines from the host end in CR (objTCPIPCmd_OnDataIn; a line
// may arrive in pieces or several in one read, and NUL bytes are dropped as
// GetString drops them); lines to the host are SendCommandToHost's
// Trim.ToUpper text and CR, with no CRC on TCP.
//
// Data port: blocks both ways are a 2-byte big-endian count and that many
// bytes (objTCPIPData_OnDataIn, SendDataToHost); to the host the block
// starts with its 3-byte tag ("ARQ", "FEC", "IDF", "ERR").
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ardop/protocol/host_sink.hpp"

namespace ardop::host {

/// SendCommandToHost's bytes: Trim.ToUpper, then CR.
[[nodiscard]] std::vector<std::uint8_t> commandBytes(std::string_view text);
/// SendDataToHost's bytes: the count of tag + data (modulo 65536, as
/// upstream's two CByte), the tag, the data.
[[nodiscard]] std::vector<std::uint8_t> dataBytes(std::string_view tag, std::span<const std::uint8_t> data);

/// objTCPIPCmd_OnDataIn: collects bytes and yields each CR-terminated line
/// (without its CR, NULs dropped; CommandProcessor does the ToUpper.Trim).
class CommandFramer {
public:
    using Line = std::function<void(std::string_view)>;
    explicit CommandFramer(Line line) : line_(std::move(line)) {}
    /// The handler may reset the framer (the host is dropped): the rest of
    /// `bytes` is then discarded with it.
    void feed(std::span<const std::uint8_t> bytes);
    void reset() noexcept {
        buffer_.clear();
        ++resets_;
    }
    /// Bytes held waiting for a CR.
    [[nodiscard]] std::size_t pending() const noexcept { return buffer_.size(); }

private:
    Line line_;
    std::string buffer_;
    unsigned resets_ = 0;
};

/// objTCPIPData_OnDataIn: collects bytes and yields each counted block.
/// Like upstream it looks for a block only while more than two bytes are
/// held, so an empty block (count 0) is delivered once a byte follows it.
class DataFramer {
public:
    using Block = std::function<void(std::span<const std::uint8_t>)>;
    explicit DataFramer(Block block) : block_(std::move(block)) {}
    /// As CommandFramer::feed: a reset from the handler discards the rest.
    void feed(std::span<const std::uint8_t> bytes);
    void reset() noexcept {
        buffer_.clear();
        ++resets_;
    }
    [[nodiscard]] std::size_t pending() const noexcept { return buffer_.size(); }

private:
    Block block_;
    std::vector<std::uint8_t> buffer_;
    unsigned resets_ = 0;
};

/// Where the framed bytes go: the transport (TcpHostServer, or a test).
class LinkTransport {
public:
    virtual ~LinkTransport() = default;
    [[nodiscard]] virtual bool commandConnected() const = 0;
    [[nodiscard]] virtual bool dataConnected() const = 0;
    /// Queue bytes on a port; false if that port has no host.
    virtual bool writeCommand(std::span<const std::uint8_t> bytes) = 0;
    virtual bool writeData(std::span<const std::uint8_t> bytes) = 0;
};

/// The Modem's HostSink on a transport: HostInterfaceNoIPWorks's
/// SendCommandToHost, SendDataToHost and HostConnected.
class HostLink final : public protocol::HostSink {
public:
    explicit HostLink(LinkTransport& transport) : transport_(transport) {}

    /// HostConnected: both ports have a host (upstream sends NEWSTATE only then).
    [[nodiscard]] bool hostConnected() const override {
        return transport_.commandConnected() && transport_.dataConnected();
    }
    void command(std::string_view text) override;
    void data(std::string_view tag, std::span<const std::uint8_t> bytes) override;

    /// strLastCommandToHost.
    [[nodiscard]] const std::string& lastCommand() const noexcept { return lastCommand_; }
    /// A trace of the traffic (MCB.CommandTrace): called with "TO Host: ..."
    /// for each command sent.
    using Trace = std::function<void(std::string_view)>;
    void setTrace(Trace trace) { trace_ = std::move(trace); }

private:
    LinkTransport& transport_;
    std::string lastCommand_;
    Trace trace_;
};

}  // namespace ardop::host
