#include "setup.hpp"

#include <cctype>

#include "ardop/core/callsign.hpp"
#include "ardop/core/version.hpp"

namespace ardop::tnc {

namespace {

std::string trim(std::string_view s) {
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return std::string(s);
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

}  // namespace

Setup loadSetup(const protocol::Settings& p, const host::HostSettings& h, const host::TcpHostServer::Options& tcp,
                const IniFile& ini) {
    Setup s;
    s.callsign = p.callsign;
    s.captureDevice = h.captureDevice;
    s.playbackDevice = h.playbackDevice;
    s.leaderLength = kLeaderLengthRange.clamp(p.leaderLength);
    s.trailerLength = kTrailerLengthRange.clamp(p.trailerLength);
    s.arqBandwidth = p.arqBandwidth;
    s.driveLevel = kDriveLevelRange.clamp(h.driveLevel);
    s.cwid = p.cwid;
    s.squelch = kSquelchRange.clamp(p.squelch);
    s.busyDet = kBusyDetRange.clamp(p.busyDet);
    s.tuningRange = kTuningRange.clamp(p.tuningRange);
    s.protocolMode = p.protocolMode == protocol::ProtocolMode::arq ? "ARQ" : "FEC";
    s.fecMode = p.fecMode;
    s.fecRepeats = kFecRepeatsRange.clamp(p.fecRepeats);
    s.fecId = p.fecId;
    s.arqConReqRepeats = kArqConReqRepeatsRange.clamp(p.arqConReqRepeats);
    s.arqTimeout = kArqTimeoutRange.clamp(p.arqTimeout);
    s.slowCpu = p.slowCpu;
    s.debugLog = h.debugLog;
    s.commandTrace = h.commandTrace;
    s.radioControl = p.radioControl;
    s.enablePingAck = p.enablePingAck;
    s.accumulateStats = p.accumulateStats;
    // InitializeFromIni's MCB fields that only the window uses.
    s.startMinimized = ini.getBoolean(kIniSection, "StartMinimized", false);
    s.keepRunning = keepRunningWhenHostLeaves(ini);
    s.displayWaterfall = ini.getBoolean(kIniSection, "Display Waterfall", true);
    s.displaySpectrum = ini.getBoolean(kIniSection, "Display Spectrum", false);
    s.secureLogin = ini.getBoolean(kIniSection, "SecureHostLogin", false);
    s.password = ini.getString(kIniSection, "LoginPassword", "");
    s.tcpPort = std::to_string(tcp.port);
    s.tcpAddress = tcp.address;
    return s;
}

bool keepRunningWhenHostLeaves(const IniFile& ini) { return ini.getBoolean(kIniSection, kKeepRunningKey, true); }

SetupCheck checkSetup(const Setup& s) {
    SetupCheck c;
    // CShort(txtTCIPControl.Text.Trim); here the ports the command line takes.
    const auto port = vbInteger(s.tcpPort);
    if (!port || *port < 0 || *port > 65534) {
        c.error = SetupMessage{"TCPIP Control port must be an integer < 65536!", "Invalid TCP Control Port number!"};
        return c;
    }
    c.tcpPort = static_cast<std::uint16_t>(*port);
    if (s.secureLogin && trim(s.password).size() < 8) {
        c.error = SetupMessage{"If Secure TCP Login is enabled password must be entered and be between 8 and 16 "
                               "printable characters (no spaces, case sensitive)",
                               "Improper TCP Login password!"};
        return c;
    }
    if (!core::isValidCallsignSyntax(upper(trim(s.callsign))))
        c.warning = SetupMessage{"Invalid call sign syntax! 3 to 7 characters (0-9, A-Z) + optional ssid -1 to -15 or "
                                 "-A to -Z",
                                 "Invalid Call sign syntax!"};
    return c;
}

void writeSetup(const Setup& s, std::uint16_t tcpPort, IniFile& ini) {
    const auto sec = kIniSection;
    ini.writeInteger(sec, "TCPIP Port", tcpPort);
    ini.writeString(sec, "TCPIP Address", trim(s.tcpAddress));
    ini.writeBoolean(sec, "HostTCPIP", true);
    ini.writeBoolean(sec, "HostSerial", false);
    ini.writeBoolean(sec, "HostBlueTooth", false);
    ini.writeString(sec, "Callsign", upper(trim(s.callsign)));
    ini.writeBoolean(sec, "StartMinimized", s.startMinimized);
    ini.writeBoolean(sec, "DebugLog", s.debugLog);
    ini.writeBoolean(sec, "CommandTrace", s.commandTrace);
    ini.writeString(sec, "CaptureDevice", trim(s.captureDevice));
    ini.writeString(sec, "PlaybackDevice", trim(s.playbackDevice));
    ini.writeInteger(sec, "LeaderLength", s.leaderLength);
    ini.writeInteger(sec, "TrailerLength", s.trailerLength);
    ini.writeString(sec, "ARQBandwidth", s.arqBandwidth);  // as shown; MCB gets it upper-cased and trimmed
    ini.writeInteger(sec, "DriveLevel", s.driveLevel);
    ini.writeBoolean(sec, "EnableCWID", s.cwid);
    ini.writeInteger(sec, "Squelch", s.squelch);
    ini.writeInteger(sec, "BusyDet", s.busyDet);
    ini.writeBoolean(sec, "Accum Stats", s.accumulateStats);
    ini.writeBoolean(sec, "Display Waterfall", s.displayWaterfall);
    ini.writeBoolean(sec, "Display Spectrum", s.displaySpectrum);
    ini.writeBoolean(sec, "SecureHostLogin", s.secureLogin);
    ini.writeString(sec, "LoginPassword", trim(s.password));
    ini.writeInteger(sec, "TuningRange", s.tuningRange);
    ini.writeBoolean("Radio", "Enable Radio Control", s.radioControl);
    ini.writeInteger(sec, "FECRepeats", s.fecRepeats);
    ini.writeString(sec, "FECMode", s.fecMode);
    ini.writeBoolean(sec, "FECId", s.fecId);
    ini.writeString(sec, "Version", kVersion);  // Application.ProductVersion
    ini.writeInteger(sec, "ARQConReqRepeats", s.arqConReqRepeats);
    ini.writeString(sec, "Protoco Mode", s.protocolMode);  // sic
    ini.writeInteger(sec, "ARQTimeout", s.arqTimeout);
    ini.writeBoolean(sec, "SlowCPU", s.slowCpu);
    ini.writeBoolean(sec, "EnablePingACK", s.enablePingAck);
    ini.writeBoolean(sec, kKeepRunningKey, s.keepRunning);  // not upstream: after its records
}

void writeGraphics(bool waterfall, bool spectrum, IniFile& ini) {
    ini.writeBoolean(kIniSection, "Display Waterfall", waterfall);
    ini.writeBoolean(kIniSection, "Display Spectrum", spectrum);
}

void applySetup(const Setup& s, std::uint16_t tcpPort, protocol::Settings& p, host::HostSettings& h,
                host::TcpHostServer::Options& tcp) {
    p.callsign = upper(trim(s.callsign));
    h.debugLog = s.debugLog;
    h.commandTrace = s.commandTrace;
    h.captureDevice = trim(s.captureDevice);
    h.playbackDevice = trim(s.playbackDevice);
    p.leaderLength = s.leaderLength;
    p.trailerLength = s.trailerLength;
    p.arqBandwidth = upper(trim(s.arqBandwidth));
    h.driveLevel = s.driveLevel;
    p.cwid = s.cwid;
    p.squelch = s.squelch;
    p.busyDet = s.busyDet;
    p.tuningRange = s.tuningRange;
    p.radioControl = s.radioControl;
    p.fecMode = s.fecMode;
    p.fecRepeats = s.fecRepeats;
    p.fecId = s.fecId;
    p.arqConReqRepeats = s.arqConReqRepeats;
    p.protocolMode = upper(s.protocolMode) == "ARQ" ? protocol::ProtocolMode::arq : protocol::ProtocolMode::fec;
    p.arqTimeout = s.arqTimeout;
    p.slowCpu = s.slowCpu;
    p.accumulateStats = s.accumulateStats;
    tcp.port = tcpPort;
    tcp.address = trim(s.tcpAddress);
}

bool devicesChanged(const Setup& before, const Setup& after) {
    return trim(after.captureDevice) != before.captureDevice || trim(after.playbackDevice) != before.playbackDevice;
}

}  // namespace ardop::tnc
