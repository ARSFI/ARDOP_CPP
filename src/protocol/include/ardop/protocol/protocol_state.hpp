// Protocol state and settings shared by the protocol layer: Globals.vb's
// ProtocolState, ARDOPprotocol.ARQSubStates, the protocol's part of the
// ModemControlBlock (MCB) and the Connection record (ARDOP_Win 1.0.2.9).
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ardop::protocol {

using TimePoint = std::chrono::steady_clock::time_point;

/// Globals.ProtocolState.
enum class ProtocolState : std::uint8_t { offline, disc, iss, irs, idle, irsToIss, fecSend, fecRcv };

/// ProtocolState.ToString as upstream's status label shows it ("IRStoISS").
[[nodiscard]] std::string_view displayName(ProtocolState state) noexcept;
/// ProtocolState.ToString.ToUpper, the host's NEWSTATE argument ("IRSTOISS").
[[nodiscard]] std::string_view hostName(ProtocolState state) noexcept;

/// ARDOPprotocol.ARQSubStates.
enum class ArqSubState : std::uint8_t { issConReq, issConAck, issData, issId, irsConAck, irsData, irsFromIss, none };

/// ARQSubStates.ToString, as upstream's debug log prints it ("IRSfromISS").
[[nodiscard]] std::string_view displayName(ArqSubState state) noexcept;

/// MCB.ProtocolMode ("FEC" or "ARQ").
enum class ProtocolMode : std::uint8_t { fec, arq };

/// The ModemControlBlock fields the protocol reads, with Main.InitializeFromIni's
/// defaults.  The host module owns the values (its commands set them).
struct Settings {
    std::string callsign;                  // MCB.Callsign
    std::string gridSquare;                // MCB.GridSquare
    std::string arqBandwidth = "2000MAX";  // MCB.ARQBandwidth (ARDOP_Win: 500MAX; docs/PORTING.md)
    int arqTimeout = 120;                  // MCB.ARQTimeout, seconds
    int arqConReqRepeats = 5;              // MCB.ARQConReqRepeats
    ProtocolMode protocolMode = ProtocolMode::fec;
    bool cwid = true;                      // MCB.CWID
    int busyDet = 5;                       // MCB.BusyDet, 0 (off) to 10
    int leaderLength = 160;                // MCB.LeaderLength, ms
    int trailerLength = 0;                 // MCB.TrailerLength, ms
    int tuningRange = 100;                 // MCB.TuningRange, Hz
    int squelch = 5;                       // MCB.Squelch, 1-10 (leader detection)
    bool slowCpu = false;                  // MCB.SlowCPU
    bool confirmCrcWithParity = true;      // not 1.0.2.9: core::ReceiveSettings' receive guard
    std::string fecMode = "4PSK.500.100";  // MCB.FECMode
    int fecRepeats = 2;                    // MCB.FECRepeats
    bool fecId = true;                     // MCB.FECId
    bool autoBreak = true;                 // MCB.AutoBreak (ARDOPprotocol.New sets it)
    bool enablePingAck = true;             // MCB.EnablePingAck
    bool busyBlock = false;                // MCB.BusyBlock
    bool radioControl = false;             // RCB.RadioControl: PTT through the radio, not the host
    std::vector<std::string> auxCalls;     // MCB.AuxCalls: other callsigns this station answers to
    bool accumulateStats = true;           // MCB.AccumulateStats ("Accum Stats"): session statistics, LogStats
};

/// ExtractARQBandwidth: the number before "M" (MAX) or "F" (FORCED), else 200.
[[nodiscard]] int extractArqBandwidth(std::string_view arqBandwidth);

/// The bandwidth BusyDetect3's Select Case picks its thresholds by: 200,
/// 500, 1000 or 2000 for exactly "<n>MAX" or "<n>FORCED", else 0 (no Case
/// matches, so the detector keeps its last raw decision).
[[nodiscard]] int busyDetectorBandwidth(std::string_view arqBandwidth) noexcept;

/// Globals.Connection: the current ARQ session.
struct Connection {
    std::string remoteCallsign;
    int bytesSent = 0;          // outbound bytes taken from the queue
    int bytesReceived = 0;
    int receivedLeaderLen = 0;  // ms, as received here
    int reportedLeaderLen = 0;  // ms, as the remote station reported it
    int calcLeader = 0;         // the leader to send, from the reported length
    std::uint8_t sessionId = 0xFF;
    bool lastPsnPassed = false;
    bool initiatedConnection = false;
    double avgPeCreepPerCarrier = 0;
    TimePoint lastIdSent{};
    int totalSymbols = 0;
    std::string localCallsign;
    int sessionBw = 0;
    TimePoint sessionStart{};
    int measuredRtMs = 0;
};

/// InitializeConnection (without the statistics it also clears).
[[nodiscard]] Connection initialConnection(const Settings& settings, TimePoint now);

}  // namespace ardop::protocol
