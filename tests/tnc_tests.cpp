// ardop-tnc end to end: two TNC engines joined by loopback audio on a
// virtual clock, each driven over real TCP by a scripted host: connect,
// send data, disconnect.  Also the command line and the INI file.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "ardop/audio/paced_port.hpp"
#include "ardop/audio/wav.hpp"
#include "ardop/core/version.hpp"
#include "ardop/protocol/monitor.hpp"
#include "debug_log.hpp"
#include "engine.hpp"
#include "options.hpp"
#include "radio_setup.hpp"
#include "setup.hpp"
#include "support/fake_serial.hpp"
#include "support/tcp_client.hpp"

using namespace ardop;
using namespace std::chrono_literals;
using ardop::test::TcpClient;

namespace {

struct ScriptedHost {
    TcpClient cmd, data;
    std::string replies;            // command port, CR -> '\n'
    std::vector<std::uint8_t> got;  // data port, raw
    void drain() {
        for (const auto b : cmd.drain()) replies.push_back(b == '\r' ? '\n' : static_cast<char>(b));
        const auto d = data.drain();
        got.insert(got.end(), d.begin(), d.end());
    }
    [[nodiscard]] bool saw(std::string_view line) const {
        return replies.find(std::string(line) + "\n") != std::string::npos;
    }
    void send(std::string_view command) { cmd.send(std::string(command) + "\r"); }
    void sendData(std::string_view bytes) {
        std::string framed;
        framed.push_back(static_cast<char>((bytes.size() >> 8) & 0xFF));
        framed.push_back(static_cast<char>(bytes.size() & 0xFF));
        framed.append(bytes);
        data.send(framed);
    }
    /// The ARQ data received, without the framing and tags.
    [[nodiscard]] std::string arqData() const {
        std::string out;
        for (std::size_t i = 0; i + 2 <= got.size();) {
            const std::size_t n = (std::size_t{got[i]} << 8) | got[i + 1];
            if (i + 2 + n > got.size()) break;
            const std::string block(got.begin() + static_cast<std::ptrdiff_t>(i + 2),
                                    got.begin() + static_cast<std::ptrdiff_t>(i + 2 + n));
            if (block.starts_with("ARQ")) out += block.substr(3);
            i += 2 + n;
        }
        return out;
    }
};

struct Bench {
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    audio::PacedAudioPort audioA{[this] { return t; }}, audioB{[this] { return t; }};
    tnc::Engine a, b;
    ScriptedHost hostA, hostB;

    static tnc::EngineOptions options() {
        tnc::EngineOptions o;
        o.tcp = {"127.0.0.1", 0};
        o.codecStartDelay = 0ms;
        o.exitWhenHostLeaves = false;
        return o;
    }
    Bench() : a(options(), audioA, [this] { return t; }), b(options(), audioB, [this] { return t; }) {
        audio::PacedAudioPort::connect(audioA, audioB);
        std::string error;
        REQUIRE_MESSAGE(a.start(error), error);
        REQUIRE_MESSAGE(b.start(error), error);
        REQUIRE(hostA.cmd.connect(a.server().commandPort()));
        REQUIRE(hostA.data.connect(a.server().dataPort()));
        REQUIRE(hostB.cmd.connect(b.server().commandPort()));
        REQUIRE(hostB.data.connect(b.server().dataPort()));
        REQUIRE(runUntil([&] { return a.server().dataConnected() && b.server().dataConnected(); }, 1s));
    }
    void step() {
        t += 10ms;
        a.service(0ms);
        b.service(0ms);
        hostA.drain();
        hostB.drain();
    }
    bool runUntil(const std::function<bool()>& done, std::chrono::milliseconds limit) {
        const auto end = t + limit;
        while (!done()) {
            if (t > end) return false;
            step();
        }
        return true;
    }
};

}  // namespace

TEST_CASE("ardop-tnc: two TNCs on loopback audio, driven over TCP: connect, send, disconnect") {
    Bench bench;
    auto& hA = bench.hostA;
    auto& hB = bench.hostB;
    hA.send("MYCALL W1AW");
    hA.send("PROTOCOLMODE ARQ");
    hB.send("mycall k1abc");
    hB.send("protocolmode arq");
    REQUIRE(bench.runUntil([&] { return hA.saw("PROTOCOLMODE NOW ARQ") && hB.saw("PROTOCOLMODE NOW ARQ"); }, 1s));
    CHECK(bench.a.codecRunning());

    const std::string message = "Hello from W1AW over ARDOP, end to end through ardop-tnc. " + std::string(200, '*');
    hA.sendData(message);
    REQUIRE(bench.runUntil([&] { return hA.saw("BUFFER " + std::to_string(message.size())); }, 1s));

    hA.send("ARQCALL K1ABC 5");
    REQUIRE(bench.runUntil([&] { return hA.saw("CONNECTED K1ABC 2000") && hB.saw("CONNECTED W1AW 2000"); }, 30s));
    CHECK(hA.saw("PTT TRUE"));  // keying goes to the host (no radio control)
    CHECK(hB.saw("NEWSTATE IRS"));

    REQUIRE(bench.runUntil([&] { return hB.arqData() == message; }, 60s));
    REQUIRE(bench.runUntil([&] { return hA.saw("BUFFER 0"); }, 30s));

    hA.send("DISCONNECT");
    REQUIRE(bench.runUntil([&] { return hA.saw("DISCONNECTED") && hB.saw("DISCONNECTED"); }, 60s));
    REQUIRE(bench.runUntil([&] { return bench.a.modem().protocolState() == protocol::ProtocolState::disc; }, 10s));
    CHECK(bench.b.modem().protocolState() == protocol::ProtocolState::disc);
    CHECK(bench.t - (protocol::TimePoint{} + 24h) < 60s);  // about 26 s of air time
}

// Review 2026-12-07 I4 (not upstream: ARDOP_Win exits when the host goes).
// With --keep-listening, a TNC whose host has gone ends the session at once
// rather than ACKing data no one receives, and answers no calls until a
// host connects again; LISTEN then comes back as it was.
TEST_CASE("ardop-tnc: --keep-listening without a host ends the session and stops answering calls") {
    Bench bench;
    auto& hA = bench.hostA;
    auto& hB = bench.hostB;
    hA.send("MYCALL W1AW");
    hA.send("PROTOCOLMODE ARQ");
    hB.send("MYCALL K1ABC");
    hB.send("PROTOCOLMODE ARQ");
    REQUIRE(bench.runUntil([&] { return hA.saw("PROTOCOLMODE NOW ARQ") && hB.saw("PROTOCOLMODE NOW ARQ"); }, 1s));
    hA.sendData(std::string(4000, 'x'));
    hA.send("ARQCALL K1ABC 5");
    REQUIRE(bench.runUntil([&] { return hB.saw("CONNECTED W1AW 2000") && !hB.arqData().empty(); }, 60s));
    REQUIRE(bench.b.modem().protocolState() == protocol::ProtocolState::irs);

    // B's host dies mid-transfer.
    hB.cmd.close();
    hB.data.close();
    REQUIRE(bench.runUntil([&] { return bench.b.modem().protocolState() == protocol::ProtocolState::disc; }, 2s));
    CHECK_FALSE(bench.b.modem().listen());
    CHECK(bench.b.modem().outbound().queued() == 0);
    // A gets no more ACKs and gives the session up.
    REQUIRE(bench.runUntil([&] { return bench.a.modem().protocolState() == protocol::ProtocolState::disc; }, 200s));

    // A new call is not answered while B has no host.
    hA.replies.clear();
    hA.send("ARQCALL K1ABC 3");
    REQUIRE(bench.runUntil([&] { return hA.saw("NEWSTATE DISC") || hA.saw("CONNECTED K1ABC 2000"); }, 60s));
    CHECK_FALSE(hA.saw("CONNECTED K1ABC 2000"));
    CHECK(bench.b.modem().protocolState() == protocol::ProtocolState::disc);

    // The next host gets LISTEN back as it was.
    REQUIRE(hB.cmd.connect(bench.b.server().commandPort()));
    REQUIRE(bench.runUntil([&] { return bench.b.modem().listen(); }, 1s));
    // ... and its first call is answered and stays up (no ABORT left set).
    hA.replies.clear();
    hA.send("ARQCALL K1ABC 5");
    REQUIRE(bench.runUntil([&] { return hA.saw("CONNECTED K1ABC 2000"); }, 60s));
    bench.runUntil([] { return false; }, 5s);
    CHECK(bench.b.modem().connected());
}

TEST_CASE("ardop-tnc: CLOSE ends the TNC, and the codec starts on time or on CODEC TRUE") {
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    audio::PacedAudioPort port([&] { return t; });
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 2000ms;
    tnc::Engine e(o, port, [&] { return t; });
    std::string error;
    REQUIRE(e.start(error));
    TcpClient cmd;
    REQUIRE(cmd.connect(e.server().commandPort()));
    for (int i = 0; i < 100 && !e.server().commandConnected(); ++i) e.service(5ms);
    t += 1900ms;
    e.service(0ms);
    CHECK_FALSE(e.codecRunning());
    t += 200ms;
    e.service(0ms);
    CHECK(e.codecRunning());
    CHECK(port.running());
    cmd.send("CODEC FALSE\r");
    for (int i = 0; i < 100 && e.codecRunning(); ++i) e.service(5ms);
    CHECK_FALSE(port.running());
    CHECK(e.modem().protocolState() == protocol::ProtocolState::offline);
    cmd.send("CLOSE\r");
    for (int i = 0; i < 100 && e.running(); ++i) e.service(5ms);
    CHECK_FALSE(e.running());
}

TEST_CASE("ardop-tnc: the host leaving ends the TNC, as ARDOP_Win") {
    audio::PacedAudioPort port;
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    tnc::Engine e(o, port);
    std::string error;
    REQUIRE(e.start(error));
    TcpClient cmd;
    REQUIRE(cmd.connect(e.server().commandPort()));
    for (int i = 0; i < 200 && !e.server().commandConnected(); ++i) e.service(5ms);
    REQUIRE(e.server().commandConnected());
    cmd.close();
    for (int i = 0; i < 200 && e.running(); ++i) e.service(5ms);
    CHECK_FALSE(e.running());
}

TEST_CASE("ardop-tnc: command line as a host launches ARDOP_Win") {
    std::string error;
    auto c = tnc::parseCommandLine({"TCPIP", "8600", "127.0.0.2"}, error);
    REQUIRE(c);
    CHECK(c->engine.tcp.port == 8600);
    CHECK(c->engine.tcp.address == "127.0.0.2");
    CHECK(c->engine.codecStartDelay == 10000ms);  // tmrStartCODEC with a command line
    CHECK(c->engine.exitWhenHostLeaves);
    CHECK(c->hostLaunched);

    c = tnc::parseCommandLine({"--port", "9000", "--keep-listening"}, error);
    REQUIRE(c);
    CHECK(c->engine.tcp.port == 9000);
    CHECK(c->engine.tcp.address == "127.0.0.1");
    CHECK(c->engine.codecStartDelay == 2000ms);
    CHECK_FALSE(c->engine.exitWhenHostLeaves);
    CHECK_FALSE(c->hostLaunched);

    CHECK_FALSE(tnc::parseCommandLine({"TCPIP", "x", "127.0.0.1"}, error));
    CHECK_FALSE(tnc::parseCommandLine({"--bogus"}, error));
    CHECK(error.find("--bogus") != std::string::npos);
    CHECK_FALSE(tnc::parseCommandLine({"--port"}, error));

    c = tnc::parseCommandLine({"--capture", "USB Audio CODEC", "--playback", "Speakers (USB Audio CODEC)", "--audio", "null"},
                              error);
    REQUIRE(c);
    CHECK(c->engine.hostSettings.captureDevice == "USB Audio CODEC");
    CHECK(c->engine.hostSettings.playbackDevice == "Speakers (USB Audio CODEC)");
    CHECK(c->nullAudio);
    CHECK_FALSE(tnc::parseCommandLine({"--audio", "pulse"}, error));
    c = tnc::parseCommandLine({"--audio-backend", "alsa"}, error);
    REQUIRE(c);
    CHECK(c->audioBackend == "alsa");
    // --data-dir: the INI beside the program, as ARDOP_Win; read if it is there.
    c = tnc::parseCommandLine({"TCPIP", "8515", "127.0.0.1", "--data-dir", "no such folder"}, error, "default.ini");
    REQUIRE(c);
    CHECK(c->dataDir == "no such folder");
    CHECK(std::filesystem::path(c->iniPath) == std::filesystem::path("no such folder") / "ARDOP_Win TNC.ini");
    CHECK_FALSE(tnc::parseCommandLine({"--data-dir"}, error));
    c = tnc::parseCommandLine({"--list-devices"}, error);
    REQUIRE(c);
    CHECK(c->listDevices);
}

TEST_CASE("ardop-tnc: settings from ARDOP_Win's INI file") {
    tnc::EngineOptions o;
    tnc::applyIni("[ARDOP_Win TNC]\r\n"
                  "Callsign=w1aw\r\n"
                  "Protoco Mode=ARQ\r\n"
                  "ARQBandwidth=2000MAX\r\n"
                  "LeaderLength=240\r\n"
                  "DriveLevel=75\r\n"
                  "EnableCWID=False\r\n"
                  "CommandTrace=True\r\n"
                  "TCPIP Port=8520\r\n"
                  "TCPIP Address=0.0.0.0\r\n"
                  "Accum Stats=False\r\n"
                  "[Other]\r\n"
                  "Callsign=NOPE\r\n",
                  o);
    CHECK(o.settings.callsign == "W1AW");
    CHECK(o.settings.protocolMode == protocol::ProtocolMode::arq);
    CHECK(o.settings.arqBandwidth == "2000MAX");
    CHECK(o.settings.leaderLength == 240);
    CHECK(o.hostSettings.driveLevel == 75);
    CHECK_FALSE(o.settings.cwid);
    CHECK(o.hostSettings.commandTrace);
    CHECK(o.tcp.port == 8520);
    CHECK(o.tcp.address == "0.0.0.0");
    CHECK_FALSE(o.settings.accumulateStats);
    CHECK(o.settings.fecMode == "4PSK.500.100");  // untouched default

    // [Radio]: Radio.GetRadioSettings' keys and defaults.
    tnc::EngineOptions r;
    tnc::applyIni("", r);
    CHECK_FALSE(r.settings.radioControl);
    CHECK(r.hostSettings.radio.pttPort == "VOX/SignaLink");
    CHECK(r.hostSettings.radio.ctrlPort == "None");
    CHECK(r.hostSettings.radio.ctrlPortBaud == 9600);
    CHECK(r.hostSettings.radio.ctrlPortDtr);
    CHECK(r.hostSettings.radio.ctrlPortRts);
    CHECK_FALSE(r.hostSettings.radio.pttRts);
    CHECK(r.hostSettings.radio.model == "none");
    CHECK(r.hostSettings.radio.icomAdd == "00");
    tnc::applyIni("[Radio]\r\n"
                  "Enable Radio Control=True\r\n"
                  "PTT Control Port=COM7\r\n"
                  "KeyPTT RTS=False\r\n"
                  "KeyPTT DTR=True\r\n"
                  "Control Baud=4800\r\n"
                  "Icom Address= 7c \r\n",
                  r);
    CHECK(r.settings.radioControl);
    CHECK(r.hostSettings.radio.pttPort == "COM7");
    CHECK(r.hostSettings.radio.pttDtr);
    CHECK_FALSE(r.hostSettings.radio.pttRts);
    CHECK(r.hostSettings.radio.ctrlPortBaud == 4800);
    CHECK(r.hostSettings.radio.icomAdd == "7C");
}

TEST_CASE("ardop-tnc: --ptt keys the radio on a serial port's line") {
    std::string error;
    auto c = tnc::parseCommandLine({"--ptt", "/dev/ttyUSB0"}, error);
    REQUIRE(c);
    CHECK(c->engine.settings.radioControl);
    CHECK(c->engine.hostSettings.radio.pttPort == "/dev/ttyUSB0");
    CHECK(c->engine.hostSettings.radio.pttRts);
    CHECK_FALSE(c->engine.hostSettings.radio.pttDtr);
    c = tnc::parseCommandLine({"--ptt", "COM4", "--ptt-line", "both"}, error);
    REQUIRE(c);
    CHECK(c->engine.hostSettings.radio.pttRts);
    CHECK(c->engine.hostSettings.radio.pttDtr);
    c = tnc::parseCommandLine({"--ptt", "COM4", "--ptt-line", "dtr"}, error);
    REQUIRE(c);
    CHECK_FALSE(c->engine.hostSettings.radio.pttRts);
    CHECK(c->engine.hostSettings.radio.pttDtr);
    CHECK_FALSE(tnc::parseCommandLine({"--ptt-line", "rts"}, error));
    CHECK_FALSE(tnc::parseCommandLine({"--ptt", "COM4", "--ptt-line", "cts"}, error));
    c = tnc::parseCommandLine({}, error);  // no --ptt, no INI: the host keys the radio
    REQUIRE(c);
    CHECK_FALSE(c->engine.settings.radioControl);
}

TEST_CASE("ardop-tnc: with radio control on, the TNC keys a serial port instead of asking the host") {
    test::FakeSerial serial;
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    audio::PacedAudioPort audio{[&] { return t; }};
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 0ms;
    o.exitWhenHostLeaves = false;
    o.serialOpener = serial.opener();
    tnc::applyIni("[Radio]\nEnable Radio Control=True\nPTT Control Port=COM5\nKeyPTT RTS=True\n", o);
    tnc::Engine engine(o, audio, [&] { return t; });
    std::string error;
    REQUIRE_MESSAGE(engine.start(error), error);
    CHECK(engine.radio().pttPortOpen());  // Main_Load: InitRadioPorts
    ScriptedHost host;
    REQUIRE(host.cmd.connect(engine.server().commandPort()));
    REQUIRE(host.data.connect(engine.server().dataPort()));
    const auto run = [&](const std::function<bool()>& done, std::chrono::milliseconds limit) {
        for (const auto end = t + limit; t < end; t += 10ms) {
            engine.service(0ms);
            host.drain();
            if (done()) return true;
        }
        return false;
    };
    REQUIRE(run([&] { return engine.server().dataConnected() && engine.codecRunning(); }, 2s));
    host.send("MYCALL W1AW");
    host.send("SENDID");
    REQUIRE(run([&] { return std::ranges::count(serial.events, std::string("COM5 rts=0")) >= 2; }, 10s));
    // Codec start's insurance unkey, then the ID frame keyed and unkeyed.
    CHECK(serial.events == std::vector<std::string>{"open COM5 9600 1 dtr=0 rts=0", "COM5 rts=0", "COM5 rts=1",
                                                    "COM5 rts=0"});
    CHECK(host.replies.find("PTT TRUE") == std::string::npos);
    serial.take();

    // RADIOPTT re-initialises the ports; a port that will not open still
    // answers NOW (upstream ignores InitRadioPorts' result there), but
    // RADIOCTRLPORT reports it.
    serial.refuse = {"COM9"};
    host.send("RADIOPTT COM6");
    host.send("RADIOCTRLPORT COM9");
    host.send("RADIOCTRL FALSE");
    REQUIRE(run([&] { return host.saw("RADIOCTRL NOW FALSE"); }, 1s));
    CHECK(host.saw("RADIOPTT NOW COM6"));
    CHECK(host.saw("FAULT SYNTAX OR PORT ERROR:RADIOCTRLPORT COM9"));
    CHECK(serial.take() == std::vector<std::string>{"close COM5", "open COM6 9600 1 dtr=0 rts=0", "close COM6"});
    CHECK(serial.open == 0);
    // Radio control off: PTT goes to the host again.
    host.send("SENDID");
    REQUIRE(run([&] { return host.saw("PTT TRUE"); }, 5s));
    CHECK(serial.events.empty());
    engine.shutdown();
}

namespace {

// An audio port that can fail or go quiet on demand.
struct FlakyPort final : audio::AudioPort {
    bool running = false, broken = false, quiet = false;
    bool stuck = false;  // playback takes samples and never plays them
    std::size_t held = 0;
    int starts = 0;
    std::string capture, playback;
    std::size_t readCapture(std::span<std::int16_t> out) override {
        if (!running || quiet) return 0;
        const auto n = std::min<std::size_t>(out.size(), 120);
        std::fill_n(out.begin(), n, std::int16_t{0});
        return n;
    }
    std::size_t writePlayback(std::span<const std::int16_t> s) override {
        if (stuck) held += s.size();
        return s.size();
    }
    std::size_t playbackPending() const override { return held; }
    void discardPlayback() override { held = 0; }
    bool start(std::string&) override {
        ++starts;
        running = true;
        broken = false;
        return true;
    }
    void stop() override {
        running = false;
        held = 0;
    }
    void selectDevices(std::string_view c, std::string_view p) override {
        capture = c;
        playback = p;
    }
    bool failed() const override { return broken; }
};

}  // namespace

TEST_CASE("ardop-tnc: a sound device that stops, or goes quiet for 10 s, is restarted") {
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    FlakyPort port;
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 0ms;
    o.hostSettings.captureDevice = "USB AUDIO CODEC";
    tnc::Engine e(o, port, [&] { return t; });
    std::string error;
    REQUIRE(e.start(error));
    const auto run = [&](std::chrono::milliseconds span) {
        for (const auto end = t + span; t < end; t += 10ms) e.service(0ms);
    };
    run(100ms);
    REQUIRE(port.starts == 1);
    CHECK(port.capture == "USB AUDIO CODEC");  // MCB.CaptureDevice reaches the port

    port.broken = true;  // unplugged
    run(100ms);
    CHECK_FALSE(e.codecRunning());
    CHECK(e.modem().protocolState() == protocol::ProtocolState::offline);
    run(2s);
    CHECK(port.starts == 2);
    CHECK(e.codecRunning());
    CHECK(e.modem().protocolState() == protocol::ProtocolState::disc);

    port.quiet = true;  // no samples
    run(9s);
    CHECK(e.codecRunning());
    run(2s);
    CHECK_FALSE(e.codecRunning());
    port.quiet = false;
    run(1500ms);
    CHECK(port.starts == 3);
    CHECK(e.codecRunning());
}

// Review 2026-12-07 I2 (not upstream: ARDOP_Win polls DirectSound and
// waits at most 10 s in SendFrame): a playback device that stops taking
// samples without reporting it, while capture goes on, must not keep the
// radio keyed.  2 s past the frame's length the codec is restarted, which
// sends PTT FALSE first.
TEST_CASE("ardop-tnc: a frame that never finishes playing releases PTT and restarts the codec") {
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    FlakyPort port;
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 0ms;
    o.exitWhenHostLeaves = false;
    tnc::Engine e(o, port, [&] { return t; });
    std::string error;
    REQUIRE(e.start(error));
    ScriptedHost host;
    REQUIRE(host.cmd.connect(e.server().commandPort()));
    REQUIRE(host.data.connect(e.server().dataPort()));
    const auto run = [&](const std::function<bool()>& done, std::chrono::milliseconds limit) {
        for (const auto end = t + limit; t < end; t += 10ms) {
            e.service(0ms);
            host.drain();
            if (done()) return true;
        }
        return false;
    };
    REQUIRE(run([&] { return e.server().dataConnected() && e.codecRunning(); }, 2s));
    REQUIRE(port.starts == 1);

    port.stuck = true;
    host.send("MYCALL W1AW");
    host.send("CWID FALSE");  // the ID frame alone
    host.send("SENDID");
    REQUIRE(run([&] { return host.saw("PTT TRUE"); }, 2s));
    const auto keyed = t;
    REQUIRE(run([&] { return host.saw("PTT FALSE"); }, 10s));
    // The ID frame is about 1.5 s: released within its length plus 2 s.
    CHECK(t - keyed < 4s);
    CHECK(t - keyed > 2s);
    CHECK_FALSE(e.codecRunning());
    CHECK_FALSE(e.modem().pttKeyed());
    port.stuck = false;
    REQUIRE(run([&] { return e.codecRunning(); }, 3s));
    CHECK(port.starts == 2);
    CHECK(e.modem().protocolState() == protocol::ProtocolState::disc);
    // A frame that plays normally is not cut short.
    host.replies.clear();
    host.send("SENDID");
    REQUIRE(run([&] { return host.saw("PTT FALSE"); }, 5s));
    CHECK(e.codecRunning());
    CHECK(port.starts == 2);
    e.shutdown();
}

TEST_CASE("ardop-tnc: --write-wav records what the TNC hears and each frame it sends") {
    const auto dir = std::filesystem::temp_directory_path() / "ardop-tnc-wav-test";
    std::filesystem::remove_all(dir);
    std::string error;
    auto c = tnc::parseCommandLine({"--write-wav", dir.string()}, error);
    REQUIRE(c);
    CHECK(c->engine.wavDir == dir.string());

    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    audio::PacedAudioPort audio{[&] { return t; }};
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 0ms;
    o.exitWhenHostLeaves = false;
    o.wavDir = dir.string();
    tnc::Engine engine(o, audio, [&] { return t; });
    REQUIRE_MESSAGE(engine.start(error), error);
    ScriptedHost host;
    REQUIRE(host.cmd.connect(engine.server().commandPort()));
    REQUIRE(host.data.connect(engine.server().dataPort()));
    const auto run = [&](const std::function<bool()>& done, std::chrono::milliseconds limit) {
        for (const auto end = t + limit; t < end; t += 10ms) {
            engine.service(0ms);
            host.drain();
            if (done()) return true;
        }
        return false;
    };
    REQUIRE(run([&] { return engine.codecRunning(); }, 2s));
    host.send("MYCALL W1AW");
    host.send("SENDID");
    REQUIRE(run([&] { return host.saw("PTT FALSE"); }, 10s));
    engine.shutdown();  // closes the rx file

    std::vector<std::string> rx, tx;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const auto name = e.path().filename().string();
        (name.starts_with("rx-") ? rx : tx).push_back(e.path().string());
    }
    REQUIRE(rx.size() == 1);
    REQUIRE(tx.size() == 1);
    CHECK_MESSAGE(tx[0].find("-0001-IDFrame") != std::string::npos, tx[0]);
    const auto sent = audio::readWav(tx[0]);
    REQUIRE(sent);
    CHECK(sent->sampleRate == 12000);
    CHECK(sent->samples.size() > 6000);
    const auto heard = audio::readWav(rx[0]);
    REQUIRE(heard);
    CHECK(heard->samples.size() > 12000);  // a second or more of (silent) capture
    std::filesystem::remove_all(dir);
}

TEST_CASE("ardop-tnc: debug log file name and line format, as Logs.WriteDebug writes them") {
    // 2026-12-10 14:28:39.370 UTC.
    const auto now = std::chrono::sys_days{std::chrono::year{2026} / 12 / 10} + 14h + 28min + 39s + 370ms;
    CHECK(std::filesystem::path(tnc::debugLogPath("Logs", now)).filename() == "ARDOP_WinTNC_Debug_20261210.log");
    CHECK(tnc::formatDebugLine("[Main.KeyPTT] True", now, "ARDOP_CPP 1.0.0") == " 14:28:39.370 [Main.KeyPTT] True\r\n");
    CHECK(tnc::formatDebugLine("", now, "ARDOP_CPP 1.0.0") == "\r\n[ARDOP_CPP 1.0.0]\r\n");
    const auto midnight = std::chrono::sys_days{std::chrono::year{2026} / 12 / 11} + 5ms;
    CHECK(tnc::formatDebugLine("x", midnight, "p") == " 00:00:00.005 x\r\n");
}

TEST_CASE("ardop-tnc: with DebugLog on, the debug log beside the session log, and DEBUGLOG FALSE stops it") {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("ardop-tnc-debug-log-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(dir);
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    audio::PacedAudioPort audio{[&] { return t; }};
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 0ms;
    o.exitWhenHostLeaves = false;
    o.debugLogDir = dir.string();
    o.hostSettings.commandTrace = false;
    tnc::Engine engine(o, audio, [&] { return t; });
    std::string error;
    REQUIRE_MESSAGE(engine.start(error), error);
    ScriptedHost host;
    REQUIRE(host.cmd.connect(engine.server().commandPort()));
    REQUIRE(host.data.connect(engine.server().dataPort()));
    const auto run = [&](const std::function<bool()>& done, std::chrono::milliseconds limit) {
        for (const auto end = t + limit; t < end; t += 10ms) {
            engine.service(0ms);
            host.drain();
            if (done()) return true;
        }
        return false;
    };
    REQUIRE(run([&] { return engine.codecRunning(); }, 2s));
    host.send("MYCALL W1AW");
    host.send("SENDID");
    REQUIRE(run([&] { return host.saw("PTT FALSE"); }, 10s));
    host.send("DEBUGLOG FALSE");
    REQUIRE(run([&] { return host.saw("DEBUGLOG NOW FALSE"); }, 1s));
    host.send("SENDID");  // played, but not logged
    run([] { return false; }, 3s);
    engine.shutdown();

    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(dir)) files.push_back(e.path());
    REQUIRE(files.size() == 1);
    CHECK(files[0].filename().string().starts_with("ARDOP_WinTNC_Debug_"));
    const std::string raw = [&] {
        std::ifstream in(files[0], std::ios::binary);  // closed before remove_all (Windows)
        return std::string{std::istreambuf_iterator<char>(in), {}};
    }();
    REQUIRE(raw.starts_with("\xEF\xBB\xBF\r\n[ARDOP_CPP " + std::string(ardop::kVersion) + "]\r\n"));
    const auto count = [&](std::string_view text) {
        long n = 0;
        for (auto at = raw.find(text); at != std::string::npos; at = raw.find(text, at + 1)) ++n;
        return n;
    };
    CHECK(count("[Main.StartCodec] Successful start of codec\r\n") == 1);
    CHECK(count(" [PlaySoundStream] IDFrame_W1AW [") == 1);  // the first ID only
    CHECK(count(" [Main.KeyPTT] True\r\n") == 1);
    CHECK(count(" [Main.KeyPTT] False\r\n") == 1);
    CHECK(count("Closing") == 0);  // DebugLog was off by then
    std::filesystem::remove_all(dir);
}

TEST_CASE("ardop-tnc: the setup form's OK applies the settings and restarts the sound card when it should") {
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    FlakyPort port;
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = 0ms;
    o.hostSettings.captureDevice = "USB AUDIO CODEC";
    tnc::Engine e(o, port, [&] { return t; });
    std::string error;
    REQUIRE(e.start(error));
    const auto run = [&](std::chrono::milliseconds span) {
        for (const auto end = t + span; t < end; t += 10ms) e.service(0ms);
    };
    run(100ms);
    REQUIRE(port.starts == 1);

    // Same devices, samples flowing: DialogResult.Ignore, no restart.
    const tnc::IniFile ini;
    const auto before = e.setup(ini);
    CHECK(before.captureDevice == "USB AUDIO CODEC");
    auto after = before;
    after.callsign = " w1aw-7 ";
    after.arqBandwidth = "2000max ";
    after.driveLevel = 40;
    after.protocolMode = "ARQ";
    after.radioControl = false;
    e.applySetup(before, after, 8600);
    run(100ms);
    CHECK(port.starts == 1);
    CHECK(e.modem().settings().callsign == "W1AW-7");
    CHECK(e.modem().settings().arqBandwidth == "2000MAX");
    CHECK(e.modem().settings().protocolMode == protocol::ProtocolMode::arq);
    CHECK(e.hostSettings().driveLevel == 40);
    CHECK(e.setup(ini).tcpPort == "8600");  // shown next time; the listener stays
    CHECK(e.server().commandPort() != 8600);

    // A new capture device: DialogResult.OK, restart with it.
    auto changed = e.setup(ini);
    changed.captureDevice = "BlackHole 2ch ";
    e.applySetup(e.setup(ini), changed, 8600);
    run(100ms);
    CHECK(port.starts == 2);
    CHECK(port.capture == "BlackHole 2ch");
    CHECK(e.codecRunning());

    // Nothing captured for over 5 s: restarted even with the same devices,
    // and even when the form is abandoned.
    port.quiet = true;
    run(5100ms);
    const auto same = e.setup(ini);
    e.applySetup(same, same, 8600);
    CHECK(port.starts == 3);
    e.setupCancelled();
    CHECK(port.starts == 3);  // just restarted
    run(5100ms);
    e.setupCancelled();
    CHECK(port.starts == 4);
}

TEST_CASE("ardop-tnc: the radio form's Save reopens the radio's ports, or with radio control off only stops keying") {
    test::FakeSerial serial;
    protocol::TimePoint t = protocol::TimePoint{} + 24h;
    audio::PacedAudioPort audio{[&] { return t; }};
    tnc::EngineOptions o;
    o.tcp = {"127.0.0.1", 0};
    o.codecStartDelay = -1ms;
    o.serialOpener = serial.opener();
    tnc::Engine e(o, audio, [&] { return t; });
    std::string error;
    REQUIRE(e.start(error));
    CHECK(e.hostSettings().radio.menu);  // the designer's default
    CHECK(serial.take().empty());

    // Radio control turned on with a PTT port of its own.
    auto s = e.radioSetup();
    CHECK_FALSE(s.radioControl);
    s.radioControl = true;
    s.pttPort = "COM5";
    s.pttRts = true;
    e.applyRadioSetup(s);
    CHECK(e.modem().settings().radioControl);
    CHECK(e.hostSettings().radio.present);
    CHECK(e.radio().pttPortOpen());
    CHECK(serial.take() == std::vector<std::string>{"open COM5 9600 1 dtr=0 rts=0"});

    // Another port: CloseRadio (unkey, close), then InitRadioPorts.
    s = e.radioSetup();
    CHECK(s.pttPort == "COM5");
    s.pttPort = "COM6";
    e.applyRadioSetup(s);
    CHECK(serial.take() ==
          std::vector<std::string>{"COM5 rts=0", "close COM5", "open COM6 9600 1 dtr=0 rts=0"});

    // Off: RCB.RadioControl only; objRadio and its port stay.
    s.radioControl = false;
    e.applyRadioSetup(s);
    CHECK_FALSE(e.modem().settings().radioControl);
    CHECK(e.radio().pttPortOpen());
    CHECK(serial.take().empty());

    // The TNC setup form's OK: RadioMenu.Enabled = RCB.RadioControl.
    const tnc::IniFile ini;
    const auto setup = e.setup(ini);
    e.applySetup(setup, setup, 8515);
    CHECK_FALSE(e.hostSettings().radio.menu);
    e.shutdown();
}

TEST_CASE("ardop-tnc: the GUI's own INI file is read when there is one, and --ini must exist") {
    const auto dir = std::filesystem::temp_directory_path() / "ardop-ini-test";
    std::filesystem::create_directories(dir);
    const auto path = (dir / "ARDOP_Win TNC.ini").string();
    std::filesystem::remove(path);
    std::string error;
    auto c = tnc::parseCommandLine({}, error, path);  // none yet: defaults
    REQUIRE(c);
    CHECK(c->iniPath == path);
    CHECK(c->engine.settings.leaderLength == 160);
    CHECK(c->engine.settings.arqBandwidth == "2000MAX");  // ARDOP_Win's is 500MAX (docs/PORTING.md)
    CHECK(tnc::Setup{}.arqBandwidth == "2000MAX");
    {
        std::ofstream f(path, std::ios::binary);
        f << "[ARDOP_Win TNC]\r\nLeaderLength=240\r\nTCPIP Port=8600\r\nARQBandwidth=500MAX\r\n";
    }
    c = tnc::parseCommandLine({"--port", "8700"}, error, path);
    REQUIRE(c);
    CHECK(c->engine.settings.leaderLength == 240);
    CHECK(c->engine.settings.arqBandwidth == "500MAX");  // a saved setting is kept
    CHECK(c->engine.tcp.port == 8700);  // the command line wins
    CHECK_FALSE(tnc::parseCommandLine({"--ini", (dir / "missing.ini").string()}, error, path));
    std::filesystem::remove_all(dir);
}

// The GUI's QApplication puts the C library in the user's locale; in a
// comma-decimal one the modem's snprintf and strtod then wrote "7102,000"
// to the host and read "7102.5" as 7102 (seen with LANG=de_DE.UTF-8).
// useClassicNumericLocale, which ardop-gui calls after QApplication, puts
// the numbers back.
TEST_CASE("Numbers to and from the host do not follow the user's locale") {
    const std::string before = std::setlocale(LC_ALL, nullptr);
    const char* german = nullptr;
    for (const char* name : {"de_DE.UTF-8", "de_DE.utf8", "de_DE", "de-DE", "German_Germany.1252"}) {
        if (std::setlocale(LC_ALL, name) != nullptr) {
            german = name;
            break;
        }
    }
    if (german == nullptr) {
        MESSAGE("no German locale on this machine: the locale test checked nothing");
        return;
    }
    // The locale took: this is what the modem's own calls would do in it.
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", 0.5);
    CHECK(std::string(text) == "0,5");

    tnc::useClassicNumericLocale();
    CHECK(protocol::monitor::offsetText(-12.34, 7) == "Offset:  -12.3 Hz @ 7dB");
    CHECK(std::strtod("7102.5", nullptr) == 7102.5);
    std::snprintf(text, sizeof text, "%.3f", 7102.5);
    CHECK(std::string(text) == "7102.500");

    std::setlocale(LC_ALL, before.c_str());
}
