// The protocol skeleton: state, outbound queue, timers, the modem's poll
// tick, transmit path and DISC busy reports (ARDOPprotocol.vb and Main.vb,
// ARDOP_Win 1.0.2.9).

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "ardop/channel/channel.hpp"
#include "ardop/core/frame_encoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/protocol/modem.hpp"
#include "ardop/protocol/outbound_queue.hpp"
#include "ardop/protocol/poll_timer.hpp"
#include "ardop/protocol/protocol_state.hpp"
#include "support/json.hpp"
#include "support/modem_peer.hpp"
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
    bool connected = true;
    std::vector<std::string> commands;
    bool hostConnected() const override { return connected; }
    void command(std::string_view text) override { commands.emplace_back(text); }
    std::vector<std::string> take() { return std::exchange(commands, {}); }
};

struct Radio final : Transmitter {
    std::vector<std::vector<std::int16_t>> played;
    std::vector<bool> radioPtt;
    int stops = 0;
    bool fail = false;
    bool play(std::span<const std::int16_t> samples) override {
        if (fail) return false;
        played.emplace_back(samples.begin(), samples.end());
        return true;
    }
    void stop() override { ++stops; }
    void keyRadio(bool keyed) override { radioPtt.push_back(keyed); }
};

struct FakeClock {
    TimePoint t = TimePoint{} + 24h;
    Modem::Clock fn() {
        return [this] { return t; };
    }
};

// A modem with its codec started (DISC) and the commands so far discarded.
struct Rig {
    FakeClock clock;
    Host host;
    Radio radio;
    Modem modem;
    explicit Rig(Settings s = {}) : modem(std::move(s), host, radio, clock.fn()) {
        modem.setWallClock([] { return std::chrono::system_clock::time_point{} + std::chrono::seconds(1764979200); });
        modem.codecStarted();
        host.take();
    }
    // Poll every 40 ms for `d`.
    void run(std::chrono::milliseconds d) {
        for (auto end = clock.t + d; clock.t < end;) {
            clock.t += Modem::kPollInterval;
            modem.poll();
        }
    }
    // Let the radio finish what it is playing, then poll once.
    void finishPlayback() {
        modem.playbackFinished();
        clock.t += Modem::kPollInterval;
        modem.poll();
    }
};

std::vector<std::int32_t> frame(std::size_t n = 2400, std::int32_t value = 1000) { return std::vector<std::int32_t>(n, value); }

}  // namespace

TEST_CASE("Protocol state names and bandwidths") {
    CHECK(hostName(ProtocolState::irsToIss) == "IRSTOISS");
    CHECK(displayName(ProtocolState::irsToIss) == "IRStoISS");
    CHECK(hostName(ProtocolState::fecRcv) == "FECRCV");
    CHECK(extractArqBandwidth("500MAX") == 500);
    CHECK(extractArqBandwidth("2000forced") == 2000);
    CHECK(extractArqBandwidth("") == 200);
    CHECK(extractArqBandwidth("1000") == 200);  // neither M nor F
    CHECK(busyDetectorBandwidth("1000FORCED") == 1000);
    CHECK(busyDetectorBandwidth("1000forced") == 0);  // Select Case is case-sensitive
}

TEST_CASE("Outbound queue reports BUFFER as ARDOP_Win") {
    std::vector<int> reports;
    OutboundQueue q([&](int n) { reports.push_back(n); });
    const std::vector<std::uint8_t> abc{'a', 'b', 'c', 'd', 'e'};

    q.add({});
    CHECK(reports.empty());
    q.add(abc);
    CHECK(reports.back() == 5);
    auto first = q.take(2);
    CHECK(first == std::vector<std::uint8_t>{'a', 'b'});
    CHECK(q.queued() == 3);
    CHECK(reports.back() == 5);  // queued + being sent
    q.add(std::vector<std::uint8_t>{'f'});
    CHECK(reports.back() == 6);

    // A failed frame goes back to the front; only the queue is reported.
    q.restore(first);
    CHECK(q.beingSent().empty());
    CHECK(reports.back() == 6);
    CHECK(q.take(10) == std::vector<std::uint8_t>{'a', 'b', 'c', 'd', 'e', 'f'});
    CHECK(reports.back() == 6);
    const auto before = reports.size();
    CHECK(q.take(0).empty());  // length 0: no report, nothing being sent
    CHECK(reports.size() == before);
    CHECK(q.beingSent().empty());

    // Purge keeps the frame being sent and the queue for RestoreBuffer.
    q.add(abc);
    (void)q.take(1);
    q.clear();
    CHECK(reports.back() == 0);
    CHECK(q.queued() == 0);
    CHECK(q.purged() == abc);
    q.restorePurged();
    CHECK(q.queued() == 5);
    CHECK(reports.back() == 5);
    // An empty queue still reports 0 when asked for data.
    OutboundQueue empty([&](int n) { reports.push_back(n); });
    CHECK(empty.take(4).empty());
    CHECK(reports.back() == 0);
}

TEST_CASE("Poll timers and continuations") {
    const TimePoint t0{};
    PollTimer timer(100ms);
    timer.start(t0);
    timer.start(t0 + 90ms);  // already running: not restarted
    CHECK_FALSE(timer.elapsed(t0 + 99ms));
    CHECK(timer.elapsed(t0 + 100ms));
    CHECK(timer.elapsed(t0 + 200ms));  // AutoReset
    timer.stop();
    timer.start(t0 + 250ms);  // Stop : Start restarts
    CHECK_FALSE(timer.elapsed(t0 + 300ms));
    CHECK(timer.elapsed(t0 + 350ms));

    Continuations c;
    std::vector<int> ran;
    bool ready = false;
    c.after(t0 + 2s, [&] { ran.push_back(1); });
    c.when([&] { return ready; }, t0 + 10s, [&] { ran.push_back(2); });
    c.run(t0 + 1s);
    CHECK(ran.empty());
    ready = true;
    c.run(t0 + 1500ms);
    CHECK(ran == std::vector<int>{2});
    c.run(t0 + 2s);
    CHECK(ran == std::vector<int>{2, 1});
    CHECK(c.empty());
}

TEST_CASE("Modem protocol state and LISTEN") {
    FakeClock clock;
    Host host;
    Radio radio;
    Modem modem({}, host, radio, clock.fn());
    CHECK(modem.protocolState() == ProtocolState::offline);
    modem.codecStarted();
    CHECK(host.take() == std::vector<std::string>{"NEWSTATE DISC"});
    modem.setProtocolState(ProtocolState::disc);  // unchanged: nothing sent
    CHECK(host.take().empty());

    modem.setProtocolState(ProtocolState::fecSend);
    CHECK(modem.connection().sessionId == 0xFF);
    CHECK(modem.connection().calcLeader == 160);
    host.connected = false;  // NEWSTATE only goes to a connected host
    modem.setProtocolState(ProtocolState::fecRcv);
    CHECK(host.take() == std::vector<std::string>{"NEWSTATE FECSEND"});
    host.connected = true;

    modem.setListen(false);
    CHECK(modem.protocolState() == ProtocolState::disc);
    CHECK(host.take() == std::vector<std::string>{"NEWSTATE DISC"});
    modem.setListen(true);
    CHECK(modem.listen());
    CHECK(host.take().empty());

    modem.codecStopped();
    CHECK(modem.protocolState() == ProtocolState::offline);
    CHECK(host.take() == std::vector<std::string>{"NEWSTATE OFFLINE"});

    // Data taken from the queue counts as sent.
    modem.outbound().add(std::vector<std::uint8_t>(10, 1));
    CHECK(modem.getDataFromQueue(4).size() == 4);
    CHECK(modem.connection().bytesSent == 4);
    CHECK(host.take() == std::vector<std::string>{"BUFFER 10", "BUFFER 10"});
}

TEST_CASE("Modem transmit: SendFrame, MainPoll, PTT and playback") {
    Rig rig;
    auto& m = rig.modem;

    m.sendFrame(frame(), "TEST", 200);
    CHECK(m.framePending());
    rig.run(160ms);
    CHECK(rig.radio.played.empty());
    rig.run(80ms);  // past the 200 ms delay
    REQUIRE(rig.radio.played.size() == 1);
    CHECK(rig.radio.played[0].size() == 2400);
    CHECK(rig.host.take() == std::vector<std::string>{"PTT TRUE"});
    CHECK(m.soundIsPlaying());
    CHECK(m.pttKeyed());
    CHECK_FALSE(m.framePending());

    // While playing, captured audio is the station's own signal: ignored.
    const std::vector<std::int16_t> block(1024, 0);
    m.capture(block);
    CHECK(m.receiver().readPointer() == 0);

    // Playback ends: PTT drops; nothing repeats (no FEC or ARQ yet).
    const auto released = rig.clock.t + Modem::kPollInterval;
    rig.finishPlayback();
    CHECK(rig.host.take() == std::vector<std::string>{"PTT FALSE"});
    CHECK(m.pttReleasedAt() == released);
    CHECK_FALSE(m.framePending());
    rig.run(2s);
    CHECK(rig.radio.played.size() == 1);

    SUBCASE("a frame sent during playback waits for the end") {
        m.sendFrame(frame(1200, 5), "A");
        rig.run(80ms);
        REQUIRE(rig.radio.played.size() == 2);
        m.sendFrame(frame(1500, 7), "B", 100);
        rig.run(400ms);
        CHECK(rig.radio.played.size() == 2);
        rig.finishPlayback();
        CHECK(m.framePending());
        CHECK(m.lastWaveName() == "B");
        rig.run(160ms);
        REQUIRE(rig.radio.played.size() == 3);
        CHECK(rig.radio.played[2].size() == 1500);
    }
    SUBCASE("a frame under 1000 samples is refused; the last one stays") {
        m.sendFrame(frame(999, 3), "SHORT");
        rig.run(80ms);
        REQUIRE(rig.radio.played.size() == 2);
        CHECK(rig.radio.played[1].size() == 2400);
        CHECK(m.lastWaveName() == "TEST");
    }
    SUBCASE("samples wrap to 16 bits as CreateWaveStream's byte split") {
        std::vector<std::int32_t> s(1000, 0);
        s[0] = 40000;
        s[1] = -40000;
        s[2] = -1;
        m.sendFrame(s, "WRAP");
        rig.run(80ms);
        REQUIRE(rig.radio.played.size() == 2);
        CHECK(rig.radio.played[1][0] == static_cast<std::int16_t>(40000 - 65536));
        CHECK(rig.radio.played[1][1] == static_cast<std::int16_t>(-40000 + 65536));
        CHECK(rig.radio.played[1][2] == -1);
    }
    SUBCASE("no codec, no transmission") {
        m.codecStopped();
        rig.host.take();
        m.sendFrame(frame(), "X");
        rig.run(200ms);
        CHECK(rig.radio.played.size() == 1);
        CHECK(rig.host.take().empty());
    }
    SUBCASE("a device failure releases PTT") {
        rig.radio.fail = true;
        m.sendFrame(frame(), "X");
        rig.run(80ms);
        CHECK(rig.host.take() == std::vector<std::string>{"PTT TRUE", "PTT FALSE"});
        CHECK_FALSE(m.soundIsPlaying());
    }
}

TEST_CASE("Modem keys the radio when radio control is on") {
    Settings s;
    s.radioControl = true;
    Rig rig(s);
    rig.modem.sendFrame(frame(), "X");
    rig.run(80ms);
    rig.finishPlayback();
    CHECK(rig.radio.radioPtt == std::vector<bool>{false, true, false});  // codec start insurance, key, release
    CHECK(rig.host.take().empty());
}

TEST_CASE("Modem repeats in IRStoISS at VB Rnd intervals") {
    Settings s;
    s.protocolMode = ProtocolMode::arq;
    Rig rig(s);
    auto& m = rig.modem;
    ModemTestPeer peer{m};
    m.setProtocolState(ProtocolState::irsToIss);
    peer.setArq(ArqSubState::irsData, true);
    m.sendFrame(frame(), "BREAK");
    CHECK_FALSE(m.repeating());
    rig.run(40ms);  // IRStoISS plays from the last branch, re-randomising the interval
    REQUIRE(rig.radio.played.size() == 1);
    // VB's first two Rnd values from the default seed: 0.7055475, 0.533424.
    CHECK(m.frameRepeatInterval() == 1000 + 1411);
    rig.finishPlayback();
    CHECK(m.framePending());
    CHECK(m.frameRepeatInterval() == 1000 + 533);
    rig.run(1520ms);
    CHECK(rig.radio.played.size() == 1);
    rig.run(40ms);
    CHECK(rig.radio.played.size() == 2);
}

// Review 2026-12-07 I1/P1: in IRStoISS a data frame is answered with BREAK
// and an ACK makes the station the ISS from the frame type alone, before
// any decode, whatever the protocol mode and even after the ARQ timeout has
// triggered (ProcessNewSamples tests neither).
TEST_CASE("Modem in IRStoISS answers data and ACK frames without decoding them") {
    Settings s;
    s.protocolMode = ProtocolMode::arq;
    Rig rig(s);
    auto& m = rig.modem;
    ModemTestPeer peer{m};
    int dataType = -1;
    for (int t = 0; t < 256 && dataType < 0; ++t)
        if (ardop::core::isDataFrame(static_cast<std::uint8_t>(t))) dataType = t;
    REQUIRE(dataType >= 0);
    m.setProtocolState(ProtocolState::irsToIss);
    peer.setArq(ArqSubState::irsData, false);
    peer.setTimeoutTriggered(true);

    CHECK_FALSE(peer.beforeDecode(dataType));  // not decoded: BREAK
    CHECK(m.protocolState() == ProtocolState::irsToIss);
    CHECK(peer.arqRepeat());
    CHECK(m.framePending());  // the BREAK, after the ARQ reply delay
    rig.run(1000ms);
    REQUIRE(rig.radio.played.size() == 1);
    rig.finishPlayback();

    CHECK(peer.beforeDecode(0x30));  // an ID frame is still decoded
    m.outbound().add(std::vector<std::uint8_t>(100, 0x55));
    CHECK_FALSE(peer.beforeDecode(0xE5));  // an ACK: the ISS now, sending
    CHECK(m.protocolState() == ProtocolState::iss);
    CHECK(m.arqState() == ArqSubState::issData);
}

// Review 2026-12-07 P2: after a playback-device failure ARDOP_Win clears
// blnFramePending (Main.vb HandlePendingPlaybackDeviceFailure), so a frame
// waiting to be repeated is not played from DISC after the restart.
TEST_CASE("Modem: a playback-device failure drops the frame waiting to be repeated") {
    for (const bool failed : {false, true}) {
        CAPTURE(failed);
        Settings s;
        s.protocolMode = ProtocolMode::arq;
        Rig rig(s);
        auto& m = rig.modem;
        ModemTestPeer peer{m};
        m.setProtocolState(ProtocolState::iss);
        peer.setArq(ArqSubState::issData, true);
        m.sendFrame(frame(), "4PSK.500.100.E");
        rig.run(200ms);
        REQUIRE(rig.radio.played.size() == 1);
        rig.finishPlayback();
        REQUIRE(m.framePending());  // the repeat, due in frameRepeatInterval
        // The device fails before the repeat; the codec restarts in a second.
        if (failed) m.playbackDeviceFailed();
        m.codecStopped();
        CHECK_FALSE(m.pttKeyed());
        rig.run(1000ms);
        m.codecStarted();
        CHECK(m.protocolState() == ProtocolState::disc);
        rig.run(5000ms);
        // Without the failure (capture silence, as upstream) the old frame
        // is still pending and plays once from DISC.
        CHECK(rig.radio.played.size() == (failed ? 1u : 2u));
    }
}

// Review 2026-12-07 P4: the Send menu's gate (MainPoll enables
// SendIDToolStripMenuItem in DISC with nothing playing), which the GUI's
// actions test again on the engine thread.
TEST_CASE("Modem: the Send menu is open only in DISC with nothing playing") {
    Settings s;
    s.protocolMode = ProtocolMode::arq;
    Rig rig(s);
    auto& m = rig.modem;
    CHECK(m.sendMenuEnabled());
    m.sendTwoToneTest();
    CHECK_FALSE(m.sendMenuEnabled());  // playing
    rig.finishPlayback();
    CHECK(m.sendMenuEnabled());
    for (const auto state : {ProtocolState::irs, ProtocolState::iss, ProtocolState::idle, ProtocolState::irsToIss,
                             ProtocolState::fecSend, ProtocolState::fecRcv, ProtocolState::offline}) {
        m.setProtocolState(state);
        CAPTURE(hostName(state));
        CHECK_FALSE(m.sendMenuEnabled());
    }
}

TEST_CASE("Modem ARQ timeouts and the final ID") {
    Settings s;
    s.callsign = "W1AW";
    s.gridSquare = "FN31";
    s.protocolMode = ProtocolMode::arq;
    Rig rig(s);
    auto& m = rig.modem;
    ModemTestPeer peer{m};

    SUBCASE("ARQ timeout: ID, DISCONNECTED, DISC 2 s later") {
        peer.setLocalCallsign("W1AW");
        m.setProtocolState(ProtocolState::iss);
        rig.host.take();
        peer.setConnected(rig.clock.t);
        rig.run(119s);
        CHECK_FALSE(peer.sendTimeoutRunning());
        rig.run(1200ms);  // > 120 s: PollARQTimeout starts the 100 ms send timeout
        CHECK(rig.host.take() == std::vector<std::string>{"DISCONNECTED"});
        CHECK(m.lastWaveName() == "IDFrame_W1AW [FN31]");  // Encode4FSKIDFrame's strLastWavStream
        // The ID goes out 100 ms later; the DISC waits 2 s and for the ID to end.
        rig.run(200ms);
        REQUIRE(rig.radio.played.size() == 1);
        const auto id = ardop::core::Modulator().mod4FskData(*ardop::core::encodeIdFrame("W1AW", "FN31"),
                                                              {160, 0});
        CHECK(rig.radio.played[0].size() == id->size());
        rig.run(2s);
        CHECK(m.protocolState() == ProtocolState::iss);  // DISC held until playback ends
        rig.finishPlayback();
        CHECK(m.protocolState() == ProtocolState::disc);
        CHECK(m.frameRepeatInterval() == 1500);
        rig.run(200ms);
        REQUIRE(rig.radio.played.size() == 2);
        CHECK(rig.host.take() ==
              std::vector<std::string>{"PTT TRUE", "BUFFER 0", "PTT FALSE", "NEWSTATE DISC", "PTT TRUE"});
    }
    SUBCASE("IRS pending timeout after 15 s") {
        m.setProtocolState(ProtocolState::irs);
        rig.host.take();
        peer.startIrsPendingTimeout();
        rig.run(14960ms);
        CHECK(rig.host.take().empty());
        rig.run(80ms);
        CHECK(rig.host.take() == std::vector<std::string>{
                                     "DISCONNECTED",
                                     "STATUS ARQ CONNECT REQUEST TIMEOUT FROM PROTOCOL STATE: IRS @ 2025/12/06 00:00:00"});
        rig.run(1920ms);  // to 16.96 s
        CHECK(m.protocolState() == ProtocolState::irs);
        rig.run(80ms);
        CHECK(m.protocolState() == ProtocolState::disc);
    }
    SUBCASE("final ID 5 s after the timer is (re)started, if the call is valid") {
        peer.startFinalId("W1AW");
        rig.run(3s);
        peer.startFinalId("W1AW");  // Stop : Start restarts
        rig.run(4960ms);
        CHECK_FALSE(m.framePending());
        rig.run(80ms);
        CHECK(m.framePending());
        rig.run(1s);
        CHECK(rig.radio.played.size() == 1);
        rig.finishPlayback();
        peer.startFinalId("NOT A CALL");
        rig.run(6s);
        CHECK(rig.radio.played.size() == 1);
    }
}

TEST_CASE("Modem reports BUSY in DISC as ARDOP_Win's detector decides") {
    // The busy-table cases without a bandwidth change, through the whole
    // capture path: BUSY TRUE/FALSE must follow the vector's busy string.
    const fs::path vectors(ARDOP_VECTOR_DIR);
    const auto table = Json::parse(slurp(vectors / "ardop_win_busy" / "busy_cases.json"));
    int checked = 0, transitions = 0;
    for (const auto& c : table["cases"].array) {
        if (c["switchBlock"].asInt() >= 0 || c["busyDet"].asInt() != 5) continue;
        const std::string frameName = c["frame"].string;
        const std::string bw = c["arqBandwidth"].array[0].string;
        CAPTURE(frameName);
        CAPTURE(bw);
        CAPTURE(c["snDb"].asInt());
        const auto wav = ardop::test::readWav(vectors / "ardop_win" / (frameName + ".wav"));
        REQUIRE(wav.has_value());
        std::vector<std::int32_t> padded(12000, 0);
        padded.insert(padded.end(), wav->samples.begin(), wav->samples.end());
        padded.resize(padded.size() + 84000, 0);
        const auto noisy = ardop::channel::addUpstreamNoise(padded, c["snDb"].asInt(), static_cast<float>(c["rndSeed"].asInt()));
        std::vector<std::int16_t> input(noisy.size());
        std::ranges::transform(noisy, input.begin(),
                               [](std::int32_t s) { return static_cast<std::int16_t>(std::clamp(s, -32768, 32767)); });

        Settings s;
        // ARQ mode: an FEC receiver would enter FECRcv on the data frame,
        // which (as upstream) pauses the busy detector.
        s.protocolMode = ProtocolMode::arq;
        s.arqBandwidth = bw;
        s.busyDet = 5;
        s.tuningRange = 100;
        FakeClock clock;
        const auto base = clock.t;
        Host host;
        Radio radio;
        Modem modem(s, host, radio, clock.fn());
        modem.codecStarted();
        host.take();
        std::vector<std::string> want;
        char last = '0';
        const std::string busy = c["busy"].string;
        for (std::size_t k = 0; k < busy.size(); ++k) {
            clock.t = base + std::chrono::nanoseconds(100 * std::llround(static_cast<double>(k) * 1024.0 * 1e7 / 12000));
            modem.capture(std::span(input).subspan(k * 1024, 1024));
            if (busy[k] != last) want.emplace_back(busy[k] == '1' ? "BUSY TRUE" : "BUSY FALSE");
            last = busy[k];
        }
        std::vector<std::string> busyReports;
        for (auto& cmd : host.take())
            if (cmd.starts_with("BUSY")) busyReports.push_back(cmd);
        CHECK(busyReports == want);
        CHECK(modem.protocolState() == ProtocolState::disc);
        transitions += static_cast<int>(want.size());
        ++checked;
    }
    CHECK(checked == 24);
    CHECK(transitions > 0);
    MESSAGE(transitions << " BUSY reports checked");
}

TEST_CASE("Modem with the busy detector off sends BUSY FALSE every 10 s, only in DISC") {
    Settings s;
    s.busyDet = 0;
    Rig rig(s);
    const std::vector<std::int16_t> block(1024, 0);
    std::vector<int> at;  // block index of each report
    for (int k = 0; k < 300; ++k) {  // 25.6 s
        rig.clock.t += std::chrono::microseconds(85333);
        rig.modem.capture(block);
        for (const auto& cmd : rig.host.take()) {
            CHECK(cmd == "BUSY FALSE");
            at.push_back(k);
        }
    }
    // First report once 10 s have passed since 8 s before start-up, then every 10 s.
    CHECK(at == std::vector<int>{23, 141, 259});

    rig.modem.setProtocolState(ProtocolState::fecRcv);
    rig.host.take();
    for (int k = 0; k < 200; ++k) {
        rig.clock.t += std::chrono::microseconds(85333);
        rig.modem.capture(block);
    }
    CHECK(rig.host.take().empty());
}
