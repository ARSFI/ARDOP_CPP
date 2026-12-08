// The host command interpreter against ARDOP_Win 1.0.2.9's own
// ProcessCommandFromHost (tests/vectors/ardop_win_host/host_cases.json,
// recorded by `ardopwin-harness host-script`): for every step, the lines on
// the wire, the settings, the protocol state, the queue and what was sent.

#include <doctest/doctest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "ardop/host/command_processor.hpp"
#include "ardop/protocol/modem.hpp"
#include "support/json.hpp"
#include "support/modem_peer.hpp"

namespace fs = std::filesystem;
using namespace ardop::protocol;
using namespace std::chrono_literals;
using ardop::host::CommandProcessor;
using ardop::host::Environment;
using ardop::host::HostSettings;
using ardop::test::Json;

namespace {

std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

const Json& table() {
    static const Json t = Json::parse(slurp(fs::path(ARDOP_VECTOR_DIR) / "ardop_win_host" / "host_cases.json"));
    return t;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

// SendCommandToHost: Trim.ToUpper.
std::string wireText(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return upper(s);
}

struct Host final : HostSink {
    std::vector<std::string> wire;
    void command(std::string_view text) override {
        if (!text.starts_with("PTT ")) wire.push_back(wireText(text));  // the harness keys no PTT
    }
};

struct Radio final : Transmitter {
    bool play(std::span<const std::int16_t>) override { return true; }
};

struct Env final : Environment {
    bool started = true, closing = false;
    std::vector<std::string> calls;
    std::string captureDevices() const override { return "Microphone (USB Audio CODEC),Line In (Realtek Audio)"; }
    std::string playbackDevices() const override { return "Speakers (USB Audio CODEC),Speakers (Realtek Audio)"; }
    bool codecStarted() const override { return started; }
    bool startCodec(std::string&) override {
        calls.emplace_back("StartCodec");
        started = true;
        return true;
    }
    bool stopCodec(std::string&) override {
        calls.emplace_back("StopCodec");
        started = false;
        return true;
    }
    void close() override { closing = true; }
};

// ardopwin-harness host-script's defaults (MCB as InitializeFromIni leaves it).
Settings defaults() {
    Settings s;
    s.callsign = "W1AW";
    s.gridSquare = "FN31pr";
    s.protocolMode = ProtocolMode::fec;
    s.arqBandwidth = "500MAX";  // ARDOP_Win's default, which the harness ran with (the port's is 2000MAX)
    return s;
}

struct Tnc {
    TimePoint t = TimePoint{} + 24h;
    Host host;
    Radio radio;
    Env env;
    HostSettings hostSettings;
    Modem modem;
    ModemTestPeer peer{modem};
    CommandProcessor processor{modem, host, env, hostSettings};
    std::vector<std::string> frames;
    Tnc() : modem(defaults(), host, radio, [this] { return t; }) {
        modem.setFrameObserver(
            [this](std::span<const std::int32_t>, std::string_view name, int) { frames.emplace_back(name); });
        modem.codecStarted();
        host.wire.clear();
    }
};

std::optional<ProtocolState> stateNamed(std::string_view name) {
    for (int i = 0; i <= static_cast<int>(ProtocolState::fecRcv); ++i) {
        const auto s = static_cast<ProtocolState>(i);
        if (hostName(s) == name) return s;
    }
    return std::nullopt;
}

// Where upstream throws out of ProcessCommandFromHost, what the port
// replies instead (docs/PORTING.md, host interface).
const std::map<std::string, std::vector<std::string>> kInsteadOfException = {
    {"MYAUX", {"MYAUX"}},
    {"DATATOSEND X", {"FAULT SYNTAX ERR:DATATOSEND X"}},
    {"RADIOCTRLDTR TRUE", {"RADIOCTRLDTR NOW TRUE"}},
};

// Steps where the port follows an adopted upstream fix (docs/PORTING.md,
// "Fixes from the experimental tree"): the wire and state it gives instead.
struct Adopted {
    std::string_view caseName;
    int step;
    std::string_view wire;
    std::string_view state;
};
constexpr Adopted kAdopted[] = {
    // 2026-11-02: ABORT in ISS retires a frame that has not started playing
    // (here there is none), so the session ends at once; 1.0.2.9 stays in
    // ISS until the next GetNextFrame.
    {"abort", 2, "BUFFER 0 | NEWSTATE DISC | ABORT", "DISC"},
};

std::string joined(const std::vector<std::string>& lines) {
    std::string out;
    for (const auto& l : lines) out += (out.empty() ? "" : " | ") + l;
    return out;
}

std::string text(const Json& v) { return v.kind == Json::Kind::String ? v.string : std::string(); }

void checkSettings(const Tnc& tnc, const Json& want) {
    const auto& p = tnc.modem.settings();
    const auto& h = tnc.hostSettings;
    CHECK(p.callsign == want["callsign"].string);
    CHECK(p.gridSquare == want["gridSquare"].string);
    CHECK(p.arqBandwidth == want["arqBandwidth"].string);
    CHECK(p.arqTimeout == want["arqTimeout"].asInt());
    CHECK(p.arqConReqRepeats == want["arqConReqRepeats"].asInt());
    CHECK(p.autoBreak == want["autoBreak"].boolean);
    CHECK(p.busyBlock == want["busyBlock"].boolean);
    CHECK(p.busyDet == want["busyDet"].asInt());
    CHECK(h.captureDevice == want["captureDevice"].string);
    CHECK(h.playbackDevice == want["playbackDevice"].string);
    CHECK(h.commandTrace == want["commandTrace"].boolean);
    CHECK(p.cwid == want["cwid"].boolean);
    CHECK(h.debugLog == want["debugLog"].boolean);
    CHECK(h.driveLevel == want["driveLevel"].asInt());
    CHECK(p.enablePingAck == want["enablePingAck"].boolean);
    CHECK(p.fecId == want["fecId"].boolean);
    CHECK(p.fecMode == want["fecMode"].string);
    CHECK(p.fecRepeats == want["fecRepeats"].asInt());
    CHECK(p.leaderLength == want["leaderLength"].asInt());
    CHECK(p.trailerLength == want["trailerLength"].asInt());
    CHECK((p.protocolMode == ProtocolMode::arq ? "ARQ" : "FEC") == want["protocolMode"].string);
    CHECK(p.slowCpu == want["slowCpu"].boolean);
    CHECK(p.squelch == want["squelch"].asInt());
    CHECK(p.tuningRange == want["tuningRange"].asInt());
    // MCB.AuxCalls: Nothing, or 10 entries filled from the front.
    std::vector<std::string> aux;
    if (want["auxCalls"].kind == Json::Kind::Array)
        for (const auto& a : want["auxCalls"].array)
            if (a.kind == Json::Kind::String) aux.push_back(a.string);
    CHECK(p.auxCalls == aux);
    // DisplayFreq as Double.ToString("R").
    CHECK(h.displayFreq == doctest::Approx(std::stod(want["displayFreq"].string)));
    CHECK(p.radioControl == want["radioControl"].boolean);
    CHECK(h.radio.pttPort == text(want["radioPttPort"]));
}

}  // namespace

TEST_CASE("Host commands: ProcessCommandFromHost, step by step against ARDOP_Win 1.0.2.9") {
    const auto& cases = table()["cases"].array;
    REQUIRE(cases.size() == 50);
    int steps = 0;
    for (const auto& c : cases) {
        Tnc tnc;
        tnc.hostSettings.versionText = "ARDOP_Win_1.0.2.9";  // the port's own text: see the VERSION test
        int index = -1;
        for (const auto& step : c["steps"].array) {
            const auto& op = step["op"].string;
            ++index;
            CAPTURE(c["name"].string);
            CAPTURE(index);
            tnc.host.wire.clear();
            tnc.frames.clear();
            tnc.env.calls.clear();
            const auto waveBefore = tnc.modem.lastWaveName();
            std::string line;
            if (op == "cmd") {
                line = step["line"].string;
                CAPTURE(line);
                tnc.processor.process(line);
            } else if (op == "state") {
                const auto s = stateNamed(step["state"].string);
                REQUIRE(s);
                tnc.modem.setProtocolState(*s);
            } else if (op == "queue") {
                tnc.modem.outbound().add(std::vector<std::uint8_t>(static_cast<std::size_t>(step["length"].asInt()), 0x41));
            } else {
                FAIL("unknown op " << op);
            }
            ++steps;

            std::vector<std::string> wire;
            if (step["exception"].kind == Json::Kind::String) {
                const auto it = kInsteadOfException.find(wireText(line));
                REQUIRE_MESSAGE(it != kInsteadOfException.end(), "no deviation listed for " << line);
                wire = it->second;
            } else {
                for (const auto& w : step["wire"].array) wire.push_back(w.string);
            }
            std::string wantWire = joined(wire), wantState = step["state"].string;
            for (const auto& a : kAdopted)
                if (a.caseName == c["name"].string && a.step == index) wantWire = a.wire, wantState = a.state;
            CHECK(joined(tnc.host.wire) == wantWire);

            // The harness's Main stubs record SendID and the two-tone test
            // instead of sending them; the port sends them.
            std::vector<std::string> frames;
            for (const auto& f : step["frames"].array) frames.push_back(f.string);
            bool sentId = false, twoTone = false;
            for (const auto& call : step["calls"].array) {
                if (call.string.starts_with("SendID")) sentId = true;
                if (call.string == "Send5Sec50BaudTwoTone") twoTone = true;
                if (call.string == "StartCodec" || call.string == "StopCodec")
                    CHECK(std::ranges::find(tnc.env.calls, call.string) != tnc.env.calls.end());
            }
            // SendID plays its frame directly (no SendFrame).
            CHECK(joined(tnc.frames) == joined(frames));
            if (sentId) CHECK(tnc.modem.lastWaveName() == "IDFrame_W1AW [FN31pr] + CWID");
            if (twoTone) CHECK(tnc.modem.lastWaveName() == "5 Sec 50Baud Two Tone");
            else if (!sentId && frames.empty()) CHECK(tnc.modem.lastWaveName() == waveBefore);

            if (step.find("settings")) checkSettings(tnc, step["settings"]);
            CHECK(hostName(tnc.modem.protocolState()) == wantState);
            CHECK(tnc.modem.listen() == step["listen"].boolean);
            CHECK(tnc.modem.monitor() == step["monitor"].boolean);
            CHECK(tnc.modem.outbound().queued() == step["queued"].asInt());
            CHECK(tnc.peer.arqDisconnect() == step["arqDisconnect"].boolean);
            CHECK(tnc.env.started == step["codecStarted"].boolean);
            CHECK(tnc.env.closing == step["closing"].boolean);
        }
    }
    CHECK(steps == 359);
}

TEST_CASE("Host commands: VERSION reports the port") {
    Tnc tnc;
    tnc.processor.process("VERSION");
    REQUIRE(tnc.host.wire.size() == 1);
    CHECK(tnc.host.wire[0].starts_with("VERSION ARDOP_CPP_"));
    tnc.hostSettings.versionText = "ARDOP_Win TNC_1.0.2.9";
    tnc.host.wire.clear();
    tnc.processor.process("version");
    CHECK(tnc.host.wire == std::vector<std::string>{"VERSION ARDOP_WIN TNC_1.0.2.9"});
}

TEST_CASE("Host commands: where upstream throws, the port answers") {
    Tnc tnc;
    tnc.processor.process("MYAUX");
    tnc.processor.process("RADIOMODEL ICOM 7300");  // upstream: NullReference with no radio
    tnc.processor.process("DATATOSEND ABC");
    CHECK(tnc.host.wire == std::vector<std::string>{"MYAUX", "RADIOMODEL NOW ICOM 7300", "FAULT SYNTAX ERR:DATATOSEND ABC"});
}
