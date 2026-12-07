// The ARQ engine against ARDOP_Win's own (tests/vectors/ardop_win_arq,
// `ardopwin-harness arq-script`): the same scripted exchange is fed to
// both, decoded frames straight into ProcessRcvdARQFrame and GetNextFrame
// called as MainPoll would, and after every step the host commands, host
// data, frames sent (SHA-256 of the samples, delay) and protocol state must
// agree.  Also IRSNegotiateBW for every setting and ConReq type, and
// GenerateSessionID.

#include <doctest/doctest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ardop/core/crc.hpp"
#include "ardop/protocol/modem.hpp"
#include "support/json.hpp"
#include "support/modem_peer.hpp"
#include "support/sha256.hpp"

namespace fs = std::filesystem;
using namespace ardop::protocol;
using namespace std::chrono_literals;
using ardop::test::Json;

namespace {

std::string slurp(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

const Json& table() {
    static const Json t = Json::parse(slurp(fs::path(ARDOP_VECTOR_DIR) / "ardop_win_arq" / "arq_cases.json"));
    return t;
}

// "STATUS ... @ 2026/12/07 03:00:13": the timestamp is the wall clock.
std::string withoutTimestamp(std::string_view s) {
    const auto at = s.find(" @ ");
    return std::string(at == std::string_view::npos ? s : s.substr(0, at));
}

std::string upper(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return s;
}

struct Host final : HostSink {
    std::vector<std::string> commands, received;
    void command(std::string_view text) override {
        if (!text.starts_with("PTT ")) commands.push_back(withoutTimestamp(text));  // the harness keys no PTT
    }
    void data(std::string_view tag, std::span<const std::uint8_t> bytes) override {
        std::vector<std::uint8_t> block(tag.begin(), tag.end());
        block.insert(block.end(), bytes.begin(), bytes.end());
        received.push_back(ardop::test::toHex(block));
    }
};

struct Radio final : Transmitter {
    bool play(std::span<const std::int16_t>) override { return true; }
};

struct SentFrame {
    std::string sha;
    int delay;
};

// byte i of seed s: (29 i + 13 s + 3) mod 256, as the harness's Payload.
std::vector<std::uint8_t> payload(int seed, int length) {
    std::vector<std::uint8_t> b(static_cast<std::size_t>(length));
    for (int i = 0; i < length; ++i) b[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((29 * i + 13 * seed + 3) % 256);
    return b;
}

struct Tnc {
    TimePoint t = TimePoint{} + 24h;
    Host host;
    Radio radio;
    Modem modem;
    ModemTestPeer peer{modem};
    std::vector<SentFrame> frames;
    explicit Tnc(Settings s) : modem(std::move(s), host, radio, [this] { return t; }) {
        modem.setFrameObserver([this](std::span<const std::int32_t> samples, std::string_view, int delayMs) {
            frames.push_back({ardop::test::sha256Hex(samples), delayMs});
        });
        modem.codecStarted();
        host.commands.clear();
    }
};

Settings caseSettings(const Json& c) {
    Settings s;  // ardopwin-harness ApplyDefaults, then the case's own
    s.callsign = c["callsign"].string;
    s.gridSquare = "FN31pr";
    s.leaderLength = 160;
    s.trailerLength = 0;
    s.protocolMode = ProtocolMode::arq;
    s.arqBandwidth = c["arqBandwidth"].string;
    s.tuningRange = c["tuningRange"].asInt();
    s.arqConReqRepeats = c["conReqRepeats"].asInt();
    return s;
}

// One step: run it, return its result (Json null if none).
Json runStep(Tnc& tnc, const Json& step) {
    Json result;
    const auto& op = step["op"].string;
    const auto boolean = [](bool b) {
        Json j;
        j.kind = Json::Kind::Bool;
        j.boolean = b;
        return j;
    };
    if (op == "rx") {
        const int type = step["type"].asInt();
        ardop::core::DecodedFrame f;
        f.ok = step["ok"].boolean;
        f.data = ardop::test::fromHex(step["data"].string);
        if (type >= 0x31 && type <= 0x38 && f.ok) {
            f.caller = step["caller"].string;
            f.target = step["target"].string;
        }
        if (type >= 0x39 && type <= 0x3C && f.ok) f.timingMs = step["timingMs"].asInt();
        tnc.modem.receiver().demodulator().setFrameMeasurements(step["quality"].asInt(), step["leaderMs"].asInt(),
                                                                step["rmtLeaderMs"].asInt());
        tnc.peer.processRcvdArqFrame(type, f);
    } else if (op == "next") {
        result = boolean(tnc.peer.getNextFrame());
    } else if (op == "queue") {
        tnc.modem.outbound().add(payload(step["seed"].asInt(), step["length"].asInt()));
    } else if (op == "call") {
        result = boolean(tnc.modem.sendArqConnectRequest(tnc.modem.settings().callsign, step["target"].string));
    } else if (op == "disconnect") {
        result = boolean(tnc.modem.disconnect());
    } else if (op == "break") {
        tnc.modem.breakCommand();
    } else if (op == "abort") {
        tnc.modem.abort();
    } else {
        FAIL("unknown op " << op);
    }
    return result;
}

std::string show(const Json& j) {
    switch (j.kind) {
    case Json::Kind::Null: return "null";
    case Json::Kind::Bool: return j.boolean ? "true" : "false";
    case Json::Kind::Number: return std::to_string(j.asInt());
    case Json::Kind::String: return '"' + j.string + '"';
    case Json::Kind::Array: {
        std::string s = "[";
        for (const auto& v : j.array) s += (s.size() > 1 ? ", " : "") + show(v);
        return s + "]";
    }
    case Json::Kind::Object: return "{...}";
    }
    return "?";
}

template <class T>
std::string show(const std::vector<T>& v) {
    std::string s = "[";
    for (const auto& x : v) s += (s.size() > 1 ? ", \"" : "\"") + x + "\"";
    return s + "]";
}

// Where the adopted classic fixes (docs/PORTING.md) make the port differ
// from 1.0.2.9 in these scripts.  Each must still occur, so the list cannot
// go stale.
struct Deviation {
    std::string_view caseName;
    int step;
    std::string_view field;
};
constexpr Deviation kAdoptedFixes[] = {
    // IRS ConAck: the frame data is initialized before the ACK is sent, so
    // the ACK stays pending and goes out; 1.0.2.9 cleared it unsent.
    {"irs-session", 3, "framePending"},
    {"irs-session", 4, "framePending"},
    // ConRejBW/ConRejBusy call Abort: in ISS with nothing playing it takes
    // effect at once and retires the pending frame; 1.0.2.9 went to DISC at
    // the next GetNextFrame and left the ConReq pending.
    {"iss-rejected-bw", 2, "commands"},
    {"iss-rejected-bw", 2, "state"},
    {"iss-rejected-bw", 2, "pending"},
    {"iss-rejected-bw", 2, "framePending"},
    {"iss-rejected-bw", 3, "commands"},
    {"iss-rejected-bw", 3, "framePending"},
    {"iss-rejected-bw", 4, "framePending"},
    {"iss-rejected-busy", 2, "commands"},
    {"iss-rejected-busy", 2, "state"},
    {"iss-rejected-busy", 2, "pending"},
    {"iss-rejected-busy", 2, "framePending"},
    {"iss-rejected-busy", 3, "commands"},
    {"iss-rejected-busy", 3, "framePending"},
    {"iss-rejected-busy", 4, "framePending"},
    // ABORT retires the pending frame (here a ConAck) in IRS too.
    {"irs-others", 11, "framePending"},
};

}  // namespace

TEST_CASE("ARQ engine matches ARDOP_Win step by step") {
    const auto& cases = table()["cases"].array;
    REQUIRE(cases.size() == 12);
    std::vector<std::string> mismatches;
    std::vector<bool> deviationSeen(std::size(kAdoptedFixes), false);
    int steps = 0, frames = 0;
    for (const auto& c : cases) {
        const auto& name = c["name"].string;
        Tnc tnc(caseSettings(c));
        const auto& script = c["steps"].array;
        for (std::size_t i = 0; i < script.size(); ++i) {
            const auto& step = script[i];
            const auto before = tnc.frames.size();
            const auto dataBefore = tnc.host.received.size();
            tnc.host.commands.clear();
            const Json result = runStep(tnc, step);
            ++steps;
            const auto where = name + " step " + std::to_string(i) + " (" + step["op"].string + ")";
            const auto expect = [&](std::string_view field, const std::string& got, const std::string& want) {
                if (got == want) return;
                for (std::size_t k = 0; k < std::size(kAdoptedFixes); ++k) {
                    const auto& d = kAdoptedFixes[k];
                    if (d.caseName == name && d.step == static_cast<int>(i) && d.field == field) {
                        deviationSeen[k] = true;
                        return;
                    }
                }
                mismatches.push_back(where + ": " + std::string(field) + " " + got + ", ARDOP_Win " + want);
            };

            std::vector<std::string> wantCmds;
            for (const auto& cmd : step["commands"].array) wantCmds.push_back(withoutTimestamp(cmd.string));
            expect("commands", show(tnc.host.commands), show(wantCmds));

            std::vector<std::string> gotData(tnc.host.received.begin() + static_cast<std::ptrdiff_t>(dataBefore),
                                             tnc.host.received.end());
            std::vector<std::string> wantData;
            for (const auto& d : step["hostData"].array) wantData.push_back(upper(d.string));
            expect("host data", show(gotData), show(wantData));

            std::vector<std::string> gotFrames, wantFrames;
            for (auto k = before; k < tnc.frames.size(); ++k)
                gotFrames.push_back(tnc.frames[k].sha.substr(0, 16) + "/" + std::to_string(tnc.frames[k].delay));
            for (const auto& f : step["frames"].array) {
                wantFrames.push_back(f["sha"].string.substr(0, 16) + "/" + std::to_string(f["delay"].asInt()) + " " +
                                     f["name"].string);
                ++frames;
            }
            // Compare without the names (ours differ in places); show them on a mismatch.
            std::vector<std::string> wantShas;
            for (const auto& f : step["frames"].array)
                wantShas.push_back(f["sha"].string.substr(0, 16) + "/" + std::to_string(f["delay"].asInt()));
            if (gotFrames != wantShas) expect("frames", show(gotFrames), show(wantFrames));

            expect("result", show(result), show(step["result"]));
            expect("state", std::string(hostName(tnc.modem.protocolState())), step["state"].string);
            const auto num = [&](std::string_view field, int got) {
                expect(field, std::to_string(got), std::to_string(step[field].asInt()));
            };
            const auto flag = [&](std::string_view field, bool got) {
                expect(field, got ? "true" : "false", step[field].boolean ? "true" : "false");
            };
            num("arqState", static_cast<int>(tnc.modem.arqState()));
            num("interval", tnc.modem.frameRepeatInterval());
            flag("repeat", tnc.peer.arqRepeat());
            flag("connected", tnc.modem.connected());
            flag("pending", tnc.modem.pending());
            flag("framePending", tnc.modem.framePending());
            num("sessionId", tnc.modem.connection().sessionId);
            num("sessionBw", tnc.modem.connection().sessionBw);
            num("calcLeader", tnc.modem.connection().calcLeader);
            num("frameType", tnc.modem.currentFrameType());
            num("avgQuality", tnc.modem.averageQuality());
            num("rmtLeaderMeas", tnc.peer.rmtLeaderMeas());
            num("queued", tnc.modem.outbound().queued());
        }
    }
    for (std::size_t k = 0; k < std::min<std::size_t>(mismatches.size(), 60); ++k) MESSAGE(mismatches[k]);
    CHECK(mismatches.empty());
    for (std::size_t k = 0; k < std::size(kAdoptedFixes); ++k) {
        CAPTURE(kAdoptedFixes[k].caseName);
        CAPTURE(kAdoptedFixes[k].step);
        CAPTURE(kAdoptedFixes[k].field);
        CHECK(deviationSeen[k]);
    }
    MESSAGE(steps << " steps, " << frames << " frames compared");
}

TEST_CASE("IRSNegotiateBW matches ARDOP_Win for every setting and ConReq") {
    const auto& rows = table()["negotiation"].array;
    REQUIRE(rows.size() == 64);
    for (const auto& r : rows) {
        Settings s;
        s.callsign = "W1AW";
        s.arqBandwidth = r["arqBandwidth"].string;
        Tnc tnc(s);
        tnc.peer.setSessionBw(0);
        const int conReq = r["conReq"].asInt();
        CAPTURE(s.arqBandwidth);
        CAPTURE(conReq);
        CHECK(tnc.peer.irsNegotiateBw(conReq) == r["reply"].asInt());
        CHECK(tnc.modem.connection().sessionBw == r["sessionBw"].asInt());
    }
}

TEST_CASE("GenerateSessionID matches ARDOP_Win") {
    const auto& ids = table()["sessionIds"].array;
    REQUIRE(ids.size() == 8);
    for (const auto& id : ids) {
        CAPTURE(id["caller"].string);
        CAPTURE(id["target"].string);
        CHECK(ardop::core::generateSessionId(id["caller"].string, id["target"].string) == id["sessionId"].asInt());
    }
}
