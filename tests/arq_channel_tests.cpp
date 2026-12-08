// ARQ, FEC and PING between two Modems over a simulated channel
// (support/arq_link.hpp): lost frames and lost ACKs in fades, noise that
// forces NAKs and shifts down, Watterson fading, frequency offset and clock
// error; and the rest of SwiftARDOP's ARQSessionTests (PING, FEC broadcast,
// LISTEN purging the queue, ABORT before the ConReq plays).

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <sstream>
#include <string>
#include <vector>

#include "ardop/channel/channel.hpp"
#include "ardop/protocol/modem.hpp"
#include "support/arq_link.hpp"

using namespace ardop::protocol;
using namespace ardop::test::arq;
using namespace std::chrono_literals;

namespace {

bool isDataFrameName(const std::string& n) {
    return n.starts_with("4FSK.") || n.starts_with("4PSK.") || n.starts_with("8PSK.") || n.starts_with("16QAM.");
}

// A data frame played twice in a row: a repeat.
bool repeatedDataFrame(const Station& s) {
    for (std::size_t i = 1; i < s.sent.size(); ++i)
        if (isDataFrameName(s.sent[i]) && s.sent[i] == s.sent[i - 1]) return true;
    return false;
}

std::string sentList(const Station& s) {
    std::string out;
    for (const auto& n : s.sent) out += n + " ";
    return out;
}

}  // namespace

// ---- SwiftARDOP ARQSessionTests equivalents (clean channel) -------------

TEST_CASE("ARQ: a data frame lost in a fade is repeated and delivered once") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    const auto data = payload(256, 4);
    REQUIRE(l.connect(data));
    l.ab.fades.push_back({l.t + 500ms, l.t + 3500ms});
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 240s));
    CHECK(l.b.host.arq == data);
    CHECK_MESSAGE(repeatedDataFrame(l.a), sentList(l.a));
}

TEST_CASE("ARQ: a lost ACK makes the ISS repeat, and the IRS ACKs again without duplicating data") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    const auto data = payload(256, 6);
    REQUIRE(l.connect(data));
    const auto acks = l.b.sentCount("DataACK");
    REQUIRE(l.runUntil([&] { return l.b.sentCount("DataACK") > acks; }, 30s));
    l.ba.fades.push_back({l.t - 100ms, l.t + 1500ms});  // across that ACK
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size() &&
                                    l.a.modem.protocolState() == ProtocolState::idle; }, 240s));
    CHECK(l.b.host.arq == data);  // no duplicated frame
    CHECK_MESSAGE(repeatedDataFrame(l.a), sentList(l.a));
}

TEST_CASE("PING is answered with PingAck and reported to both hosts") {
    auto sa = stationSettings("W1AW"), sb = stationSettings("K1ABC");
    sb.protocolMode = ProtocolMode::fec;  // upstream answers a Ping only in FEC mode
    Link l(sa, sb);
    REQUIRE(l.a.modem.sendPing("W1AW", "K1ABC", 3));
    REQUIRE(l.runUntil([&] { return l.a.host.sawPrefix("PINGACK "); }, 20s));
    CHECK(l.b.host.saw("PINGREPLY"));
    CHECK(l.b.sentCount("PingAck") >= 1);
    CHECK(l.b.sent.size() == static_cast<std::size_t>(l.b.sentCount("PingAck")));
}

TEST_CASE("PING with one try is reported too (plan 05 item 10: every PingAck in DISC)") {
    // Upstream's window (5 s after the last PING *repeat*) never opens for
    // a single try at UTC; the port reports every PingAck, as ARDOP_Win
    // does west of UTC.
    auto sb = stationSettings("K1ABC");
    sb.protocolMode = ProtocolMode::fec;
    Link l(stationSettings("W1AW"), sb);
    REQUIRE(l.a.modem.sendPing("W1AW", "K1ABC", 1));
    REQUIRE(l.runUntil([&] { return l.a.host.sawPrefix("PINGACK "); }, 10s));
    CHECK(l.b.sentCount("PingAck") == 1);
    const auto it =
        std::ranges::find_if(l.a.host.commands, [](const std::string& c) { return c.starts_with("PINGACK "); });
    int sn = -99, q = -1;
    std::istringstream fields(it->substr(8));  // "PINGACK sn q" (sscanf is C4996 on MSVC)
    REQUIRE(static_cast<bool>(fields >> sn >> q));
    CHECK(sn > 20);  // a clean channel: PingAck's "> 20 dB"
    CHECK(q >= 80);
    CHECK(l.a.host.count(*it) == 1);
}

TEST_CASE("FEC broadcast reaches a monitoring station") {
    auto sa = stationSettings("W1AW"), sb = stationSettings("K1ABC");
    sa.protocolMode = sb.protocolMode = ProtocolMode::fec;
    Link l(sa, sb);
    const auto data = payload(300, 3);
    REQUIRE(l.a.modem.startFec(data, "4PSK.500.100", 1, true));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc && l.b.host.fec.size() >= data.size(); },
                       60s));
    CHECK(l.b.host.fec == data);
    CHECK(std::ranges::any_of(l.b.host.otherData, [](const std::string& d) { return d.starts_with("IDF"); }));
}

TEST_CASE("LISTEN during a session ends it with the queue purged, and RESTOREBUFFER recovers it") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    REQUIRE(l.connect(payload(2000, 8)));
    REQUIRE(l.a.modem.outbound().queued() > 0);
    l.a.modem.setListen(true);
    CHECK(l.a.modem.protocolState() == ProtocolState::disc);
    CHECK(l.a.modem.outbound().queued() == 0);
    CHECK(l.a.host.commands.back() == "NEWSTATE DISC");
    CHECK(l.a.host.saw("BUFFER 0"));
    l.a.modem.outbound().restorePurged();
    CHECK(l.a.modem.outbound().queued() > 0);
}

TEST_CASE("ABORT in ISS retires a ConReq that has not started playing") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.b.modem.setListen(false);
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));  // plays 100 ms later
    l.a.modem.abort();
    CHECK(l.a.modem.protocolState() == ProtocolState::disc);
    l.run(5s);
    CHECK(l.a.sent.empty());
    CHECK_FALSE(l.a.host.saw("PTT TRUE"));
}

// ---- Impaired channels ----------------------------------------------------

TEST_CASE("ARQ in noise: NAKs, a shift down, every byte intact") {
    Link l(stationSettings("W1AW", "2000MAX"), stationSettings("K1ABC", "2000MAX"));
    l.ab.snDb = l.ba.snDb = 4;
    const auto data = payload(1500, 11);
    REQUIRE(l.connect(data, 60s));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 600s));
    CHECK(l.b.host.arq == data);
    MESSAGE("NAKs " << l.b.sentCount("DataNAK") << ", ups " << l.a.modem.shiftUps() << ", downs "
                    << l.a.modem.shiftDowns() << ", avg quality " << l.a.modem.averageQuality() << ": " << sentList(l.a));
    CHECK(l.b.sentCount("DataNAK") > 0);
    CHECK(l.a.modem.shiftDowns() > 0);
}

TEST_CASE("ARQ through Watterson fading (ITU poor, 15 dB) at 500MAX") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    l.ab.fading = l.ba.fading = ardop::channel::FadingProfile::named("poor");
    l.ab.snDb = l.ba.snDb = 15;
    const auto data = payload(600, 12);
    REQUIRE(l.connect(data, 90s));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 600s));
    CHECK(l.b.host.arq == data);
    MESSAGE("NAKs " << l.b.sentCount("DataNAK") << ", downs " << l.a.modem.shiftDowns() << ": " << sentList(l.a));
}

TEST_CASE("ARQ with frequency offset and sound card clock error") {
    Link l(stationSettings("W1AW", "1000MAX"), stationSettings("K1ABC", "1000MAX"));
    l.ab.offsetHz = 60;
    l.ba.offsetHz = -60;
    l.ab.clockPpm = 50;
    l.ba.clockPpm = -50;
    l.ab.snDb = l.ba.snDb = 25;
    const auto data = payload(800, 13);
    REQUIRE(l.connect(data, 60s));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 300s));
    CHECK(l.b.host.arq == data);
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
}

// Review 2026-12-07 I1: in IRStoISS, ARDOP_Win answers a data frame with
// BREAK, and an ACK by becoming the ISS, before decoding anything
// (ProcessNewSamples).  When the port decoded the repeated frame first, its
// carriers went into the memory ARQ; after the turnover the next frame of
// the same type (the old ISS's new data, same parity) came back from that
// memory: the purged data reached the host and the new data was lost.
TEST_CASE("ARQ: a data frame heard in IRStoISS is answered without decoding it") {
    Link l(stationSettings("W1AW", "500MAX"), stationSettings("K1ABC", "500MAX"));
    const auto first = payload(20000, 5);
    l.a.modem.outbound().add(first);
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    const auto phaseFrame = [](const std::string& n) { return n.starts_with("4PSK.") || n.starts_with("8PSK.") || n.starts_with("16QAM."); };
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= 600 && !l.a.sent.empty() && phaseFrame(l.a.sent.back()); }, 400s));
    l.b.modem.outbound().add(payload(40, 6));
    l.b.modem.breakCommand();  // the IRS's host BREAKs
    REQUIRE(l.runUntil([&] { return l.b.modem.protocolState() == ProtocolState::irsToIss; }, 60s));
    const auto delivered = l.b.host.arq.size();
    // The ISS misses the BREAK and repeats its frame once more.
    const auto dataPlays = [&] { return std::ranges::count_if(l.a.sent, isDataFrameName); };
    const auto before = dataPlays();
    l.ba.fades.push_back({l.t, l.t + 3600s});
    REQUIRE(l.runUntil([&] { return dataPlays() > before && !l.a.radio.playing; }, 60s));
    l.run(120ms);
    l.ba.fades.clear();
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::irs; }, 60s));
    REQUIRE(l.runUntil([&] { return l.a.host.arq.size() >= 40; }, 120s));
    // New data at the old ISS: its first frame has the unACKed frame's type.
    const auto fresh = payload(3000, 9);
    l.a.modem.outbound().add(fresh);
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= delivered + fresh.size(); }, 400s));
    const std::vector<std::uint8_t> after(l.b.host.arq.begin() + static_cast<std::ptrdiff_t>(delivered), l.b.host.arq.end());
    CHECK(after == fresh);
}
