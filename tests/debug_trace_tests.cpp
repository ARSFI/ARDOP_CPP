// The debug log (Logs.WriteDebug, ARDOP_Win 1.0.2.9): the lines two Modems
// write for an ARQ session (support/arq_link.hpp), their gating on DebugLog
// and CommandTrace, and the leader timing the ConAck reports.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <regex>
#include <string>
#include <vector>

#include "ardop/protocol/modem.hpp"
#include "support/arq_link.hpp"

using namespace ardop::protocol;
using namespace ardop::test::arq;
using namespace std::chrono_literals;

namespace {

using Gate = Modem::DebugGate;

struct Trace {
    std::vector<std::string> lines;
    bool debugLog = true, commandTrace = true;
    int asked = 0;
    void attach(Modem& m) {
        m.setDebugLog(
            [this](Gate g) {
                ++asked;
                return g == Gate::commandTrace ? commandTrace : debugLog;
            },
            [this](std::string_view text) { lines.emplace_back(text); });
    }
    [[nodiscard]] long find(std::string_view start, long from = 0) const {
        for (auto i = static_cast<std::size_t>(from); i < lines.size(); ++i)
            if (lines[i].starts_with(start)) return static_cast<long>(i);
        return -1;
    }
    [[nodiscard]] bool has(std::string_view start) const { return find(start) >= 0; }
    [[nodiscard]] long count(std::string_view start) const {
        return static_cast<long>(
            std::ranges::count_if(lines, [&](const std::string& l) { return l.starts_with(start); }));
    }
    [[nodiscard]] bool contains(std::string_view text) const {
        return std::ranges::any_of(lines,
                                   [&](const std::string& l) { return l.find(text) != std::string::npos; });
    }
};

/// Runs a session from W1AW to K1ABC: `bytes` sent, then W1AW disconnects.
void runSession(Link& l, int bytes) {
    const auto data = payload(bytes, 3);
    REQUIRE(l.connect(data));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 300s));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::idle; }, 30s));
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
}

}  // namespace

TEST_CASE("Debug log: an ARQ session writes upstream's lines at both stations") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    Trace a, b;
    a.attach(l.a.modem);
    b.attach(l.b.modem);
    const auto data = payload(600, 3);
    REQUIRE(l.connect(data));
    // Each ConAck reported the other station's leader (stcConnection.intReportedLeaderLen).
    CHECK(l.a.modem.connection().reportedLeaderLen > 0);
    CHECK(l.b.modem.connection().reportedLeaderLen > 0);
    CHECK(a.contains("Remote reported My leader timing : " +
                     std::to_string(l.a.modem.connection().reportedLeaderLen) + " ms"));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 300s));
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::idle; }, 30s));
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));

    // The caller (ISS).
    const std::regex sessionId(R"(\[GenerateSessionID\] Caller=W1AW,  Target=K1ABC ID= H[0-9A-F]{1,2})");
    REQUIRE(a.has("[GenerateSessionID] "));
    CHECK(std::regex_match(a.lines[static_cast<std::size_t>(a.find("[GenerateSessionID] "))], sessionId));
    CHECK(a.has("[SendARQConnectRequest] strMycall=W1AW  strTargetCall=K1ABC  bytPendnigSessionID="));
    CHECK(a.has("[Main.SendFrame] Send ConReq500M_W1AW>K1ABC  delayed 100 ms"));
    CHECK(a.has("[PlaySoundStream] ConReq500M_W1AW>K1ABC"));
    CHECK(a.has("[Main.PlaySoundStream] set blnSoundStreamPlay to True"));
    CHECK(a.has("[Main.KeyPTT] True"));
    CHECK(a.has("[Main.KeyPTT] False"));
    CHECK(a.has("[MainPoll] Play stop. Length = "));
    CHECK(a.has("[ARDOPprotocol.ProcessRcvdARQFrame] ISS Measured RoundTrip = "));
    CHECK(a.has("[ARDOPprotocol.CalcualteOptimumLeader] Leader Sent=160  ReportedReceived="));
    CHECK(a.has("[ARDOPprotocol.ProcessRcvdARQFrame] Compatible bandwidth received from IRS ConAck: 500 Hz"));
    CHECK(a.has("[ARDOPprotocol.ProcessRcvdARQFrame] ACK received in ARQState ISSConAck"));
    CHECK(a.has("[ARDOPprotocol.GetNextFrameData] Initial Frame Type: "));
    CHECK(a.has("[ARDOPprotocol.SendData] DataToSend = 600 bytes, In ProtocolState ISS"));
    CHECK(a.has("[ARDOPprotocol.ComputeQualityAvg] Initialize AvgQuality="));
    CHECK(a.has("[ARDOPprotocol.Gearshift_9] "));
    CHECK(a.has("[ARDOPprotocol.SendData] DataToSend = 0 bytes, ProtocolState ISS>IDLE (Rule 3.1)"));
    CHECK(a.has("[ARDOPprotocol.CheckForDisconnect]  ARQ Disconnect ...Sending DISC (repeat)"));
    CHECK(a.has("GetNextARQFrame intPingRpt=0"));

    // The called station (IRS).
    CHECK(b.has("[GenerateSessionID] Caller=W1AW,  Target=K1ABC ID= H"));
    CHECK(b.has("[ProcessRcvdARQFrame]1 strCallsigns(0)=W1AW  strCallsigns(1)=K1ABC  bytPendnigSessionID="));
    CHECK(b.has("[ARDOPprotocol.ProcessRcvdARQFrame] IRS Measured RoundTrip = "));
    CHECK(b.has("[ARDOPprotocol.ProcessRcvdARQFrame] IRS (receiving data) RmtLeaderMeas="));
    CHECK(
        b.has("[ARDOPprotocol.ProcessRcvdARQFrame]  DISC frame received in ProtocolState IRS, "
              "IRSData...going to DISC state"));
    // Both stations agree on the session ID.
    const auto idOf = [](const Trace& t) {
        const auto& line = t.lines[static_cast<std::size_t>(t.find("[GenerateSessionID] "))];
        return line.substr(line.rfind(' '));
    };
    CHECK(idOf(a) == idOf(b));

    // Each data frame at the IRS: its type, its decode, the data to the
    // host, then the ACK.
    const long toHost = b.find("[ARDOPprotocol.ProcessRcvdARQFrame] Add ARQ Tag to data and send to Host");
    REQUIRE(toHost > 0);
    long decode = -1;
    for (long i = toHost; i >= 0 && decode < 0; --i)
        if (b.lines[static_cast<std::size_t>(i)].starts_with("[DecodeFrame] Frame: ")) decode = i;
    REQUIRE(decode >= 0);
    CHECK(b.lines[static_cast<std::size_t>(decode)].find(" PASS, Quality= ") != std::string::npos);
    CHECK(b.lines[static_cast<std::size_t>(decode - 1)].starts_with("[Frame Type OK]"));
    CHECK(b.find("[AddTagToDataAndSendToHost] Tag:ARQ +bytes=", toHost) == toHost + 1);
    CHECK(b.find("[Main.SendFrame] Send DataACK_Q", toHost) > toHost);

    // MinimalDistanceFrameType's line: the branch, the type, two distances
    // ("#.00") and the leader the frame came with.
    const std::regex typeOk(
        R"(\[Frame Type OK\](1[0-2]?|[2-9]) \S+, D1=-?\d*\.\d\d, D[23]=-?\d*\.\d\d  Ldr; S:N\(3KHz\) Early=-?\d+dB, Full=-?\d+dB, Offset=-?\d+\.\dHz )");
    long typeLines = 0;
    for (const auto& line : b.lines) {
        if (!line.starts_with("[Frame Type OK]")) continue;
        ++typeLines;
        CHECK_MESSAGE(std::regex_match(line, typeOk), line);
    }
    CHECK(typeLines > 3);
    // Connected, a matching ACK is branch 9, a matching data frame branch 10.
    CHECK(a.has("[Frame Type OK]9 DataACK"));
    CHECK(b.has("[Frame Type OK]10 "));
}

TEST_CASE("Debug log: DebugLog off writes nothing, and CommandTrace gates its own lines") {
    SUBCASE("both off") {
        Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
        Trace a, b;
        a.debugLog = a.commandTrace = b.debugLog = b.commandTrace = false;
        a.attach(l.a.modem);
        b.attach(l.b.modem);
        runSession(l, 300);
        CHECK(a.lines.empty());
        CHECK(b.lines.empty());
        CHECK(a.asked > 0);  // asked, and nothing made
    }
    SUBCASE("DebugLog on, CommandTrace off") {
        Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
        Trace a, b;
        b.commandTrace = false;
        a.attach(l.a.modem);
        b.attach(l.b.modem);
        runSession(l, 300);
        CHECK(b.has("[DecodeFrame] Frame: "));
        CHECK_FALSE(b.contains("Add ARQ Tag"));
        CHECK_FALSE(b.has("[AddTagToDataAndSendToHost]"));
    }
}

TEST_CASE("Debug log: a weak path shows failed frame types and NAKed data") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    Trace a, b;
    a.attach(l.a.modem);
    b.attach(l.b.modem);
    const auto data = payload(1200, 5);
    REQUIRE(l.connect(data));
    l.ab.snDb = -2;  // the data frames now often fail at K1ABC
    l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 240s);
    // The IRS NAKs a failed data frame, after its decode line says why.
    const long nak = b.find("[Main.SendFrame] Send DataNAK_Q");
    REQUIRE(nak > 0);
    long decode = -1;
    for (long i = nak; i >= 0 && decode < 0; --i)
        if (b.lines[static_cast<std::size_t>(i)].starts_with("[DecodeFrame] ")) decode = i;
    REQUIRE(decode >= 0);
    CHECK(b.lines[static_cast<std::size_t>(decode)].find(" FAIL, Quality= ") != std::string::npos);
    // A rejected frame type names the closest candidates.
    const std::regex typeFail(
        R"(\[Frame Type Fail\] D1=\S+ -?\d*\.\d\d, D2=\S+ -?\d*\.\d\d, D3=\S+ -?\d*\.\d\d  Ldr; .*)");
    const auto failLine = std::ranges::find_if(
        b.lines, [](const std::string& s) { return s.starts_with("[Frame Type Fail]"); });
    if (failLine != b.lines.end() && failLine->starts_with("[Frame Type Fail] D1="))
        CHECK_MESSAGE(std::regex_match(*failLine, typeFail), *failLine);
    // The ISS counts the NAKs and shifts down.
    CHECK(a.has("[ARDOPprotocol.ComputeQualityAvg] "));
    CHECK(a.contains("Shift down from Frame type "));
}
