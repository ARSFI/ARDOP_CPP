// FEC and unconnected traffic through the Modem: the sender against
// ARDOP_Win's own (tests/vectors/ardop_win_fec, `ardopwin-harness
// fec-table`), the receiver's host data against every vector's, and the
// pieces the tables do not reach (SendID with CW ID, PING, the 10 minute
// ID, PingAck replies).

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ardop/core/frame_encoder.hpp"
#include "ardop/core/modulator.hpp"
#include "ardop/protocol/modem.hpp"
#include "support/json.hpp"
#include "support/sha256.hpp"
#include "support/wav.hpp"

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

struct Host final : HostSink {
    std::vector<std::string> commands, received;  // received: tag + bytes, as hex
    void command(std::string_view text) override { commands.emplace_back(text); }
    void data(std::string_view tag, std::span<const std::uint8_t> bytes) override {
        std::vector<std::uint8_t> block(tag.begin(), tag.end());
        block.insert(block.end(), bytes.begin(), bytes.end());
        received.push_back(ardop::test::toHex(block));
    }
    std::vector<std::string> take() { return std::exchange(commands, {}); }
};

struct Radio final : Transmitter {
    std::vector<std::vector<std::int16_t>> played;
    bool play(std::span<const std::int16_t> samples) override {
        played.emplace_back(samples.begin(), samples.end());
        return true;
    }
};

struct Station {
    TimePoint t = TimePoint{} + 24h;
    Host host;
    Radio radio;
    Modem modem;
    explicit Station(Settings s) : modem(std::move(s), host, radio, [this] { return t; }) {
        modem.codecStarted();
        host.take();
    }
    void poll() {
        t += Modem::kPollInterval;
        modem.poll();
    }
    /// Polls until a new frame starts playing (true) or `quiet` passes.
    bool nextPlay(std::chrono::milliseconds quiet = 5s) {
        const auto before = radio.played.size();
        for (auto end = t + quiet; t < end;) {
            poll();
            if (radio.played.size() > before) return true;
        }
        return false;
    }
    void endPlayback() {
        modem.playbackFinished();
        poll();
    }
};

Settings harnessSettings() {
    Settings s;  // as ardopwin-harness ApplyDefaults
    s.callsign = "W1AW";
    s.gridSquare = "FN31pr";
    s.leaderLength = 160;
    s.trailerLength = 0;
    s.protocolMode = ProtocolMode::fec;
    return s;
}

std::string shaOf(const std::vector<std::int16_t>& samples) {
    const std::vector<std::int32_t> wide(samples.begin(), samples.end());
    return ardop::test::sha256Hex(std::span<const std::int32_t>(wide));
}

std::vector<std::uint8_t> payload(int session, int length) {
    std::vector<std::uint8_t> b(static_cast<std::size_t>(length));
    for (int i = 0; i < length; ++i) b[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((37 * i + 11 * session + 5) % 256);
    return b;
}

std::vector<std::string> withoutPtt(const std::vector<std::string>& commands) {
    std::vector<std::string> out;
    for (const auto& c : commands)
        if (!c.starts_with("PTT ")) out.push_back(c);
    return out;
}

}  // namespace

TEST_CASE("FEC sender matches ARDOP_Win frame by frame") {
    const auto table = Json::parse(slurp(fs::path(ARDOP_VECTOR_DIR) / "ardop_win_fec" / "fec_cases.json"));
    const auto& cases = table["cases"].array;
    REQUIRE(cases.size() == 48);
    int agree = 0, plays = 0;
    for (const auto& c : cases) {
        const std::string mode = c["mode"].string;
        const int repeats = c["repeats"].asInt(), abortAfter = c["abortAfterPlays"].asInt();
        const bool sendId = c["sendId"].boolean;
        CAPTURE(mode);
        CAPTURE(repeats);
        CAPTURE(sendId);
        CAPTURE(abortAfter);
        Station st(harnessSettings());
        std::vector<bool> starts;
        std::vector<std::string> names, shas;
        const auto& sizes = c["sizes"].array;
        for (std::size_t s = 0; s < sizes.size(); ++s) {
            starts.push_back(st.modem.startFec(payload(static_cast<int>(s), sizes[s].asInt()), mode, repeats, sendId));
            while (st.nextPlay()) {
                names.push_back(st.modem.lastWaveName());
                shas.push_back(shaOf(st.radio.played.back()));
                if (static_cast<int>(names.size()) == abortAfter) st.modem.abort();
                st.endPlayback();
            }
        }
        std::vector<bool> wantStarts;
        for (const auto& b : c["startFec"].array) wantStarts.push_back(b.boolean);
        std::vector<std::string> wantNames, wantShas, wantCommands;
        for (const auto& p : c["plays"].array) {
            wantNames.push_back(p["name"].string);
            wantShas.push_back(p["sha"].string);
        }
        for (const auto& cmd : c["commands"].array) wantCommands.push_back(cmd.string);
        const auto commands = withoutPtt(st.host.take());
        CHECK(starts == wantStarts);
        CHECK(names == wantNames);
        CHECK(shas == wantShas);
        CHECK(commands == wantCommands);
        CHECK(hostName(st.modem.protocolState()) == c["finalState"].string);
        if (starts == wantStarts && names == wantNames && shas == wantShas && commands == wantCommands) ++agree;
        plays += static_cast<int>(shas.size());
    }
    CHECK(agree == 48);
    MESSAGE(plays << " transmissions checked");
}

TEST_CASE("FEC receiver hands the host what ARDOP_Win does for every vector") {
    const fs::path vectors(ARDOP_VECTOR_DIR);
    std::vector<fs::path> sidecars;
    for (const char* dir : {"ardop_win", "ardop_win_noisy", "ardop_win_channel"})
        for (const auto& entry : fs::directory_iterator(vectors / dir))
            if (entry.path().extension() == ".json" && entry.path().filename() != "thresholds.json")
                sidecars.push_back(entry.path());
    std::sort(sidecars.begin(), sidecars.end());
    REQUIRE(sidecars.size() == 297);
    int agree = 0, blocks = 0, pending = 0;
    for (const auto& sidecar : sidecars) {
        const auto meta = Json::parse(slurp(sidecar));
        CAPTURE(sidecar.filename().string());
        const auto wav = ardop::test::readWav(fs::path(sidecar).replace_extension(".wav"));
        REQUIRE(wav.has_value());
        auto settings = harnessSettings();
        settings.leaderLength = 240;
        Station st(settings);
        std::vector<std::int16_t> audio(6000, 0);
        audio.insert(audio.end(), wav->samples.begin(), wav->samples.end());
        audio.resize(audio.size() + 12000, 0);
        for (std::size_t start = 0; start < audio.size(); start += 1024) {
            st.t += 85333us;
            st.modem.capture(std::span(audio).subspan(start, std::min<std::size_t>(1024, audio.size() - start)));
        }
        std::vector<std::string> want;
        for (const auto& h : meta["expected"]["hostData"].array) want.push_back(h.string);
        CHECK(st.host.received == want);
        if (st.host.received == want) ++agree;
        blocks += static_cast<int>(want.size());
        // Every ConReq or Ping frame type raises PENDING.  After a decode the
        // state is DISC again; it stays FECRcv only while a data frame whose
        // type was read (here: in noise) still lacks samples, as upstream.
        const auto commands = st.host.take();
        pending += static_cast<int>(std::ranges::count(commands, std::string("PENDING")));
        if (st.modem.protocolState() == ProtocolState::fecRcv)
            CHECK(st.modem.receiver().state() == ardop::core::FrameReceiver::State::acquireFrame);
        else
            CHECK(st.modem.protocolState() == ProtocolState::disc);
    }
    CHECK(agree == 297);
    CHECK(pending > 0);
    MESSAGE(blocks << " host data blocks, " << pending << " PENDING notices");
}

TEST_CASE("Unconnected Ping: PING to the host, then PingAck to this station, CANCELPENDING otherwise") {
    const auto wav = ardop::test::readWav(fs::path(ARDOP_VECTOR_DIR) / "ardop_win" / "Ping.wav");  // W1AW > K1ABC
    REQUIRE(wav.has_value());
    const auto receive = [&](Station& st) {
        std::vector<std::int16_t> audio(6000, 0);
        audio.insert(audio.end(), wav->samples.begin(), wav->samples.end());
        audio.resize(audio.size() + 12000, 0);
        for (std::size_t start = 0; start < audio.size(); start += 1024) {
            st.t += 85333us;
            st.modem.capture(std::span(audio).subspan(start, std::min<std::size_t>(1024, audio.size() - start)));
        }
    };
    // DemodDecode4FSKPing tells the host of every Ping decoded in DISC with
    // LISTEN on: "PING caller>target S:N quality", after the PENDING notice.
    const auto pingNotice = [](std::vector<std::string> lines) {
        REQUIRE(lines.size() >= 2);
        CHECK(lines[0] == "PENDING");
        CHECK_MESSAGE(lines[1].starts_with("PING W1AW>K1ABC "), lines[1]);
        int sn = -99, q = -1;
        std::istringstream fields(lines[1].substr(16));
        fields >> sn >> q;
        CHECK(sn > -20);  // Compute4FSKSN, not clamped as PingAck's is
        CHECK(sn < 60);
        CHECK(q >= 50);
        lines.erase(lines.begin() + 1);
        return lines;
    };
    SUBCASE("to me") {
        auto s = harnessSettings();
        s.callsign = "K1ABC";
        Station st(s);
        receive(st);
        CHECK(pingNotice(st.host.take()) == std::vector<std::string>{"PENDING", "PINGREPLY"});
        REQUIRE(st.nextPlay());
        // EncodePingAck's label: "PingAck_S:N= 12dB  Q=80" or "PingAck_S:N> 20dB  Q=80".
        const auto& label = st.modem.lastWaveName();
        CHECK_MESSAGE((label.starts_with("PingAck_S:N= ") || label.starts_with("PingAck_S:N> 20dB  Q=")), label);
        CHECK_MESSAGE(label.find("dB  Q=") != std::string::npos, label);
        CHECK(withoutPtt(st.host.take()).empty());
    }
    SUBCASE("to one of my aux calls") {
        auto s = harnessSettings();
        s.auxCalls = {"K1ABC"};
        Station st(s);
        receive(st);
        CHECK(pingNotice(st.host.take()) == std::vector<std::string>{"PENDING", "PINGREPLY"});
    }
    SUBCASE("not to me, or PingAck disabled") {
        Station st(harnessSettings());
        receive(st);
        CHECK(pingNotice(st.host.take()) == std::vector<std::string>{"PENDING", "CANCELPENDING"});
        auto s = harnessSettings();
        s.callsign = "K1ABC";
        s.enablePingAck = false;
        Station off(s);
        receive(off);
        CHECK(pingNotice(off.host.take()) == std::vector<std::string>{"PENDING", "CANCELPENDING"});
        CHECK_FALSE(off.nextPlay(2s));
    }
}

TEST_CASE("SendID with and without CW ID") {
    Station st(harnessSettings());
    const ardop::core::Modulator mod;
    const auto id = mod.mod4FskData(*ardop::core::encodeIdFrame("W1AW", "FN31pr"), {160, 0});
    REQUIRE(id.has_value());

    st.modem.sendId(false);
    REQUIRE(st.radio.played.size() == 1);  // played at once, no SendFrame delay
    CHECK(st.radio.played[0].size() == id->size());
    CHECK(st.host.received == std::vector<std::string>{ardop::test::toHex(std::vector<std::uint8_t>{
                              'I', 'D', 'F', ' ', 'W', '1', 'A', 'W', ':', '[', 'F', 'N', '3', '1', 'p', 'r', ']', ' '})});
    st.modem.sendId(false);  // while playing: not sent (the host still gets IDF)
    CHECK(st.radio.played.size() == 1);
    st.endPlayback();
    CHECK_FALSE(st.modem.framePending());  // DISC: nothing repeats

    st.modem.sendId(true);
    REQUIRE(st.radio.played.size() == 2);
    const auto cw = mod.cwId("DE W1AW");
    CHECK(st.radio.played[1].size() == id->size() + 4801 + cw.size());
    CHECK(st.modem.lastWaveName() == "IDFrame_W1AW [FN31pr] + CWID");
    CHECK(st.radio.played[1][id->size() + 4800] == 0);
    // CW: 6 dots of lead-in, then D (-..), E (.), " " (6 dots), W, 1, A, W,
    // each with 3 dots after, then a 3 dot tail (upstream's table: D = &H75,
    // E = &H1, W = &H177, 1 = &H17777, A = &H17).
    const auto dots = [](int code) {
        int n = 0;
        for (int mask = 0x40000000; mask > 0; mask /= 2)
            if (n > 0 || (mask & code) != 0) ++n;
        return n;
    };
    const int expectDots = 6 + dots(0x75) + 3 + dots(0x1) + 3 + 6 + 3 + dots(0x177) + 3 + dots(0x17777) + 3 +
                           dots(0x17) + 3 + dots(0x177) + 3 + 3;
    CHECK(cw.size() == static_cast<std::size_t>(expectDots) * 768);
    CHECK(mod.cwId("W1AW-7") == mod.cwId("W1AW"));
    CHECK(mod.cwId("w1aw") == mod.cwId("W1AW"));
}

TEST_CASE("The Send menu's CWID (FSK): the CW ID alone") {
    Station st(harnessSettings());
    const ardop::core::Modulator mod;
    st.modem.sendFskCwId();
    REQUIRE(st.radio.played.size() == 1);
    const auto cw = mod.cwId("DE W1AW");
    CHECK(std::equal(st.radio.played[0].begin(), st.radio.played[0].end(), cw.begin(), cw.end(),
                     [](std::int16_t a, std::int32_t b) { return a == b; }));
    CHECK(st.modem.lastWaveName() == "FSK CWID:  DE W1AW");
    CHECK(st.host.received.empty());  // no IDF to the host
    st.modem.sendFskCwId();           // while playing: nothing
    CHECK(st.radio.played.size() == 1);
}

TEST_CASE("PING repeats in DISC, FEC mode") {
    Station st(harnessSettings());
    REQUIRE(st.modem.sendPing("W1AW", "K1ABC", 3));
    int plays = 0;
    while (st.nextPlay()) {
        ++plays;
        CHECK(st.modem.lastWaveName() == "Ping_W1AW>K1ABC");
        st.endPlayback();
    }
    CHECK(plays == 3);
}

TEST_CASE("FEC: the 10 minute ID replaces the frame being repeated") {
    Station st(harnessSettings());
    REQUIRE(st.modem.startFec(payload(0, 200), "4PSK.500.100", 2, false));
    REQUIRE(st.nextPlay());
    const auto first = st.radio.played.back();
    st.t += 11min;  // the ID is due when the first repeat is decided
    st.endPlayback();
    REQUIRE(st.nextPlay());
    const auto idFrame = st.radio.played.back();
    CHECK(idFrame != first);
    CHECK(st.modem.lastWaveName() == "4PSK.500.100.O");  // the label is not changed
    // The ID does not count as a send, so both repeats of the data frame
    // send the ID as well: the data frame went out once.
    for (int repeat = 0; repeat < 2; ++repeat) {
        st.endPlayback();
        REQUIRE(st.nextPlay());
        CHECK(st.radio.played.back() == idFrame);
    }
    st.endPlayback();
    REQUIRE(st.nextPlay());  // then the next data frame
    CHECK(st.modem.lastWaveName() == "4PSK.500.100.E");
}

TEST_CASE("StartFEC validation") {
    Station st(harnessSettings());
    const auto data = payload(0, 10);
    CHECK_FALSE(st.modem.startFec({}, "4PSK.500.100", 2, false));  // no data
    CHECK_FALSE(st.modem.startFec(data, "4PSK.500.100", 6, false));
    CHECK_FALSE(st.modem.startFec(data, "4PSK.500.999", 2, false));
    CHECK(st.host.take().empty());
    CHECK(st.modem.startFec(data, "4psk.500.100", 2, false));  // mode is case-insensitive
    CHECK(st.modem.protocolState() == ProtocolState::fecSend);
    CHECK(st.modem.startFec(data, "anything", 9, true));  // while sending: queued
    CHECK(st.modem.outbound().queued() == 10);
    auto bad = harnessSettings();
    bad.callsign = "";
    Station noCall(bad);
    CHECK_FALSE(noCall.modem.startFec(data, "4PSK.500.100", 2, false));
}
