// ARDOP_Win 1.0.2.9's setup form (TNCSetup.vb) without the form: its
// fields, their ranges and lists, OK_Button_Click's checks, the INI records
// it writes and the settings it changes.  apps/ardop-gui shows it as a
// dialog; the engine applies it on its own thread.
//
// The form fills from MCB, the live settings (a host's ARQBW or MYCALL
// shows), and from the INI file for what only the window keeps (start
// minimised, statistics, graphics, the login password).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "engine.hpp"
#include "ini_file.hpp"

namespace ardop::tnc {

/// The section every TNC record is in ([Radio] holds radio control).
inline constexpr std::string_view kIniSection = "ARDOP_Win TNC";

/// Not upstream (docs/PORTING.md): the window stays open when its host
/// disconnects, if the user started it.  ARDOP_Win ignores the record.
inline constexpr std::string_view kKeepRunningKey = "KeepRunningWhenHostLeaves";

/// The "Keep running when the host disconnects" setting (default on).
[[nodiscard]] bool keepRunningWhenHostLeaves(const IniFile& ini);

/// Whether the engine should exit when its host leaves: always when a host
/// launched the TNC ("TCPIP <port> <address>", as Winlink Express does, so
/// it behaves as ARDOP_Win), otherwise unless the user keeps it running.
[[nodiscard]] constexpr bool exitWhenHostLeaves(bool hostLaunched, bool keepRunning) noexcept {
    return hostLaunched || !keepRunning;
}

/// A NumericUpDown's Minimum, Maximum and Increment (TNCSetup.designer.vb).
struct Range {
    int minimum = 0;
    int maximum = 100;
    int increment = 1;
    [[nodiscard]] constexpr int clamp(int v) const noexcept { return v < minimum ? minimum : v > maximum ? maximum : v; }
};

inline constexpr Range kLeaderLengthRange{120, 2500, 20};
inline constexpr Range kTrailerLengthRange{0, 200, 20};
inline constexpr Range kDriveLevelRange{0, 100, 1};
inline constexpr Range kSquelchRange{1, 10, 1};
inline constexpr Range kBusyDetRange{0, 10, 1};
inline constexpr Range kTuningRange{0, 200, 50};
inline constexpr Range kFecRepeatsRange{0, 5, 1};
inline constexpr Range kArqConReqRepeatsRange{2, 15, 1};
inline constexpr Range kArqTimeoutRange{30, 600, 10};

/// cmbBandwidth's and cmbProtocolMode's items (cmbFECType lists
/// core::allDataModes()).
inline constexpr std::array<std::string_view, 8> kArqBandwidths{"200MAX",    "500MAX",    "1000MAX",    "2000MAX",
                                                                "200FORCED", "500FORCED", "1000FORCED", "2000FORCED"};
inline constexpr std::array<std::string_view, 2> kProtocolModes{"ARQ", "FEC"};

struct Setup {
    // TNC Parameters
    std::string callsign;
    std::string captureDevice;
    std::string playbackDevice;
    int leaderLength = 160;
    int trailerLength = 0;
    std::string arqBandwidth = "2000MAX";  // ARDOP_Win: 500MAX (docs/PORTING.md)
    int driveLevel = 90;
    bool cwid = true;
    int squelch = 5;
    int busyDet = 5;
    int tuningRange = 100;
    std::string protocolMode = "FEC";
    std::string fecMode = "4PSK.500.100";
    int fecRepeats = 2;
    bool fecId = true;
    int arqConReqRepeats = 5;
    int arqTimeout = 120;
    bool slowCpu = false;
    bool startMinimized = false;
    bool keepRunning = true;  // kKeepRunningKey; not on ARDOP_Win's form
    bool debugLog = true;
    bool commandTrace = false;
    bool accumulateStats = true;
    bool radioControl = false;  // [Radio] Enable Radio Control
    bool enablePingAck = true;  // not on the form; OK writes it so it can be edited
    // Graphics Options
    bool displayWaterfall = true;
    bool displaySpectrum = false;  // neither: Disable
    // Host Interface (TCP/IP only: no serial or Bluetooth host here)
    std::string tcpPort = "8515";  // txtTCIPControl's text
    std::string tcpAddress = "127.0.0.1";
    bool secureLogin = false;  // kept and written; 1.0.2.9's host interface has no login
    std::string password;
};

/// BasicSetup_Load: the form's values from the live settings and the INI
/// file.  Numbers outside a control's range are pulled into it (upstream's
/// NumericUpDown throws instead).
[[nodiscard]] Setup loadSetup(const protocol::Settings& settings, const host::HostSettings& hostSettings,
                              const host::TcpHostServer::Options& tcp, const IniFile& ini);

/// A message box: text and caption.
struct SetupMessage {
    std::string text;
    std::string title;
};

struct SetupCheck {
    /// The form stays open with this message.
    std::optional<SetupMessage> error;
    /// Shown, then the form saves anyway (a call sign of bad syntax).
    std::optional<SetupMessage> warning;
    std::uint16_t tcpPort = 0;
};

/// OK_Button_Click's checks, in its order.
[[nodiscard]] SetupCheck checkSetup(const Setup& setup);

/// OK_Button_Click's INI records (TCP/IP host), written into `ini`.
void writeSetup(const Setup& setup, std::uint16_t tcpPort, IniFile& ini);

/// The Graphics menu's records (Display Waterfall, Display Spectrum).
void writeGraphics(bool waterfall, bool spectrum, IniFile& ini);

/// OK_Button_Click's MCB updates on the live settings (Engine::applySetup
/// calls it on the engine thread).  The host port and address change in
/// `tcp` only: the listener is already open, so they take effect at the
/// next start, as upstream's do.
void applySetup(const Setup& setup, std::uint16_t tcpPort, protocol::Settings& settings,
                host::HostSettings& hostSettings, host::TcpHostServer::Options& tcp);

/// DialogResult.OK (restart the sound card) rather than Ignore: the
/// capture or playback device changed.
[[nodiscard]] bool devicesChanged(const Setup& before, const Setup& after);

}  // namespace ardop::tnc
