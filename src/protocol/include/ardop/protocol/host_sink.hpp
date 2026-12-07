// What the protocol tells the host: HostInterface.SendCommandToHost and
// the data blocks of ARDOPprotocol.AddTagToDataAndSendToHost (ARDOP_Win
// 1.0.2.9).  The host module (TCP interface) implements it; tests record.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace ardop::protocol {

class HostSink {
public:
    virtual ~HostSink() = default;
    /// objHI.HostConnected: upstream sends NEWSTATE only while a host is
    /// connected.
    [[nodiscard]] virtual bool hostConnected() const { return true; }
    /// SendCommandToHost: one command line without its terminator, such as
    /// "BUFFER 0" or "NEWSTATE DISC".
    virtual void command(std::string_view text) = 0;
    /// A received data block for the host's data port: the tag ("FEC",
    /// "ARQ", "IDF", "ERR") and the bytes.
    virtual void data(std::string_view /*tag*/, std::span<const std::uint8_t> /*bytes*/) {}
};

}  // namespace ardop::protocol
