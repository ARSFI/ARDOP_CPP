// Logs.WriteARQSession: the ARQSession log as upstream writes it, and as
// hf-modem-bench (src/hfbench/logparse.py) reads it to pair a session's
// statistics with a Winlink Express session.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

#include "ardop/protocol/session_stats.hpp"
#include "session_log.hpp"
#include "support/arq_link.hpp"

using namespace ardop;
using namespace ardop::test::arq;
using namespace std::chrono_literals;

namespace {

// 2026-12-08 23:59:58 UTC.
const auto kNow = std::chrono::sys_days{std::chrono::year{2026} / 12 / 8} + 23h + 59min + 58s;

std::vector<std::string> crlfLines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto end = text.find("\r\n", at);
        REQUIRE(end != std::string::npos);  // every line ends in CRLF
        out.push_back(text.substr(at, end - at));
        at = end + 2;
    }
    return out;
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST_CASE("ARQSession log: version label, file name and line format") {
    CHECK(tnc::sessionLogVersion("1.0.0-beta.1") == "1.0.0");
    CHECK(tnc::sessionLogVersion("1.2.3+abc") == "1.2.3");
    CHECK(tnc::sessionLogVersion("1.0.2.9") == "1.0.2.9");
    CHECK(std::filesystem::path(tnc::sessionLogPath("Logs", kNow)).filename() ==
          "ARDOP_WinTNC_ARQSession_20261208.log");

    const protocol::SessionStats block{{false, " "}, {true, "header"}, {false, "     body"}, {true, "rule"}};
    CHECK(tnc::formatSessionStats(block, kNow, "1.0.0-beta.1") ==
          " \r\n2026-12-08 23:59:58 [1.0.0] header\r\n     body\r\n2026-12-08 23:59:58 [1.0.0] rule\r\n");
}

TEST_CASE("ARQSession log: appended with one byte order mark, and read as hfbench reads it") {
    const auto dir = std::filesystem::temp_directory_path() /
                     ("ardop-session-log-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::remove_all(dir);

    // A real session's blocks, from two Modems.
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    std::vector<protocol::SessionStats> blocks;
    l.a.modem.setSessionStatsSink([&](const protocol::SessionStats& s) { blocks.push_back(s); });
    l.b.modem.setSessionStatsSink([&](const protocol::SessionStats& s) { blocks.push_back(s); });
    REQUIRE(l.connect(payload(800, 2)));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= 800; }, 300s));
    REQUIRE(l.a.modem.disconnect());
    REQUIRE(l.runUntil([&] { return bothDisc(l); }, 60s));
    REQUIRE(blocks.size() == 2);

    for (const auto& block : blocks) REQUIRE(tnc::appendSessionStats(dir.string(), block, kNow, "1.0.0-beta.1"));
    const auto path = std::filesystem::path(tnc::sessionLogPath(dir.string(), kNow));
    const auto raw = readFile(path);
    REQUIRE(raw.starts_with("\xEF\xBB\xBF"));
    CHECK(raw.find("\xEF\xBB\xBF", 3) == std::string::npos);  // only at the start
    const auto lines = crlfLines(raw.substr(3));

    // logparse.py's _ARDOP_HDR and _ARDOP_FIELDS, on line.strip() / the line.
    const std::regex header(
        R"(^(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}) \[([\d.]+)\] \*+ ARQ session stats with (\S+) \(([\d.]+) minutes\))");
    const std::vector<std::string> fields{
        R"(Session Bandwidth=(\d+) Hz)",        R"(Measured Round Trip=(\d+) ms)",
        R"(AvgLeader S:N\(3KHz noise BW\)=(-?[\d.]+)dB)", R"(LeaderDetects=(\d+))",
        R"(Good Frame Type Decodes=(\d+))",     R"(Failed Frame Type Decodes =?(\d+))",
        R"(Total Bytes Sent=(\d+))",            R"(Total Bytes Received=(\d+))",
        R"(Session Throughput=(\d+) bytes/min)", R"(Mode Shift UPs=(\d+))",
        R"(Mode Shift DOWNs=(\d+))",            R"(Link Turnovers=(\d+))"};
    const std::regex quality(R"(Avg (\S+)\s+Quality=(\d+)\s+on (\d+) frames)");

    std::vector<std::string> peers;
    std::vector<std::vector<bool>> found;
    int qualities = 0, closed = 0;
    bool open = false;
    for (const auto& line : lines) {
        std::smatch m;
        if (std::regex_search(line, m, header) && m.position(0) == 0) {
            CHECK(m[1] == "2026-12-08 23:59:58");
            CHECK(m[2] == "1.0.0");
            peers.push_back(m[3]);
            found.emplace_back(fields.size(), false);
            open = true;
            continue;
        }
        if (!open) continue;
        if (!line.empty() && line[0] >= '0' && line[0] <= '9' && line.find("*****") != std::string::npos) {
            open = false;
            ++closed;
            continue;
        }
        for (std::size_t i = 0; i < fields.size(); ++i)
            if (std::regex_search(line, std::regex(fields[i]))) found.back()[i] = true;
        if (std::regex_search(line, quality)) ++qualities;
    }
    std::ranges::sort(peers);
    CHECK(peers == std::vector<std::string>{"K1ABC", "W1AW"});
    CHECK(closed == 2);
    CHECK(qualities >= 2);
    for (const auto& f : found)
        for (std::size_t i = 0; i < fields.size(); ++i) {
            CAPTURE(fields[i]);
            CHECK(f[i]);
        }

    std::filesystem::remove_all(dir);
}
