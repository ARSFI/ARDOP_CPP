// The monitor feed (protocol/monitor.hpp): what ARDOP_Win's main window
// shows, at the points upstream posts it to queTNCStatus.  SwiftARDOP's
// MonitorTests, with upstream's own label formats where they differ.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "ardop/protocol/modem.hpp"
#include "ardop/protocol/monitor.hpp"
#include "support/arq_link.hpp"

using namespace ardop::protocol;
using namespace ardop::test::arq;
using namespace std::chrono_literals;
namespace mon = ardop::protocol::monitor;

namespace {

struct Feed {
    std::vector<mon::Event> events;
    void attach(Modem& m) {
        m.setMonitorSink([this](const mon::Event& e) { events.push_back(e); });
    }
    template <class T>
    [[nodiscard]] std::vector<T> all() const {
        std::vector<T> out;
        for (const auto& e : events)
            if (const T* v = std::get_if<T>(&e)) out.push_back(*v);
        return out;
    }
    template <class T>
    [[nodiscard]] bool has(const T& want) const {
        const auto v = all<T>();
        return std::ranges::find(v, want) != v.end();
    }
    [[nodiscard]] std::vector<mon::ReceivedFrame::Frame> received() const {
        std::vector<mon::ReceivedFrame::Frame> out;
        for (const auto& r : all<mon::ReceivedFrame>())
            if (r.frame) out.push_back(*r.frame);
        return out;
    }
    [[nodiscard]] std::string receivedList() const {
        std::string s;
        for (const auto& f : received()) s += f.label + "/" + std::to_string(static_cast<int>(f.phase)) + " ";
        return s;
    }
};

using Phase = mon::ReceivedFrame::Phase;

bool hasFrame(const Feed& f, std::string_view prefix, Phase phase) {
    return std::ranges::any_of(f.received(), [&](const auto& r) { return r.phase == phase && r.label.starts_with(prefix); });
}

std::vector<std::int16_t> tone(double hz, double amplitude, std::size_t n) {
    std::vector<std::int16_t> s(n);
    for (std::size_t i = 0; i < n; ++i)
        s[i] = static_cast<std::int16_t>(std::lround(amplitude * std::sin(2 * std::numbers::pi * hz * static_cast<double>(i) / 12000)));
    return s;
}

}  // namespace

TEST_CASE("Monitor: a session shows what ARDOP_Win's window shows") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    Feed a, b;
    a.attach(l.a.modem);
    b.attach(l.b.modem);
    const auto data = payload(300, 1);
    REQUIRE(l.connect(data));
    REQUIRE(l.runUntil([&] { return l.b.host.arq.size() >= data.size(); }, 120s));

    // Caller: the status item, the transmit label (strLastWavStream), the state.
    CHECK(a.has(mon::Activity{"Calling K1ABC"}));
    CHECK(a.has(mon::TransmittedFrame{"ConReq500M_W1AW>K1ABC"}));
    CHECK(a.has(mon::TransmittedFrame{}));  // cleared when playback ends
    CHECK(a.has(mon::State{ProtocolState::iss}));
    CHECK(a.has(mon::Activity{"Connected K1ABC"}));
    // Answering station: offset, the ConReq label as DecodeFrame writes it,
    // the 4FSK plot, the ConAck it sends with its leader time.
    CHECK_FALSE(b.all<mon::Leader>().empty());
    CHECK_MESSAGE(hasFrame(b, "ConReq500M W1AW>K1ABC", Phase::decoded), b.receivedList());
    CHECK(b.has(mon::Activity{"Connected W1AW"}));
    CHECK(std::ranges::any_of(b.all<mon::TransmittedFrame>(),
                              [](const auto& t) { return t.label && t.label->starts_with("ConAck500_"); }));
    const auto bq = b.all<mon::Quality>();
    CHECK(std::ranges::any_of(bq, [](const auto& q) {
        return q.constellation.modulation == ardop::core::Modulation::FSK4 && q.constellation.quality > 50 &&
               q.constellation.toneMags.size() >= 40;
    }));
    // A data frame (500MAX starts at 4PSK.200.100) is announced while arriving, then decoded.
    CHECK_MESSAGE(hasFrame(b, "4PSK.200.100.", Phase::receiving), b.receivedList());
    CHECK(hasFrame(b, "4PSK.200.100.", Phase::decoded));
    CHECK(std::ranges::any_of(bq, [](const auto& q) {
        return q.constellation.modulation == ardop::core::Modulation::PSK4 && q.constellation.quality > 50 &&
               q.constellation.phases.size() == q.constellation.mags.size() && q.constellation.phases.size() > 1;
    }));
    // The plot comes before the label it belongs to.
    for (std::size_t i = 0; i < b.events.size(); ++i) {
        const auto* r = std::get_if<mon::ReceivedFrame>(&b.events[i]);
        if (r && r->frame && r->frame->phase == Phase::decoded && r->frame->label.starts_with("4PSK.")) {
            REQUIRE(i > 0);
            CHECK(std::holds_alternative<mon::Quality>(b.events[i - 1]));
            break;
        }
    }
    // The caller hears ACKs, labelled with their quality.
    CHECK_MESSAGE(hasFrame(a, "DataACK_Q", Phase::decoded), a.receivedList());
    CHECK(mon::qualityText(bq.front().constellation).ends_with(" Quality: " + std::to_string(bq.front().constellation.quality)));
}

TEST_CASE("Monitor: PING labels on both sides, and the Pinging item") {
    auto sb = stationSettings("K1ABC");
    sb.protocolMode = ProtocolMode::fec;
    Link l(stationSettings("W1AW"), sb);
    Feed a, b;
    a.attach(l.a.modem);
    b.attach(l.b.modem);
    REQUIRE(l.a.modem.sendPing("W1AW", "K1ABC", 2));
    CHECK(a.has(mon::Activity{"Pinging K1ABC"}));
    REQUIRE(l.runUntil([&] { return l.a.host.sawPrefix("PINGACK "); }, 20s));
    l.run(5s);
    CHECK_MESSAGE(hasFrame(b, "Ping_W1AW>K1ABC S:N=", Phase::decoded), b.receivedList());
    CHECK_MESSAGE(hasFrame(a, "PingAck_S:N", Phase::decoded), a.receivedList());
    CHECK(std::ranges::any_of(b.all<mon::TransmittedFrame>(),
                              [](const auto& t) { return t.label && t.label->starts_with("PingAck_S:N"); }));
    CHECK(a.has(mon::Activity{}));  // hidden when the repeats end
}

TEST_CASE("Monitor: an ARQ timeout hides the status item (mnuBusy FALSE)") {
    auto sa = stationSettings("W1AW");
    sa.arqTimeout = 30;
    Link l(sa, stationSettings("K1ABC"));
    Feed a;
    a.attach(l.a.modem);
    REQUIRE(l.connect(payload(3000, 2)));
    l.cut = true;
    REQUIRE(l.runUntil([&] { return l.a.modem.protocolState() == ProtocolState::disc; }, 120s));
    CHECK(a.has(mon::Busy{false}));
    CHECK(a.all<mon::State>().back() == mon::State{ProtocolState::disc});
    // The timeout ID carries Encode4FSKIDFrame's label.
    CHECK(std::ranges::any_of(a.all<mon::TransmittedFrame>(),
                              [](const auto& t) { return t.label == std::optional<std::string>("IDFrame_W1AW [FN31pr]"); }));
}

TEST_CASE("Monitor: receive level every fifth block, with upstream's decay") {
    mon::LevelMeter meter;
    const auto loud = tone(1500, 10000, 1024 * 10);
    std::vector<int> levels;
    for (std::size_t i = 0; i < 10; ++i)
        if (const auto v = meter.block(std::span(loud).subspan(i * 1024, 1024), false)) levels.push_back(*v);
    // Posts on the 5th and 10th blocks: sqrt(10000) = 100; the decayed 9000 is refreshed to 10000.
    CHECK(levels == std::vector<int>{100, 100});

    mon::LevelMeter m2;
    const std::vector<std::int16_t> tx(1024, 30000), quiet(1024, 0);
    for (int i = 0; i < 5; ++i) CHECK_FALSE(m2.block(tx, true));  // playing: only the peak is tracked
    std::vector<int> after;
    for (int i = 0; i < 5; ++i)
        if (const auto v = m2.block(quiet, false)) after.push_back(*v);
    CHECK(after == std::vector<int>{173});  // CInt(sqrt(30000))
}

TEST_CASE("Monitor: spectrum lines from the Modem's capture, with the tuning lines") {
    auto s = stationSettings("W1AW");
    s.tuningRange = 100;
    Link l(s, stationSettings("K1ABC"));
    Feed a;
    a.attach(l.a.modem);
    const auto t = tone(1500, 8000, 1024 * 6);
    for (std::size_t i = 0; i < 6; ++i) l.a.modem.capture(std::span(t).subspan(i * 1024, 1024));
    // A line every 512 samples once 2048 have arrived: 6144 samples, 9 lines.
    const auto lines = a.all<mon::Spectrum>();
    REQUIRE(lines.size() == 9);
    const auto& line = lines.back();
    REQUIRE(line.power.size() == mon::Spectrum::kBins);
    CHECK(std::ranges::max_element(line.power) - line.power.begin() == mon::Spectrum::kCentreBin);  // 1500 Hz
    // +-(250 + 100) Hz / 11.719 = 30 busy detector bins either side of 1500 Hz.
    CHECK(line.tuningLow == 73);
    CHECK(line.tuningHigh == 133);
    CHECK(line.lines != mon::Spectrum::TuningLines::detectionOff);
    CHECK(a.all<mon::ReceiveLevel>().size() == 1);

    l.a.modem.settings().busyDet = 0;
    l.a.modem.capture(std::span(t).first(1024));
    CHECK(a.all<mon::Spectrum>().back().lines == mon::Spectrum::TuningLines::detectionOff);
    l.a.modem.setProtocolState(ProtocolState::iss);
    l.a.modem.settings().busyDet = 5;
    l.a.modem.capture(std::span(t).first(1024));
    CHECK(a.all<mon::Spectrum>().back().lines == mon::Spectrum::TuningLines::busy);  // any state but DISC
}

TEST_CASE("Monitor: the display's FFT, a line every 512 samples of the latest 2048") {
    mon::SpectrumAnalyser fft;
    std::vector<std::vector<float>> lines;
    const auto keep = [&](std::vector<float> p) { lines.push_back(std::move(p)); };
    const double hz = 1500 + 10 * mon::Spectrum::kBinHz;  // ten columns above the centre
    const auto t = tone(hz, 8000, 2048 + 512 + 1536);
    fft.feed(std::span(t).first(2047), keep);
    CHECK(lines.empty());
    fft.feed(std::span(t).subspan(2047, 1), keep);  // 2048: the first line
    CHECK(lines.size() == 1);
    fft.feed(std::span(t).subspan(2048, 511), keep);
    CHECK(lines.size() == 1);
    fft.feed(std::span(t).subspan(2559, 1), keep);
    CHECK(lines.size() == 2);
    fft.feed(std::span(t).subspan(2560), keep);  // several lines from one block
    REQUIRE(lines.size() == 5);
    for (const auto& p : lines) {
        REQUIRE(p.size() == mon::Spectrum::kBins);
        const auto peak = std::ranges::max_element(p) - p.begin();
        CHECK(peak == mon::Spectrum::kCentreBin + 10);
        // The Hann window keeps a steady tone's power within a few columns.
        CHECK(p[static_cast<std::size_t>(peak + 4)] < 1e-4f * p[static_cast<std::size_t>(peak)]);
    }
}

TEST_CASE("Monitor: BUSYDET 0 shows Busy Det Disabled with each BUSY FALSE") {
    auto s = stationSettings("W1AW");
    s.busyDet = 0;
    Link l(s, stationSettings("K1ABC"));
    Feed a;
    a.attach(l.a.modem);
    l.run(12s);
    CHECK(a.has(mon::Activity{"Busy Det Disabled"}));
    CHECK(l.a.host.saw("BUSY FALSE"));
}

TEST_CASE("Monitor: no sink, no events, and a sink set later starts receiving") {
    Link l(stationSettings("W1AW"), stationSettings("K1ABC"));
    REQUIRE(l.a.modem.sendArqConnectRequest("W1AW", "K1ABC"));
    l.run(1s);
    Feed a;
    a.attach(l.a.modem);
    REQUIRE(l.runUntil([&] { return l.a.modem.connected(); }, 30s));
    CHECK(a.has(mon::Activity{"Connected K1ABC"}));
    CHECK_FALSE(a.has(mon::Activity{"Calling K1ABC"}));
}

TEST_CASE("Monitor: label formats") {
    CHECK(mon::offsetText(-12.34, 7) == "Offset:  -12.3 Hz @ 7dB");
    CHECK(mon::offsetText(5, -3) == "Offset:    5.0 Hz @ -3dB");
    CHECK(mon::offsetText(0.25, 10) == "Offset:    0.3 Hz @ 10dB");  // Format rounds half away from zero
    CHECK(mon::offsetText(-0.04, 10) == "Offset:    0.0 Hz @ 10dB");  // no "-0.0" on .NET Framework
    ardop::core::Constellation c;
    c.modulation = ardop::core::Modulation::QAM16;
    c.quality = 70;
    CHECK(mon::qualityText(c) == "16QAM Quality: 70");
    c.modulation = ardop::core::Modulation::FSK4;
    c.quality = 87;
    CHECK(mon::qualityText(c) == "4FSK Quality: 87");
}
