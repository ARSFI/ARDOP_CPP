// PTT through a serial port's RTS or DTR line: the part of ARDOP_Win's
// Radio (Radio.vb, 1.0.2.9) the TNC uses when RCB.RadioControl is on.
//
//   initPorts  InitRadioPorts: (re)open the control port and the PTT port
//   ptt        PTT -> PTTRTSDTR, retriggering the 8 s watchdog
//   poll       tmrPTTWatchdog: unkey after 8 s keyed, and again 1 s later
//   close      CloseRadio: unkey, close the ports
//
// CAT PTT (PTTCAT) and C-Media PTT are not ported: the hosts do CAT.  The
// control port is opened as upstream opens it, so a port shared by CAT and
// PTT keeps upstream's line handling, but no CAT is sent on it.
//
// Single-threaded: the engine calls poll() from its loop, where upstream's
// watchdog runs on a timer thread and sleeps the 1 s between the two
// unkeys.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "ardop/rig/serial_port.hpp"

namespace ardop::rig {

/// The RCB fields InitRadioPorts and PTT read ([Radio] defaults).
struct RadioPorts {
    std::string ctrlPort = "None";  // RCB.CtrlPort
    int ctrlPortBaud = 9600;        // RCB.CtrlPortBaud
    bool ctrlPortDtr = true;        // RCB.CtrlPortDTR
    bool ctrlPortRts = true;        // RCB.CtrlPortRTS
    std::string pttPort = "VOX/SignaLink";  // RCB.PTTPort
    bool pttDtr = false;            // RCB.PTTDTR
    bool pttRts = false;            // RCB.PTTRTS
};

class RadioPtt {
public:
    using TimePoint = std::chrono::steady_clock::time_point;
    using Log = std::function<void(std::string_view)>;

    /// tmrPTTWatchdog.Interval, and the wait before the second unkey.
    static constexpr std::chrono::milliseconds kWatchdog{8000};
    static constexpr std::chrono::milliseconds kSecondUnkey{1000};

    explicit RadioPtt(SerialOpener opener = {}, Log log = {});
    ~RadioPtt();
    RadioPtt(const RadioPtt&) = delete;
    RadioPtt& operator=(const RadioPtt&) = delete;

    /// InitRadioPorts.  False with `error` set when a port will not open
    /// (the ports opened before it stay open, as upstream's).
    bool initPorts(const RadioPorts& ports, std::string& error);
    /// PTT: key or unkey on the configured lines.
    void ptt(bool keyed, TimePoint now);
    /// The watchdog; call often (the engine does every turn of its loop).
    void poll(TimePoint now);
    /// CloseRadio: PTT(False), then close the ports.
    void close();

    [[nodiscard]] bool keyed() const noexcept { return keyed_; }
    [[nodiscard]] bool controlPortOpen() const noexcept { return control_ != nullptr; }
    [[nodiscard]] bool pttPortOpen() const noexcept { return pttSerial_ != nullptr; }

private:
    void setLines(bool keyed);
    void log(std::string_view text) const {
        if (log_) log_(text);
    }

    SerialOpener opener_;
    Log log_;
    RadioPorts ports_;
    std::unique_ptr<SerialPort> control_;    // objControlPort
    std::unique_ptr<SerialPort> pttSerial_;  // objPttSerialPort
    bool keyed_ = false;                     // blnLastPTTState
    std::optional<TimePoint> watchdogAt_;    // tmrPTTWatchdog running
    std::optional<TimePoint> secondUnkeyAt_; // the watchdog's Sleep(1000): PTT(False)
    bool warnedNoPort_ = false;
};

}  // namespace ardop::rig
