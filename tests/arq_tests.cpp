// The ARQ engine end to end: two Modems wired back to back in memory (each
// hears the other's transmissions, sample for sample, through a quiet
// channel) on a shared clock, faster than real time.  Connect, transfer
// both ways with BREAK turnovers, disconnect, and the failure paths.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "ardop/core/crc.hpp"
#include "ardop/protocol/modem.hpp"

using namespace ardop::protocol;
using namespace std::chrono_literals;

namespace {

struct Host final : HostSink {
    std::vector<std::string> commands;
    std::vector<std::uint8_t> arq;  // ARQ data, concatenated
    std::vector<std::string> otherData;
    void command(std::string_view text) override { commands.emplace_back(text); }
    void data(std::string_view tag, std::span<const std::uint8_t> bytes) override {
        if (tag == "ARQ")
            arq.insert(arq.end(), bytes.begin(), bytes.end());
        else
            otherData.emplace_back(std::string(tag) + std::string(bytes.begin(), bytes.end()));
    }
    [[nodiscard]] bool saw(std::string_view text) const { return std::ranges::find(commands, text) != commands.end(); }
    [[nodiscard]] bool sawPrefix(std::string_view text) const {
        return std::ranges::any_of(commands, [&](const std::string& c) { return c.starts_with(text); });
    }
};

struct Radio final : Transmitter {
    std::deque<std::int16_t> onAir;  // what is still to be played
    bool playing = false;
    std::vector<std::string> sent;  // frame names, in order
    bool play(std::span<const std::int16_t> samples) override {
        onAir.assign(samples.begin(), samples.end());
        playing = true;
        return true;
    }
    void stop() override {
        onAir.clear();
        playing = false;
    }
};

struct Station {
    Host host;
    Radio radio;
    Modem modem;
    std::vector<std::int16_t> heard;  // capture accumulator
    Station(Settings s, const std::function<TimePoint()>& clock) : modem(std::move(s), host, radio, clock) {
        modem.codecStarted();
    }
};

Settings stationSettings(std::string call, std::string bw = "500MAX") {
    Settings s;
    s.callsign = std::move(call);
    s.gridSquare = "FN31pr";
    s.protocolMode = ProtocolMode::arq;
    s.arqBandwidth = std::move(bw);
    s.leaderLength = 160;
    return s;
}

/// Two stations on one quiet channel.  Every 40 ms tick each station plays
/// 480 samples, the other station hears them (1024-sample capture blocks),
/// and both poll.
struct Link {
    TimePoint t = TimePoint{} + 24h;
    Station a, b;
    bool cut = false;  // nothing gets through (a station goes off the air)
    Link(Settings sa, Settings sb) : a(std::move(sa), [this] { return t; }), b(std::move(sb), [this] { return t; }) {}

    static std::vector<std::int16_t> playOut(Station& s) {
        std::vector<std::int16_t> out(480, 0);
        if (!s.radio.playing) return out;
        const auto n = std::min<std::size_t>(480, s.radio.onAir.size());
        std::copy_n(s.radio.onAir.begin(), n, out.begin());
        s.radio.onAir.erase(s.radio.onAir.begin(), s.radio.onAir.begin() + static_cast<std::ptrdiff_t>(n));
        if (s.radio.onAir.empty()) {
            s.radio.playing = false;
            s.modem.playbackFinished();
        }
        return out;
    }
    static void hear(Station& s, const std::vector<std::int16_t>& audio) {
        s.heard.insert(s.heard.end(), audio.begin(), audio.end());
        while (s.heard.size() >= 1024) {
            s.modem.capture(std::span(s.heard).first(1024));
            s.heard.erase(s.heard.begin(), s.heard.begin() + 1024);
        }
    }
    void tick() {
        t += 40ms;
        auto fromA = playOut(a);
        auto fromB = playOut(b);
        if (cut) {
            std::ranges::fill(fromA, std::int16_t{0});
            std::ranges::fill(fromB, std::int16_t{0});
        }
        hear(b, fromA);
        hear(a, fromB);
        a.modem.poll();
        b.modem.poll();
    }
    /// Ticks until `done` or `limit` of simulated time; true if done.
    bool runUntil(const std::function<bool()>& done, std::chrono::seconds limit) {
        for (const auto end = t + limit; t < end;) {
            tick();
            if (done()) return true;
        }
        return false;
    }
    void run(std::chrono::milliseconds d) {
        for (const auto end = t + d; t < end;) tick();
    }
};

std::vector<std::uint8_t> payload(int n, int seed) {
    std::vector<std::uint8_t> b(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) b[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((i * 131 + seed * 17 + 7) & 0xFF);
    return b;
}

bool bothDisc(Link& l) {
    return l.a.modem.protocolState() == ProtocolState::disc && l.b.modem.protocolState() == ProtocolState::disc;
}

}  // namespace

TEST_CASE("GenerateSessionID") {
    using ardop::core::generateSessionId;
    CHECK(generateSessionId("w1aw ", " k1abc") == generateSessionId("W1AW", "K1ABC"));
    CHECK(generateSessionId("W1AW", "K1ABC") != generateSessionId("K1ABC", "W1AW"));
    for (const char* call : {"W1AW", "K1ABC", "N0CALL-7", "G4XYZ", "VK2ABC-15"})
        CHECK(generateSessionId(call, "W1AW") != 0xFF);  // reserved for FEC
}

TEST_CASE("ARQ: connect, transfer, IDLE, disconnect at 500MAX") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    const auto data = payload(1500, 1);
    l.a.modem.outbound().add(data);
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    CHECK(l.a.modem.protocolState() == ProtocolState::iss);

    REQUIRE(l.runUntil([&] { return l.a.modem.connected() && l.b.modem.connected(); }, 30s));
    CHECK(l.b.host.saw("TARGET K1ABC"));
    CHECK(l.b.host.saw("CONNECTED W1AW 500"));
    CHECK(l.a.host.saw("CONNECTED K1ABC 500"));
    CHECK(l.a.modem.connection().sessionId == l.b.modem.connection().sessionId);
    CHECK(l.a.modem.connection().sessionId == ardop::core::generateSessionId("W1AW", "K1ABC"));
    CHECK(l.b.modem.connection().remoteCallsign == "W1AW");
    CHECK(l.a.modem.connection().calcLeader >= 160);

    // Everything arrives, in order, then the ISS idles.
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 300s));
    CHECK(l.b.host.arq == data);
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::idle; }, 30s));
    CHECK(l.a.host.saw("BUFFER 0"));
    CHECK(l.a.modem.shiftUps() > 0);  // a clean channel shifts up from the middle mode

    // The ISS's host disconnects.
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
    CHECK(l.a.host.saw("DISCONNECTED"));
    CHECK(l.b.host.saw("DISCONNECTED"));
    CHECK(l.b.host.sawPrefix("STATUS ARQ CONNECTION ENDED WITH W1AW"));
    CHECK_FALSE(l.a.modem.connected());
    CHECK_FALSE(l.b.modem.connected());
    // The ISS identifies after END (rule 4.0); then both stay quiet.
    l.run(10s);
    CHECK(bothDisc(l));
    CHECK_FALSE(l.a.modem.framePending());
    CHECK_FALSE(l.b.modem.framePending());
}

TEST_CASE("ARQ: data both ways with BREAK turnovers") {
    Link l(stationSettings("W1AW", "2000MAX"), stationSettings("K1ABC", "2000MAX"));
    const auto ab = payload(800, 2), ba = payload(600, 3);
    l.a.modem.outbound().add(ab);
    l.b.modem.outbound().add(ba);  // queued at the IRS: it BREAKs on the first IDLE
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= ab.size() && l.a.host.arq.size() >= ba.size(); }, 600s));
    CHECK(l.b.host.arq == ab);
    CHECK(l.a.host.arq == ba);
    CHECK(l.a.host.saw("CONNECTED K1ABC 2000"));
    CHECK(l.b.host.sawPrefix("STATUS QUEUE BREAK new Protocol State IRStoISS @ "));
    CHECK(l.a.host.sawPrefix("STATUS BREAK received from Protocol State IDLE, new state IRS @ "));
    CHECK(l.a.modem.linkTurnovers() + l.b.modem.linkTurnovers() >= 2);
    // More data at the station now receiving: it BREAKs back.
    const auto more = payload(300, 4);
    Station& irs = l.a.modem.protocolState() == ProtocolState::irs ? l.a : l.b;
    Station& iss = &irs == &l.a ? l.b : l.a;
    const auto before = iss.host.arq.size();
    irs.modem.outbound().add(more);
    REQUIRE(l.runUntil([&] { return iss.host.arq.size() >= before + more.size(); }, 300s));
    CHECK(std::equal(more.begin(), more.end(), iss.host.arq.begin() + static_cast<std::ptrdiff_t>(before)));

    REQUIRE(irs.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
}

TEST_CASE("ARQ: host BREAK from the IRS") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.a.modem.outbound().add(payload(3000, 5));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= 200; }, 120s));
    l.b.modem.outbound().add(payload(50, 6));
    l.b.modem.breakCommand();
    // The IRS BREAKs without waiting for IDLE (rule 3.4) and becomes the ISS.
    REQUIRE(l.runUntil([&] { return l.b.modem.protocolState() == ProtocolState::iss ||
                                    l.b.modem.protocolState() == ProtocolState::idle; }, 60s));
    CHECK(l.b.host.sawPrefix("STATUS QUEUE BREAK new Protocol State IRStoISS @ "));
    REQUIRE(l.runUntil([&] { return l.a.host.arq.size() >= 50; }, 120s));
    CHECK(l.a.host.arq == payload(50, 6));
    // The old ISS's unsent data is purged (RESTOREBUFFER can recover it).
    CHECK_FALSE(l.a.modem.outbound().purged().empty());
}

TEST_CASE("ARQ: an unanswered call gives up after the ConReq repeats") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.b.modem.setListen(false);
    l.a.modem.settings().arqConReqRepeats = 3;
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc; }, 60s));
    CHECK(l.a.host.saw("STATUS CONNECT TO K1ABC FAILED!"));
    CHECK(l.a.host.saw("NEWSTATE DISC"));
    CHECK(std::ranges::count(l.a.host.commands, std::string("PTT TRUE")) == 3);
    CHECK_FALSE(l.b.host.saw("TARGET K1ABC"));
}

TEST_CASE("ARQ: a call to another station is not answered") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.a.modem.settings().arqConReqRepeats = 2;
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "N0CALL"));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc; }, 60s));
    CHECK(l.b.host.saw("PENDING"));
    CHECK(l.b.host.saw("CANCELPENDING"));
    CHECK(l.b.modem.protocolState() == ProtocolState::disc);
    // Monitor on: the call is shown once (tagged ARQ, as upstream does).
    CHECK(std::string(l.b.host.arq.begin(), l.b.host.arq.end()) == " [ConReq500M: W1AW > N0CALL] ");
}

TEST_CASE("ARQ: incompatible bandwidths are rejected") {
    Link l(stationSettings("W1AW", "2000FORCED"), stationSettings("K1ABC", "500FORCED"));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc; }, 30s));
    CHECK(l.b.host.saw("REJECTEDBW W1AW"));
    CHECK(l.a.host.saw("REJECTEDBW K1ABC"));
    CHECK(l.a.host.saw("STATUS ARQ CONNECTION REJECTED BY K1ABC, INCOMPATIBLE BW."));
    CHECK_FALSE(l.a.modem.connected());
}

TEST_CASE("ARQ: MAX negotiates down to the narrower station") {
    Link l(stationSettings("W1AW", "2000MAX"), stationSettings("K1ABC", "1000MAX"));
    l.a.modem.outbound().add(payload(100, 7));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.a.modem.connected() && l.b.modem.connected(); }, 30s));
    // 1000MAX answers ConReq2000M with ConAck1000.
    CHECK(l.a.modem.connection().sessionBw == 1000);
    CHECK(l.b.modem.connection().sessionBw == 1000);
    CHECK(l.a.host.saw("CONNECTED K1ABC 1000"));
}

TEST_CASE("ARQ: host DISCONNECT while calling cancels the call") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.b.modem.setListen(false);
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    l.run(500ms);
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc; }, 10s));
    const auto ptt = std::ranges::count(l.a.host.commands, std::string("PTT TRUE"));
    l.run(10s);
    CHECK(std::ranges::count(l.a.host.commands, std::string("PTT TRUE")) == ptt);  // no more ConReqs
    CHECK_FALSE(l.a.modem.disconnect());  // DISC: ignored
}

TEST_CASE("ARQ: ABORT ends the session at once") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.a.modem.outbound().add(payload(4000, 8));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= 100; }, 120s));
    l.b.modem.abort();  // the IRS: dirty disconnect
    CHECK(l.b.modem.protocolState() == ProtocolState::disc);
    CHECK_FALSE(l.b.modem.framePending());
}

TEST_CASE("ARQ: the session times out when the other station goes silent") {
    auto sa = stationSettings("W1AW");
    sa.arqTimeout = 30;
    Link l(sa, stationSettings("K1ABC"));
    l.a.modem.outbound().add(payload(5000, 9));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= 100; }, 120s));
    l.cut = true;
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc; }, 120s));
    CHECK(l.a.host.saw("DISCONNECTED"));
    CHECK(l.a.modem.outbound().queued() == 0);
}

TEST_CASE("ARQ: a DISC from the last session is answered from DISC") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(l.runUntil([&] { return l.a.modem.connected() && l.b.modem.connected(); }, 30s));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::idle; }, 30s));
    REQUIRE(l.b.modem.disconnect());  // the IRS disconnects
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
    CHECK(l.a.host.saw("DISCONNECTED"));
    CHECK(l.b.host.saw("DISCONNECTED"));
}
