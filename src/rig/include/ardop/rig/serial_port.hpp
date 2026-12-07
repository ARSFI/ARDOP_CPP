// A serial port as ARDOP_Win's Radio uses System.IO.Ports.SerialPort for
// PTT: opened with a baud rate and stop bits, and its DTR and RTS lines set.
//
// Port names are upstream's "COMn" (Windows), or on macOS and Linux a
// device path ("/dev/ttyUSB0").  The host's commands arrive upper-cased, so
// a path is matched to the device's own spelling (resolveSerialPortName).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ardop::rig {

/// The SerialPort properties Radio.InitRadioPorts sets (SerialPort's own
/// defaults otherwise: 9600 baud, 8 data bits, no parity, one stop bit).
struct SerialSettings {
    int baud = 9600;
    int stopBits = 1;  // 1 or 2
    bool dtr = false;  // DtrEnable
    bool rts = false;  // RtsEnable
};

class SerialPort {
public:
    virtual ~SerialPort() = default;
    /// DtrEnable / RtsEnable.  False if the device refused.
    virtual bool setDtr(bool on) = 0;
    virtual bool setRts(bool on) = 0;
};

/// Opens a port: the system's (openSerialPort), or a test's.  Null with
/// `error` set on failure.
using SerialOpener =
    std::function<std::unique_ptr<SerialPort>(const std::string& name, const SerialSettings&, std::string& error)>;

[[nodiscard]] std::unique_ptr<SerialPort> openSerialPort(const std::string& name, const SerialSettings& settings,
                                                         std::string& error);

/// Upstream's test for a serial port, RCB.PTTPort.StartsWith("COM"),
/// widened to device paths ("/...") on macOS and Linux.
[[nodiscard]] bool isSerialPortName(std::string_view name) noexcept;

/// What openSerialPort opens for a name.  Windows: "\\.\COMn" (so COM10 and
/// above work).  Elsewhere the path, each part spelt as on disk when only
/// its case differs ("/DEV/TTYUSB0" -> "/dev/ttyUSB0").
[[nodiscard]] std::string resolveSerialPortName(std::string_view name);

/// SerialPort.GetPortNames, for the radio form's port lists.  Windows: the
/// values of HKLM\HARDWARE\DEVICEMAP\SERIALCOMM (as .NET reads them).
/// macOS: /dev/cu.*.  Linux: /dev/<name> for each /sys/class/tty entry
/// backed by a device (ttyUSB, ttyACM, ttyS and the like).  Sorted with
/// numbers in order (COM2 before COM10); empty if none or on error.
[[nodiscard]] std::vector<std::string> serialPortNames();

/// The order serialPortNames sorts in: text, with runs of digits compared
/// as numbers.
[[nodiscard]] bool serialPortNameLess(std::string_view a, std::string_view b) noexcept;

}  // namespace ardop::rig
