#include "ardop/rig/radio_ptt.hpp"

namespace ardop::rig {

RadioPtt::RadioPtt(SerialOpener opener, Log log)
    : opener_(opener ? std::move(opener) : SerialOpener(openSerialPort)), log_(std::move(log)) {}

RadioPtt::~RadioPtt() { close(); }

bool RadioPtt::initPorts(const RadioPorts& ports, std::string& error) {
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

void RadioPtt::setLines(bool keyed) {
    // PTTRTSDTR: the PTT port's lines, or the control port's when shared.
    SerialPort* port = ports_.pttPort != ports_.ctrlPort ? pttSerial_.get() : control_.get();
    if (!port) {
        // Upstream throws (the port was never opened).
        if (!warnedNoPort_) log("[Radio.PTT] PTT port " + ports_.pttPort + " is not open");
        warnedNoPort_ = true;
        return;
    }
    bool ok = true;
    if (ports_.pttDtr) ok = port->setDtr(keyed) && ok;
    if (ports_.pttRts) ok = port->setRts(keyed) && ok;
    if (!ok) log(std::string("[Radio.PTT] cannot set the PTT line ") + (keyed ? "on" : "off"));
}

void RadioPtt::ptt(bool keyed, TimePoint now) {
    if (!isSerialPortName(ports_.pttPort)) return;  // VOX, or CAT/CMedia (not ported)
    setLines(keyed);
    keyed_ = keyed;
    if (keyed)
        watchdogAt_ = now + kWatchdog;  // RetriggerPTTWatchdog
    else
        watchdogAt_.reset();
}

void RadioPtt::poll(TimePoint now) {
    if (watchdogAt_ && now >= *watchdogAt_) {
        log("[Radio.tmrPTTWatchdog_Elapsed] PTT Watchdog Timer trip... Force PTT Off");
        ptt(false, now);
        secondUnkeyAt_ = now + kSecondUnkey;
    }
    if (secondUnkeyAt_ && now >= *secondUnkeyAt_) {
        secondUnkeyAt_.reset();
        ptt(false, now);
    }
}

void RadioPtt::close() {
    if (control_ || pttSerial_) ptt(false, TimePoint{});
    watchdogAt_.reset();
    secondUnkeyAt_.reset();
    control_.reset();
    pttSerial_.reset();
}

}  // namespace ardop::rig
