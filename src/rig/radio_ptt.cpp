#include "ardop/rig/radio_ptt.hpp"

namespace ardop::rig {

RadioPtt::RadioPtt(SerialOpener opener, Log log, std::chrono::milliseconds backstop)
    : opener_(opener ? std::move(opener) : SerialOpener(openSerialPort)),
      log_(std::move(log)),
      backstopAfter_(backstop) {}

RadioPtt::~RadioPtt() {
    close();
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (backstop_.joinable()) backstop_.join();
}

bool RadioPtt::initPorts(const RadioPorts& ports, std::string& error) {
    const std::lock_guard lock(mutex_);
    ports_ = ports;
    pttSerial_.reset();
    control_.reset();
    warnedNoPort_ = false;

    if (isSerialPortName(ports_.ctrlPort)) {
        // 8 data bits, two stop bits, no parity, no handshake.
        const SerialSettings s{.baud = ports_.ctrlPortBaud, .stopBits = 2, .dtr = ports_.ctrlPortDtr,
                               .rts = ports_.ctrlPortRts};
        control_ = opener_(ports_.ctrlPort, s, error);
        if (!control_) {
            error = "Control port " + ports_.ctrlPort + " Failed to open: " + error;
            log("[Radio.InitRadioPorts] " + error);
            return false;
        }
        log("[Radio.InitRadioPorts] Control port " + ports_.ctrlPort + " opened.");
    }

    if (isSerialPortName(ports_.pttPort) && ports_.pttPort != ports_.ctrlPort) {
        pttSerial_ = opener_(ports_.pttPort, SerialSettings{}, error);  // DTR and RTS off
        if (!pttSerial_) {
            error = "PTT port " + ports_.pttPort + " Failed to open: " + error;
            log("[Radio.InitRadioPorts] " + error);
            return false;
        }
        log("[Radio.InitRadioPorts] PTT port " + ports_.pttPort + " opened.");
    } else if (isSerialPortName(ports_.pttPort) && control_) {
        // The control port keys the radio too: PTT lines start unkeyed.
        if (ports_.pttDtr) control_->setDtr(false);
        if (ports_.pttRts) control_->setRts(false);
    } else if (ports_.pttPort.starts_with("CAT") || ports_.pttPort == "CMedia") {
        log("[Radio.InitRadioPorts] PTT by " + ports_.pttPort +
            " is not supported: the radio will not be keyed (use RTS/DTR, VOX, or the host's PTT)");
    }
    return true;
}

std::string RadioPtt::setLines(bool keyed) {
    // PTTRTSDTR: the PTT port's lines, or the control port's when shared.
    SerialPort* port = ports_.pttPort != ports_.ctrlPort ? pttSerial_.get() : control_.get();
    if (!port) {
        // Upstream throws (the port was never opened).
        if (warnedNoPort_) return {};
        warnedNoPort_ = true;
        return "[Radio.PTT] PTT port " + ports_.pttPort + " is not open";
    }
    bool ok = true;
    if (ports_.pttDtr) ok = port->setDtr(keyed) && ok;
    if (ports_.pttRts) ok = port->setRts(keyed) && ok;
    if (!ok) return std::string("[Radio.PTT] cannot set the PTT line ") + (keyed ? "on" : "off");
    return {};
}

void RadioPtt::ptt(bool keyed, TimePoint now) {
    const std::lock_guard lock(mutex_);
    pttLocked(keyed, now);
}

void RadioPtt::pttLocked(bool keyed, TimePoint now) {
    if (!isSerialPortName(ports_.pttPort)) return;  // VOX, or CAT/CMedia (not ported)
    if (const auto text = setLines(keyed); !text.empty()) log(text);
    keyed_ = keyed;
    if (keyed) {
        watchdogAt_ = now + kWatchdog;  // RetriggerPTTWatchdog
        backstopAt_ = std::chrono::steady_clock::now() + backstopAfter_;
        backstopSecondAt_.reset();
        if (!backstop_.joinable()) backstop_ = std::thread([this] { backstopLoop(); });
        wake_.notify_all();
    } else {
        watchdogAt_.reset();
        backstopAt_.reset();
    }
}

void RadioPtt::poll(TimePoint now) {
    std::vector<std::string> fromBackstop;
    {
        const std::lock_guard lock(mutex_);
        fromBackstop.swap(backstopLog_);
        if (watchdogAt_ && now >= *watchdogAt_) {
            log("[Radio.tmrPTTWatchdog_Elapsed] PTT Watchdog Timer trip... Force PTT Off");
            pttLocked(false, now);
            secondUnkeyAt_ = now + kSecondUnkey;
        }
        if (secondUnkeyAt_ && now >= *secondUnkeyAt_) {
            secondUnkeyAt_.reset();
            pttLocked(false, now);
        }
    }
    for (const auto& text : fromBackstop) log(text);
}

void RadioPtt::close() {
    const std::lock_guard lock(mutex_);
    if (control_ || pttSerial_) pttLocked(false, TimePoint{});
    watchdogAt_.reset();
    secondUnkeyAt_.reset();
    backstopAt_.reset();
    backstopSecondAt_.reset();
    control_.reset();
    pttSerial_.reset();
}

void RadioPtt::backstopLoop() {
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        const auto next = backstopAt_ ? backstopAt_ : backstopSecondAt_;
        if (!next) {
            wake_.wait(lock);
            continue;
        }
        wake_.wait_until(lock, *next);
        const auto now = std::chrono::steady_clock::now();
        if (backstopAt_ && now >= *backstopAt_) {
            // The engine has not run the watchdog in time: unkey here, and
            // again 1 s later, as tmrPTTWatchdog does.
            backstopAt_.reset();
            if (keyed_) {
                if (const auto text = setLines(false); !text.empty()) backstopLog_.push_back(text);
                keyed_ = false;
                watchdogAt_.reset();
                secondUnkeyAt_.reset();
                backstopSecondAt_ = now + kSecondUnkey;
                backstopLog_.emplace_back(
                    "[Radio.tmrPTTWatchdog_Elapsed] PTT Watchdog Timer trip (the TNC loop was not running)... Force PTT Off");
            }
        } else if (!backstopAt_ && backstopSecondAt_ && now >= *backstopSecondAt_) {
            backstopSecondAt_.reset();
            if (!keyed_) {
                if (const auto text = setLines(false); !text.empty()) backstopLog_.push_back(text);
            }
        }
    }
}

}  // namespace ardop::rig
