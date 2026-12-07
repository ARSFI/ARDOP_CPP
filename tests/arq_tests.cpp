// The ARQ engine end to end: two Modems wired back to back in memory (each
// hears the other's transmissions, sample for sample, through a quiet
// channel; support/arq_link.hpp) on a shared clock, faster than real time.  Connect, transfer
// both ways with BREAK turnovers, disconnect, and the failure paths.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "ardop/core/crc.hpp"
#include "ardop/protocol/modem.hpp"
#include "support/arq_link.hpp"

using namespace ardop::protocol;
using namespace std::chrono_literals;

using namespace ardop::test::arq;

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
