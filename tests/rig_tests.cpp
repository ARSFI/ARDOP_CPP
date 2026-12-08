// The rig module: PTT on a serial port's RTS/DTR as ARDOP_Win's Radio does
// it (InitRadioPorts, PTT/PTTRTSDTR, the 8 s watchdog, CloseRadio), on
// recorded ports; and the system serial port on a pseudo-terminal.

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <thread>
#include <vector>

#include "ardop/rig/radio_ptt.hpp"
#include "ardop/rig/serial_port.hpp"
#include "support/fake_serial.hpp"

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>

#include <cctype>
#include <cstdlib>
#endif

using namespace ardop::rig;
using ardop::test::FakeSerial;
using Strings = std::vector<std::string>;
using namespace std::chrono_literals;

namespace {

const RadioPtt::TimePoint t0 = RadioPtt::TimePoint{} + 1h;

}  // namespace

TEST_CASE("Rig: VOX needs no port, and nothing is keyed") {
    FakeSerial serial;
    RadioPtt radio(serial.opener());
    std::string error;
    CHECK(radio.initPorts(RadioPorts{}, error));  // defaults: control "None", PTT "VOX/SignaLink"
    radio.ptt(true, t0);
    CHECK_FALSE(radio.keyed());
    CHECK(serial.take().empty());
}

TEST_CASE("Rig: a PTT port of its own opens with both lines off and keys the chosen line") {
    FakeSerial serial;
    RadioPtt radio(serial.opener());
    std::string error;
    RadioPorts ports;
    ports.pttPort = "COM5";
    ports.pttRts = true;
    REQUIRE(radio.initPorts(ports, error));
    CHECK(radio.pttPortOpen());
    CHECK_FALSE(radio.controlPortOpen());
    CHECK(serial.take() == Strings{"open COM5 9600 1 dtr=0 rts=0"});
    radio.ptt(true, t0);
    CHECK(radio.keyed());
    radio.ptt(false, t0 + 2s);
    CHECK(serial.take() == Strings{"COM5 rts=1", "COM5 rts=0"});

    // Both lines; InitRadioPorts again closes the old port first.
    ports.pttDtr = true;
    REQUIRE(radio.initPorts(ports, error));
    radio.ptt(true, t0 + 3s);
    CHECK(serial.take() ==
          Strings{"close COM5", "open COM5 9600 1 dtr=0 rts=0", "COM5 dtr=1", "COM5 rts=1"});

    // CloseRadio: PTT(False), then the ports close.
    radio.close();
    CHECK(serial.take() == Strings{"COM5 dtr=0", "COM5 rts=0", "close COM5"});
    CHECK(serial.open == 0);
}

TEST_CASE("Rig: the control port opens as Radio's does, and keys the radio when it is the PTT port too") {
    FakeSerial serial;
    RadioPtt radio(serial.opener());
    std::string error;
    RadioPorts ports;
    ports.ctrlPort = "COM3";
    ports.ctrlPortBaud = 19200;  // DTR and RTS on (the defaults)
    ports.pttPort = "COM3";
    ports.pttDtr = true;
    REQUIRE(radio.initPorts(ports, error));
    CHECK(radio.controlPortOpen());
    CHECK_FALSE(radio.pttPortOpen());
    // Two stop bits; the PTT line starts off, the other stays as set.
    CHECK(serial.take() == Strings{"open COM3 19200 2 dtr=1 rts=1", "COM3 dtr=0"});
    radio.ptt(true, t0);
    radio.ptt(false, t0 + 1s);
    CHECK(serial.take() == Strings{"COM3 dtr=1", "COM3 dtr=0"});

    // A separate PTT port: two ports open.
    ports.pttPort = "COM4";
    ports.pttRts = true;
    REQUIRE(radio.initPorts(ports, error));
    CHECK(serial.open == 2);
    radio.ptt(true, t0 + 2s);
    CHECK(serial.take() == Strings{"close COM3", "open COM3 19200 2 dtr=1 rts=1", "open COM4 9600 1 dtr=0 rts=0",
                                   "COM4 dtr=1", "COM4 rts=1"});
}

TEST_CASE("Rig: a port that will not open fails InitRadioPorts") {
    FakeSerial serial;
    serial.refuse = {"COM9"};
    RadioPtt radio(serial.opener());
    std::string error;
    RadioPorts ports;
    ports.pttPort = "COM9";
    ports.pttRts = true;
    CHECK_FALSE(radio.initPorts(ports, error));
    CHECK(error.find("COM9") != std::string::npos);
    radio.ptt(true, t0);  // upstream throws here; the port logs and carries on
    CHECK(serial.take().empty());

    ports.ctrlPort = "COM9";
    ports.pttPort = "COM2";
    CHECK_FALSE(radio.initPorts(ports, error));
    CHECK(error.find("Control port COM9") != std::string::npos);
    CHECK(serial.take().empty());  // the PTT port is not tried after the control port fails
}

TEST_CASE("Rig: CAT and C-Media PTT are not ported: no port is keyed") {
    FakeSerial serial;
    std::vector<std::string> logged;
    RadioPtt radio(serial.opener(), [&](std::string_view s) { logged.emplace_back(s); });
    std::string error;
    RadioPorts ports;
    ports.pttPort = "CAT PTT";
    ports.ctrlPort = "COM3";
    REQUIRE(radio.initPorts(ports, error));
    serial.take();
    radio.ptt(true, t0);
    CHECK(serial.take().empty());
    CHECK(std::ranges::any_of(logged, [](const std::string& s) { return s.find("not supported") != std::string::npos; }));
}

TEST_CASE("Rig: the PTT watchdog unkeys after 8 s keyed, and again 1 s later") {
    FakeSerial serial;
    RadioPtt radio(serial.opener());
    std::string error;
    RadioPorts ports;
    ports.pttPort = "COM5";
    ports.pttRts = true;
    REQUIRE(radio.initPorts(ports, error));
    serial.take();

    // Keying again retriggers it.
    radio.ptt(true, t0);
    radio.poll(t0 + 7s);
    radio.ptt(true, t0 + 7s);
    radio.poll(t0 + 14s);
    CHECK(radio.keyed());
    radio.poll(t0 + 15s);  // 8 s after the last key
    CHECK_FALSE(radio.keyed());
    radio.poll(t0 + 15s + 999ms);
    radio.poll(t0 + 16s);
    radio.poll(t0 + 30s);
    CHECK(serial.take() == Strings{"COM5 rts=1", "COM5 rts=1", "COM5 rts=0", "COM5 rts=0"});

    // Unkeying stops it.
    radio.ptt(true, t0 + 40s);
    radio.ptt(false, t0 + 41s);
    radio.poll(t0 + 60s);
    CHECK(serial.take() == Strings{"COM5 rts=1", "COM5 rts=0"});
}

// Review 2026-12-07 P3: upstream's watchdog is a timer of its own, so it
// unkeys even when the main thread is stuck.  Here poll() runs on the
// engine thread; the backstop thread covers a stuck engine (here: poll()
// never called), on the real clock.
TEST_CASE("Rig: the backstop unkeys when the watchdog is not polled, and logs at the next poll") {
    FakeSerial serial;
    std::vector<std::string> logged;
    RadioPtt radio(serial.opener(), [&](std::string_view s) { logged.emplace_back(s); }, 50ms);
    std::string error;
    RadioPorts ports;
    ports.pttPort = "COM5";
    ports.pttRts = true;
    REQUIRE(radio.initPorts(ports, error));
    serial.take();
    logged.clear();

    radio.ptt(true, t0);
    const auto start = std::chrono::steady_clock::now();
    while (radio.keyed() && std::chrono::steady_clock::now() - start < 5s) std::this_thread::sleep_for(5ms);
    CHECK_FALSE(radio.keyed());
    CHECK(logged.empty());  // nothing logged from the backstop's thread
    std::this_thread::sleep_for(RadioPtt::kSecondUnkey + 300ms);
    radio.poll(t0 + 1s);  // the engine runs again: the backstop's log, no watchdog of its own
    CHECK(serial.take() == Strings{"COM5 rts=1", "COM5 rts=0", "COM5 rts=0"});
    REQUIRE(logged.size() == 1);
    CHECK(logged[0].find("Force PTT Off") != std::string::npos);

    // A key the engine releases in time leaves the backstop idle.
    radio.ptt(true, t0 + 2s);
    radio.ptt(false, t0 + 3s);
    std::this_thread::sleep_for(200ms);
    radio.poll(t0 + 4s);
    CHECK(serial.take() == Strings{"COM5 rts=1", "COM5 rts=0"});
}

TEST_CASE("Rig: serial port names") {
    CHECK(isSerialPortName("COM3"));
    CHECK_FALSE(isSerialPortName("VOX/SIGNALINK"));
    CHECK_FALSE(isSerialPortName("CAT PTT"));
    CHECK_FALSE(isSerialPortName("None"));
#ifdef _WIN32
    CHECK(resolveSerialPortName("COM12") == "\\\\.\\COM12");
#else
    CHECK(isSerialPortName("/dev/ttyUSB0"));
    CHECK(resolveSerialPortName("/dev/null") == "/dev/null");
    CHECK(resolveSerialPortName("/DEV/NULL") == "/dev/null");  // the host's commands arrive upper-cased
    std::string error;
    CHECK_FALSE(openSerialPort("COM3", {}, error));
    CHECK_FALSE(openSerialPort("/dev/null", {}, error));  // not a terminal
    CHECK(error.find("not a serial port") != std::string::npos);
    CHECK_FALSE(openSerialPort("/dev/no-such-port", {}, error));
#endif
}

#ifndef _WIN32
TEST_CASE("Rig: the system serial port opens a terminal device, by its upper-cased name too") {
    const int master = ::posix_openpt(O_RDWR | O_NOCTTY);
    REQUIRE(master >= 0);
    REQUIRE(::grantpt(master) == 0);
    REQUIRE(::unlockpt(master) == 0);
    const std::string name = ::ptsname(master);
    std::string upperName = name;
    for (auto& c : upperName) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    std::string error;
    for (const auto& n : {name, upperName}) {
        CAPTURE(n);
        auto port = openSerialPort(n, {.baud = 19200, .stopBits = 2, .dtr = true, .rts = false}, error);
        REQUIRE_MESSAGE(port, error);
        // A pseudo-terminal has no modem lines to set; a real port does.
        (void)port->setRts(true);
        (void)port->setRts(false);
    }
    CHECK_FALSE(openSerialPort(name, {.baud = 12345}, error));
    CHECK(error.find("baud") != std::string::npos);
    ::close(master);
}
#endif

TEST_CASE("Rig: serial port names sort with their numbers in order") {
    Strings names{"COM10", "COM2", "/dev/ttyUSB10", "COM1", "/dev/ttyUSB2", "/dev/ttyACM0"};
    std::ranges::sort(names, serialPortNameLess);
    CHECK(names == Strings{"/dev/ttyACM0", "/dev/ttyUSB2", "/dev/ttyUSB10", "COM1", "COM2", "COM10"});
    CHECK_FALSE(serialPortNameLess("COM2", "COM2"));
    CHECK(serialPortNameLess("COM", "COM1"));
    // The system's ports (none on most CI runners): sorted, each one a name
    // InitRadioPorts treats as a serial port.
    const auto ports = serialPortNames();
    CHECK(std::ranges::is_sorted(ports, serialPortNameLess));
    for (const auto& port : ports) CHECK_MESSAGE(isSerialPortName(port), port);
}
