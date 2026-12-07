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
// The engine calls everything, poll() included, from its loop, where
// upstream's watchdog runs on a timer thread and sleeps the 1 s between
// the two unkeys.  So that a stuck engine thread (a device teardown, a
// blocked log sink) cannot hold the radio keyed, a backstop thread on the
// real clock also drops the lines kBackstop after the last key if the
// engine has not: it only unkeys, and what it would log waits for the next
// poll() (review 2026-12-07 P3).
#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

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
    /// The backstop: after the last key, on the real clock, when poll()
    /// has not run the watchdog.
    static constexpr std::chrono::milliseconds kBackstop{kWatchdog + std::chrono::milliseconds(500)};

    explicit RadioPtt(SerialOpener opener = {}, Log log = {}, std::chrono::milliseconds backstop = kBackstop);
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

    [[nodiscard]] bool keyed() const {
        const std::lock_guard lock(mutex_);
        return keyed_;
    }
    [[nodiscard]] bool controlPortOpen() const {
        const std::lock_guard lock(mutex_);
        return control_ != nullptr;
    }
    [[nodiscard]] bool pttPortOpen() const {
        const std::lock_guard lock(mutex_);
        return pttSerial_ != nullptr;
    }

private:
    // With mutex_ held.  setLines returns what to log ("" if nothing).
    [[nodiscard]] std::string setLines(bool keyed);
    void pttLocked(bool keyed, TimePoint now);
    void backstopLoop();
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

    // The backstop thread (started at the first key) and what it shares.
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::thread backstop_;
    std::chrono::milliseconds backstopAfter_;
    std::optional<std::chrono::steady_clock::time_point> backstopAt_, backstopSecondAt_;
    std::vector<std::string> backstopLog_;  // logged by the next poll()
    bool stopping_ = false;
};

}  // namespace ardop::rig
