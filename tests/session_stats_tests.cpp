// LogStats (Globals.vb): VB's Format, and the statistics block two Modems
// make for an ARQ session (support/arq_link.hpp).

#include <doctest/doctest.h>

#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "ardop/protocol/modem.hpp"
#include "ardop/protocol/session_stats.hpp"
#include "support/arq_link.hpp"

using namespace ardop::protocol;
using namespace ardop::test::arq;
using namespace std::chrono_literals;

TEST_CASE("LogStats: VB Format with fixed decimals, as .NET Framework rounds") {
    // Format(x, "0.000"), "0.0" and "0": half away from zero on the
    // shortest 15-digit form, so 2.675 (2.67499999... in binary) gives 2.68.
    CHECK(vbFormatFixed(2.675, 2) == "2.68");
    CHECK(vbFormatFixed(1.0005, 3) == "1.001");
    CHECK(vbFormatFixed(0.0, 3) == "0.000");
    CHECK(vbFormatFixed(12.25, 1) == "12.3");
    CHECK(vbFormatFixed(-12.25, 1) == "-12.3");
    CHECK(vbFormatFixed(0.5, 0) == "1");
    CHECK(vbFormatFixed(1.5, 0) == "2");
    CHECK(vbFormatFixed(2.5, 0) == "3");  // not banker's rounding
    CHECK(vbFormatFixed(9.96, 1) == "10.0");
    CHECK(vbFormatFixed(999.9996, 3) == "1000.000");
    CHECK(vbFormatFixed(-0.04, 1) == "0.0");  // no "-0.0"
    CHECK(vbFormatFixed(123456.0, 0) == "123456");
    CHECK(vbFormatFixed(1e-20, 3) == "0.000");
    // "#.0" and "#": no leading zero, and "#" of zero is empty.
    CHECK(vbFormatFixed(0.5, 1, false) == ".5");
    CHECK(vbFormatFixed(-0.5, 1, false) == "-.5");
    CHECK(vbFormatFixed(0.0, 1, false) == ".0");
    CHECK(vbFormatFixed(0.0, 0, false).empty());
    CHECK(vbFormatFixed(0.4, 0, false).empty());
    CHECK(vbFormatFixed(-14.25, 1, false) == "-14.3");
    CHECK(vbFormatFixed(87.0, 0, false) == "87");
    CHECK(vbFormatFixed(std::numeric_limits<double>::quiet_NaN(), 0) == "NaN");
    CHECK(vbFormatFixed(std::numeric_limits<double>::infinity(), 0) == "Infinity");
    CHECK(vbFormatFixed(-std::numeric_limits<double>::infinity(), 0) == "-Infinity");
}

namespace {

std::string findLine(const SessionStats& block, std::string_view start) {
    for (const auto& line : block)
        if (line.text.starts_with(start)) return line.text;
    return {};
}

}  // namespace

TEST_CASE("LogStats: each station writes the block when the session ends") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    std::vector<SessionStats> a, b;
    l.a.modem.setSessionStatsSink([&](const SessionStats& s) { a.push_back(s); });
    ardop::core::ReceiveStats atEnd;  // the IRS's receive statistics when it wrote its block
    l.b.modem.setSessionStatsSink([&](const SessionStats& s) {
        b.push_back(s);
        atEnd = l.b.modem.receiver().demodulator().stats();
    });
    const auto data = payload(1500, 1);
    REQUIRE(l.connect(data));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 300s));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::idle; }, 30s));
    CHECK(a.empty());
    CHECK(b.empty());
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
    l.run(5s);
    REQUIRE(a.size() == 1);  // the ISS, on the DISC's END
    REQUIRE(b.size() == 1);  // the IRS, on the DISC
    const auto& ba = a.front();
    const auto& bb = b.front();

    // The shape: a blank line, the time-tagged header, the details, a blank
    // line, the frame qualities, a blank line, the local details and the
    // time-tagged closing rule.
    REQUIRE(ba.size() >= 13);
    CHECK(ba.front().text == " ");
    CHECK_FALSE(ba.front().timeTag);
    CHECK(ba[1].timeTag);
    CHECK(ba[1].text.starts_with("******************** ARQ session stats with K1ABC ("));
    CHECK(ba[1].text.ends_with(" minutes) ****************************"));
    CHECK(bb[1].text.starts_with("******************** ARQ session stats with W1AW ("));
    CHECK(ba.back().timeTag);
    CHECK(ba.back().text == std::string(91, '*'));
    for (std::size_t i = 2; i + 1 < ba.size(); ++i) CHECK_FALSE(ba[i].timeTag);

    CHECK(findLine(ba, "     Session Bandwidth=500 Hz   Measured Round Trip=").find("ARDOP_CPP Virtual TNC Ver: ") !=
          std::string::npos);
    CHECK(findLine(bb, "     Total Bytes Sent=0    Total Bytes Received=1500     Session Throughput=") != "");
    CHECK(findLine(ba, "     Total Bytes Sent=1500    Total Bytes Received=0     Session Throughput=") != "");
    CHECK(findLine(ba, "  W1AW Local Details:  Squelch Threshold=5  BusyDet Threshold=5  Mode Shift UPs=" +
                           std::to_string(l.a.modem.shiftUps())) != "");
    CHECK(findLine(ba, "  Received Frame Quality:") != "");
    CHECK(findLine(ba, "     Avg 4FSK  Quality=") != "");  // the ACKs
    CHECK(findLine(bb, "     Avg 4FSK  Quality=") != "");  // the ConReq
    // As upstream: the IRS's InitializeConnection, on the ConReq it answers,
    // clears the ConReq's S:N and quality just measured.
    CHECK(findLine(bb, "     Con Request S:N=0 dB,  Con Req Quality=0") != "");

    // The receive statistics behind it, at the IRS.
    const auto& t = atEnd;
    CHECK(t.leaderDetects > 0);
    CHECK(t.leaderSyncs > 0);
    CHECK(t.frameSyncs > 0);
    CHECK(t.goodFrameTypes > 0);
    // The distance is measured only in the connected branch of the frame
    // type decision (MinimalDistanceFrameType), not for frames before it.
    CHECK(t.decodeDistanceCount > 0);
    CHECK(t.decodeDistanceCount <= t.goodFrameTypes + t.failedFrameTypes);
    CHECK(t.avgDecodeDistance >= 0);
    CHECK(t.avgDecodeDistance < 1);
    CHECK(t.pskQualityCount[0] + t.pskQualityCount[1] + t.qamQualityCount > 0);  // the data frames
    CHECK(findLine(bb, "     LeaderDetects=" + std::to_string(t.leaderDetects) + "   AvgLeader S:N(3KHz noise BW)=") !=
          "");
    CHECK(findLine(bb, "     FrameSyncs=" + std::to_string(t.frameSyncs) + "   Good Frame Type Decodes=" +
                           std::to_string(t.goodFrameTypes) + "  Failed Frame Type Decodes =" +
                           std::to_string(t.failedFrameTypes)) != "");

    // InitializeConnection clears the statistics for the next session.
    l.b.modem.initializeConnection();
    const auto& cleared = l.b.modem.receiver().demodulator().stats();
    CHECK(cleared.leaderDetects == 0);
    CHECK(cleared.goodFrameTypes == 0);
    CHECK(cleared.pskQualityCount[0] == 0);
    CHECK(l.b.modem.linkTurnovers() == 0);
}

TEST_CASE("LogStats: none with Accum Stats off, or for a call that never connected") {
    auto sa = stationSettings("W1AW");
    sa.accumulateStats = false;
    Link l(sa, stationSettings("K1ABC"));
    std::vector<SessionStats> a, b;
    l.a.modem.setSessionStatsSink([&](const SessionStats& s) { a.push_back(s); });
    l.b.modem.setSessionStatsSink([&](const SessionStats& s) { b.push_back(s); });
    REQUIRE(l.connect(payload(200, 3)));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= 200; }, 120s));
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
    CHECK(a.empty());
    CHECK(b.size() == 1);
    // With it off the receiver keeps no statistics either.
    CHECK(l.a.modem.receiver().demodulator().stats().leaderDetects == 0);

    // A call nobody answers: no session, so no block.
    auto sc = stationSettings("W1AW");
    sc.arqConReqRepeats = 2;
    Link m(sc, stationSettings("K1ABC"));
    std::vector<SessionStats> c;
    m.a.modem.setSessionStatsSink([&](const SessionStats& s) { c.push_back(s); });
    m.cut = true;
    REQUIRE(m.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    REQUIRE(m.runUntil([&] { return m.a.modem.protocolState() == ProtocolState::disc; }, 120s));
    CHECK(c.empty());
}
