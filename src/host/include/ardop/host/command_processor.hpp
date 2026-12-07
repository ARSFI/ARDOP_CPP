// The host command interpreter: HostInterfaceNoIPWorks.ProcessCommandFromHost
// (ARDOP_Win 1.0.2.9).
//
// One command line in (as the host sent it, without the CR); replies go to
// the Modem's HostSink in the order upstream sends them, interleaved with
// what the Modem itself reports while running the command (BUFFER, NEWSTATE).
// The text is upstream's before SendCommandToHost's Trim.ToUpper, which the
// transport applies (HostLink); compare replies after that.
//
// Checked step by step against the unmodified VB (`ardopwin-harness
// host-script`, tests/vectors/ardop_win_host).  Where upstream throws out of
// ProcessCommandFromHost (and so jams its command port: the line stays in
// the buffer and is parsed again on every read), the port replies as
// docs/PORTING.md lists instead.
#pragma once

#include <string>
#include <string_view>

#include "ardop/protocol/modem.hpp"

namespace ardop::host {

/// MCB/RCB fields only the host interface reads and writes.
struct HostSettings {
    std::string captureDevice;   // MCB.CaptureDevice
    std::string playbackDevice;  // MCB.PlaybackDevice
    int driveLevel = 90;         // MCB.DriveLevel, 0-100
    bool commandTrace = false;   // MCB.CommandTrace
    bool debugLog = true;        // MCB.DebugLog
    double displayFreq = 0;      // MCB.DisplayFreq (DISPLAY)
    bool setupMenu = true;       // SetupMenu.Enabled
    std::string versionText;     // VERSION's argument; empty: "ARDOP_CPP_<version>"

    /// RCB (Radio.vb rig control).  The port keeps the values and answers as
    /// upstream does; of the rig it drives only PTT on a serial port's RTS
    /// or DTR line (Environment::initRadioPorts), not CAT (the hosts do
    /// CAT).  RCB.RadioControl is the Modem's Settings::radioControl.
    struct Radio {
        bool present = false;    // objRadio IsNot Nothing (RADIOCTRL TRUE creates it)
        std::string mode;        // RCB.Mode
        std::string ctrlPort;    // RCB.CtrlPort
        int ctrlPortBaud = 0;    // RCB.CtrlPortBaud
        bool ctrlPortRts = false;
        bool ctrlPortDtr = false;
        int ant = 0;
        int filter = 0;
        int frequency = 0;
        std::string model;
        std::string icomAdd;
        bool internalSoundCard = false;
        std::string pttPort;
        bool pttRts = false;
        bool pttDtr = false;
        bool menu = true;  // RadioMenu.Enabled
    } radio;
};

/// What the application does for the commands that reach beyond the modem.
class Environment {
public:
    virtual ~Environment() = default;
    /// Main.CaptureDevices / PlaybackDevices: device names, comma separated.
    [[nodiscard]] virtual std::string captureDevices() const { return {}; }
    [[nodiscard]] virtual std::string playbackDevices() const { return {}; }
    /// Main.blnCodecStarted.
    [[nodiscard]] virtual bool codecStarted() const { return true; }
    /// Main.StartCodec / StopCodec: false with `fault` set on failure.
    virtual bool startCodec(std::string& /*fault*/) { return true; }
    virtual bool stopCodec(std::string& /*fault*/) { return true; }
    /// CLOSE: Main.blnClosing (the application shuts down).
    virtual void close() {}
    /// objRadio.InitRadioPorts, with the HostSettings' RCB fields: false
    /// with `fault` set if a port will not open.
    virtual bool initRadioPorts(std::string& /*fault*/) { return true; }
    /// RADIOCTRL FALSE: objRadio = Nothing.  Upstream leaves its ports to
    /// the garbage collector; the port unkeys and closes them.
    virtual void closeRadio() {}
};

class CommandProcessor {
public:
    /// `host` is the sink the Modem reports to, so replies and the Modem's
    /// own reports reach the host in order.
    CommandProcessor(protocol::Modem& modem, protocol::HostSink& host, Environment& environment,
                     HostSettings& settings);

    /// objTCPIPCmd_OnDataIn's handling of one line: ToUpper.Trim, then
    /// ProcessCommandFromHost.
    void process(std::string_view line);

    [[nodiscard]] const HostSettings& settings() const noexcept { return settings_; }

private:
    void reply(std::string_view text);
    [[nodiscard]] std::string versionText() const;

    protocol::Modem& modem_;
    protocol::HostSink& host_;
    Environment& env_;
    HostSettings& settings_;
};

/// The radio models RADIOMODEL accepts and RADIOMODELS lists
/// (Radio.strSupportedRadios), in upstream's order and spelling.
[[nodiscard]] std::string_view supportedRadios() noexcept;

}  // namespace ardop::host
