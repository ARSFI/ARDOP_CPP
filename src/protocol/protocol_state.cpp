// Globals.vb pieces of the protocol state (ARDOP_Win 1.0.2.9).

#include "ardop/protocol/protocol_state.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>

namespace ardop::protocol {

std::string_view displayName(ProtocolState state) noexcept {
    switch (state) {
        case ProtocolState::offline: return "OFFLINE";
        case ProtocolState::disc: return "DISC";
        case ProtocolState::iss: return "ISS";
        case ProtocolState::irs: return "IRS";
        case ProtocolState::idle: return "IDLE";
        case ProtocolState::irsToIss: return "IRStoISS";
        case ProtocolState::fecSend: return "FECSend";
        case ProtocolState::fecRcv: return "FECRcv";
    }
    return "";
}

std::string_view displayName(ArqSubState state) noexcept {
    switch (state) {
        case ArqSubState::issConReq: return "ISSConReq";
        case ArqSubState::issConAck: return "ISSConAck";
        case ArqSubState::issData: return "ISSData";
        case ArqSubState::issId: return "ISSId";
        case ArqSubState::irsConAck: return "IRSConAck";
        case ArqSubState::irsData: return "IRSData";
        case ArqSubState::irsFromIss: return "IRSfromISS";
        case ArqSubState::none: return "None";
    }
    return "";
}

std::string_view hostName(ProtocolState state) noexcept {
    switch (state) {
        case ProtocolState::offline: return "OFFLINE";
        case ProtocolState::disc: return "DISC";
        case ProtocolState::iss: return "ISS";
        case ProtocolState::irs: return "IRS";
        case ProtocolState::idle: return "IDLE";
        case ProtocolState::irsToIss: return "IRSTOISS";
        case ProtocolState::fecSend: return "FECSEND";
        case ProtocolState::fecRcv: return "FECRCV";
    }
    return "";
}

int extractArqBandwidth(std::string_view arqBandwidth) {
    if (arqBandwidth.empty()) return 200;
    std::string upper(arqBandwidth);
    std::ranges::transform(upper, upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    auto end = upper.find('M');
    if (end == std::string::npos) end = upper.find('F');
    if (end == std::string::npos) return 200;
    // CInt of the prefix.  Upstream throws on a non-numeric prefix; the host
    // interface only accepts the eight bandwidth names, so 200 here.
    int value = 0;
    const auto digits = std::string_view(upper).substr(0, end);
    const auto [ptr, ec] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
    if (ec != std::errc{} || ptr != digits.data() + digits.size()) return 200;
    return value;
}

int busyDetectorBandwidth(std::string_view arqBandwidth) noexcept {
    struct Case {
        std::string_view max, forced;
        int hz;
    };
    static constexpr std::array cases{Case{"200MAX", "200FORCED", 200}, Case{"500MAX", "500FORCED", 500},
                                      Case{"1000MAX", "1000FORCED", 1000}, Case{"2000MAX", "2000FORCED", 2000}};
    for (const auto& c : cases)
        if (arqBandwidth == c.max || arqBandwidth == c.forced) return c.hz;
    return 0;
}

Connection initialConnection(const Settings& settings, TimePoint now) {
    Connection c;
    c.sessionId = 0xFF;
    c.lastIdSent = now;
    c.calcLeader = settings.leaderLength;
    c.sessionStart = now;
    return c;
}

}  // namespace ardop::protocol
