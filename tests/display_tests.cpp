// The GUI's graphics and status display (src/display), against values
// worked by hand from Main.vb's formulas (ARDOP_Win 1.0.2.9).

#include <doctest/doctest.h>

#include <cmath>

#include "ardop/core/busy_detector.hpp"
#include "ardop/display/graphs.hpp"
#include "ardop/display/status.hpp"

namespace {

using namespace ardop;
using display::Colour;
namespace mon = protocol::monitor;
using Lines = mon::Spectrum::TuningLines;

// The 500 Hz, 100 Hz tuning range lines: CInt((250 + 100) / 11.719) = 30.
constexpr int kLow = 73, kHigh = 133;

mon::Spectrum flat(float power, Lines lines = Lines::clear) {
    mon::Spectrum s;
    s.power.assign(mon::Spectrum::kBins, power);
    s.tuningLow = kLow;
    s.tuningHigh = kHigh;
    s.lines = lines;
    return s;
}

/// Colours equal to within one step (the levels are worked by hand without
/// the code's 1e-3 offset before the logarithm).
bool near(display::Rgb a, display::Rgb b) {
    const auto close = [](int x, int y) { return x - y <= 1 && y - x <= 1; };
    return close(a.r, b.r) && close(a.g, b.g) && close(a.b, b.b);
}

}  // namespace

TEST_CASE("display: colours and canvas") {
    CHECK(display::rgb(Colour::deepSkyBlue) == display::Rgb{0, 191, 255});
    CHECK(display::rgb(Colour::lightSalmon) == display::Rgb{255, 160, 122});
    CHECK(std::string(display::name(Colour::goldenrod)) == "Goldenrod");

    display::Canvas base(4, 3), top(4, 3);
    base.fill(Colour::black);
    top.set(1, 1, Colour::yellow);
    top.set(9, 9, Colour::yellow);  // outside: ignored
    base.drawOver(top);
    CHECK(base.at(1, 1) == Colour::yellow);
    CHECK(base.at(0, 0) == Colour::black);  // unset pixels of the top leave the base
    CHECK(base.at(-1, 0) == Colour::none);
}

TEST_CASE("display: tune lines used by these tests") {
    const auto lines = core::busyTuneLines(500, 100);
    CHECK(lines.low == kLow);
    CHECK(lines.high == kHigh);
}

TEST_CASE("display: tuning lines in panel columns") {
    // The busy detector's bin b is display columns 2b - 1 .. 2b + 1, so
    // upstream's two-column lines (72-73 and 133-134) centre on 145 and 267.
    const auto lines = display::graphLines(flat(0, Lines::busy));
    CHECK(lines.low == 145);
    CHECK(lines.high == 267);
    CHECK(lines.colour == Colour::fuchsia);
    CHECK(display::graphLines(flat(0, Lines::detectionOff)).colour == Colour::goldenrod);
    CHECK(display::graphLines(flat(0)).colour == Colour::chartreuse);
    // The panel is centred on 1500 Hz, the same span as upstream's.
    CHECK(display::kGraphColumns == 2 * display::kCentreColumn + 1);
    CHECK(display::columnOffsetHz(0) == -1207);
    CHECK(display::columnOffsetHz(display::kGraphColumns - 1) == 1207);
}

TEST_CASE("display: the waterfall's colours are a gradient of upstream's seven") {
    using display::Rgb;
    CHECK(display::waterfallColour(0) == display::rgb(Colour::black));
    CHECK(display::waterfallColour(1.0 / 6) == display::rgb(Colour::navy));
    CHECK(display::waterfallColour(0.5) == display::rgb(Colour::deepSkyBlue));
    CHECK(display::waterfallColour(4.0 / 6) == display::rgb(Colour::cyan));
    CHECK(display::waterfallColour(1) == display::rgb(Colour::orange));
    CHECK(display::waterfallColour(1.0 / 12) == Rgb{0, 0, 64});  // between Black and Navy
    CHECK(display::waterfallColour(11.0 / 12) == Rgb{248, 198, 70});  // Khaki to Orange
    CHECK(display::waterfallColour(-1) == display::rgb(Colour::black));  // clamped
    CHECK(display::waterfallColour(7) == display::rgb(Colour::orange));
}

TEST_CASE("display: the waterfall levels each line against the noise floor") {
    // The level: noise's median (8.2 dB above the floor) at 0.05, 45 dB of range.
    CHECK(display::Waterfall::level(8.2, 0) == doctest::Approx(0.05));
    CHECK(display::Waterfall::level(53.2, 0) == doctest::Approx(1.05));
    CHECK(display::Waterfall::level(28.2, 20) == doctest::Approx(0.05));

    display::Waterfall w;
    auto line = flat(1);  // 0 dB: the floor, black
    line.power[300] = 1e4f;  // 40 dB up: (40 - 8.2) / 45 + 0.05 = 0.757, Cyan to Khaki
    w.add(line);
    auto image = w.image();
    CHECK(image.width() == display::kGraphColumns);
    CHECK(image.height() == display::kWaterfallRows);
    CHECK(image.at(10, 0) == display::rgb(Colour::black));
    CHECK(near(image.at(300, 0), display::waterfallColour(display::Waterfall::level(40, 0))));
    CHECK(image.at(300, 0).r > 0);

    // A louder floor (20 dB, the radio's AGC recovering) is followed in
    // about half a second, a quieter one faster.
    w.add(flat(100));
    CHECK(w.image().at(10, 0) != display::rgb(Colour::black));  // briefly bright
    for (int k = 0; k < 20; ++k) w.add(flat(100));
    CHECK(w.image().at(10, 0) == display::rgb(Colour::black));  // the floor caught up
    for (int k = 0; k < 100; ++k) w.add(flat(100));
    for (int k = 0; k < 12; ++k) w.add(flat(1));
    CHECK(w.image().at(10, 0) == display::rgb(Colour::black));
    line = flat(1);
    line.power[10] = 1e4f;
    w.add(line);
    CHECK(near(w.image().at(10, 0), display::waterfallColour(display::Waterfall::level(40, 20.0 / 8192))));

    // Silence is black.
    display::Waterfall quiet;
    quiet.add(flat(0));
    CHECK(quiet.image().at(206, 0) == display::rgb(Colour::black));
}

TEST_CASE("display: the waterfall scrolls newest first and wraps") {
    display::Waterfall w;
    CHECK_FALSE(w.lines()[0]);
    w.add(flat(0, Lines::clear));
    w.add(flat(0, Lines::busy));
    w.add(flat(0, Lines::detectionOff));
    auto lines = w.lines();
    REQUIRE(lines.size() == display::kWaterfallRows);
    CHECK(lines[0]->colour == Colour::goldenrod);  // the latest at the top
    CHECK(lines[1]->colour == Colour::fuchsia);
    CHECK(lines[2]->colour == Colour::chartreuse);
    CHECK_FALSE(lines[3]);

    // One line more than the panel holds: the first has scrolled off, the
    // second is at the bottom.
    display::Waterfall full;
    for (int k = 0; k < display::kWaterfallRows + 1; ++k) {
        auto line = flat(1, k == 1 ? Lines::busy : Lines::clear);
        if (k == 1) line.power[50] = 1e6f;
        full.add(line);
    }
    lines = full.lines();
    CHECK(lines.back()->colour == Colour::fuchsia);
    CHECK(lines[0]->colour == Colour::chartreuse);
    CHECK(lines[lines.size() - 2]->colour == Colour::chartreuse);
    CHECK(full.image().at(50, display::kWaterfallRows - 1) != display::rgb(Colour::black));
    CHECK(full.image().at(50, display::kWaterfallRows - 2) == display::rgb(Colour::black));

    full.clear();  // ClearSpectrum: a black panel, no lines
    CHECK_FALSE(full.lines()[0]);
    CHECK(full.image() == display::RgbImage(display::kGraphColumns, display::kWaterfallRows));
}

TEST_CASE("display: spectrum smoothing and scaling (UpdateSpectrum)") {
    display::SpectrumTrace g;
    CHECK(g.trace().empty());
    // 1: every bin 1, smoothed to 0.1.  Max = Min, so the scale is
    // 10000 * 0.1 = 1000, 4 decades above: every point at the bottom.
    g.add(flat(1));
    REQUIRE(g.trace().size() == display::kGraphColumns);
    CHECK(g.trace()[5] == doctest::Approx(1));
    REQUIRE(g.lines());
    CHECK(g.lines()->low == 145);

    // 2: bin 10 jumps to 10^6.  Fast attack: the scale becomes the maximum,
    // 0.1e6 + 0.09, so bin 10 is at the top; the rest, 0.19, are more than
    // 4 decades down and stay at the bottom.
    auto s = flat(1);
    s.power[10] = 1e6f;
    g.add(s);
    CHECK(g.trace()[10] == doctest::Approx(0));
    CHECK(g.trace()[11] == doctest::Approx(1));

    // 3: back to 1.  Slow release: the scale is 0.95 * 100000.09, above the
    // new maximum 90000.18, so bin 10 is just below the top.
    g.add(flat(1, Lines::busy));
    CHECK(g.trace()[10] == doctest::Approx(-0.25 * std::log10(90000.181 / 95000.0855)));
    CHECK(g.lines()->colour == Colour::fuchsia);

    g.clear();  // nothing drawn until the next line
    CHECK(g.trace().empty());
    CHECK_FALSE(g.lines());
    g.add(flat(1));  // the smoothing carried over: bin 10 is still high
    CHECK(g.trace()[10] < 0.1);
}

TEST_CASE("display: 4FSK constellation") {
    core::Constellation c;
    c.modulation = core::Modulation::FSK4;
    const std::int32_t symbols[][4] = {
        {800, 0, 0, 0},      // tone 0, clean: radius 42, Lime, right
        {100, 300, 100, 0},  // tone 1: 42 - 200 / 6.25 = 10, Tomato, down
        {0, 0, 700, 100},    // tone 2: 42 - 100 / 10 = 32, Lime, left
        {0, 0, 0, 800},      // tone 3: 42, Lime, up
        {100, 100, 100, 100},  // a tie goes to tone 3: Max(5, 42 - 60) = 5, Tomato
    };
    for (int rep = 0; rep < 2; ++rep)
        for (const auto& s : symbols) c.toneMags.insert(c.toneMags.end(), std::begin(s), std::end(s));
    const auto image = display::constellationImage(c);
    REQUIRE(image);
    constexpr int m = 43;  // (89 - 2) \ 2
    CHECK(image->at(m, 5) == Colour::deepSkyBlue);
    CHECK(image->at(5, m) == Colour::deepSkyBlue);
    for (const int d : {1, -1, 2, -2}) {
        CHECK(image->at(m + 42, m + d) == Colour::lime);
        CHECK(image->at(m + d, m + 10) == Colour::tomato);
        CHECK(image->at(m - 32, m + d) == Colour::lime);
        CHECK(image->at(m + d, m - 42) == Colour::lime);
        CHECK(image->at(m + d, m - 5) == Colour::tomato);
    }
    CHECK(image->at(m + 42, m) == Colour::deepSkyBlue);  // the bar leaves the axis
    CHECK(image->at(m + 41, m + 1) == Colour::none);

    c.toneMags.resize(36);  // too short: upstream keeps the last plot
    CHECK_FALSE(display::constellationImage(c));
}

TEST_CASE("display: PSK and 16QAM constellation") {
    core::Constellation c;
    c.modulation = core::Modulation::PSK4;
    // Element 0 is the reference and not plotted.  Radius 40 * 100 / 100.
    c.phases = {0, 785, 2356, -2356, -785, 0};
    c.mags = {100, 100, 100, 100, 100, 100};
    const auto image = display::constellationImage(c);
    REQUIRE(image);
    constexpr int m = 44;  // (89 - 1) \ 2
    CHECK(image->at(m, 3) == Colour::tomato);
    CHECK(image->at(72, 72) == Colour::yellow);  // 44 + 40 cos/sin 0.785
    CHECK(image->at(16, 72) == Colour::yellow);
    CHECK(image->at(16, 16) == Colour::yellow);
    CHECK(image->at(72, 16) == Colour::yellow);
    CHECK(image->at(84, m) == Colour::tomato);  // phase 0 lands on the axis: not drawn

    auto bad = c;
    bad.mags[2] = -1;
    CHECK_FALSE(display::constellationImage(bad));
    bad = c;
    bad.phases.resize(1);
    bad.mags.resize(1);
    CHECK_FALSE(display::constellationImage(bad));

    // 16QAM needs both rings: equal magnitudes leave the inner one empty.
    auto qam = c;
    qam.modulation = core::Modulation::QAM16;
    CHECK_FALSE(display::constellationImage(qam));
    qam.mags = {100, 100, 50, 100, 50, 100};
    const auto q = display::constellationImage(qam);
    REQUIRE(q);
    CHECK(q->at(72, 72) == Colour::yellow);
    CHECK(q->at(30, 58) == Colour::yellow);  // 44 + 20 cos/sin 2.356
}

TEST_CASE("display: a click on the waterfall tunes (pnlWaterfall_MouseClick)") {
    using protocol::ProtocolState;
    // One column per 12000 / 2048 Hz, rounded to even.
    CHECK(display::tuneOffsetForClick(207, ProtocolState::disc) == 6);  // CInt(5.859375)
    CHECK(display::tuneOffsetForClick(208, ProtocolState::disc) == 12);
    CHECK(display::tuneOffsetForClick(200, ProtocolState::offline) == -35);
    CHECK(display::tuneOffsetForClick(238, ProtocolState::disc) == 188);  // 187.5 to even
    CHECK(display::tuneOffsetForClick(302, ProtocolState::disc) == 562);  // 562.5 to even
    CHECK_FALSE(display::tuneOffsetForClick(206, ProtocolState::disc));  // no offset
    CHECK(display::columnOffsetHz(302) == 562);
    CHECK(display::columnOffsetHz(0) == -1207);  // -206 * 5.859375 = -1207.03
    CHECK_FALSE(display::tuneOffsetForClick(240, ProtocolState::irs));  // only in DISC/OFFLINE
}

TEST_CASE("display: status labels from the monitor feed (tmrPoll)") {
    display::StatusDisplay d;
    CHECK(d.state() == display::Label{"OFFLINE", Colour::silver});

    d.apply(mon::State{protocol::ProtocolState::irsToIss});
    CHECK(d.state() == display::Label{"IRStoISS", Colour::lightGreen});
    d.apply(mon::State{protocol::ProtocolState::fecSend});
    CHECK(d.state().background == Colour::orange);
    CHECK_FALSE(d.tuneForClick(240));
    d.apply(mon::State{protocol::ProtocolState::disc});
    CHECK(d.state().background == Colour::white);
    CHECK(d.tuneForClick(208) == 12);

    d.apply(mon::Leader{-12.34, 7});
    CHECK(d.offset() == "Offset:  -12.3 Hz @ 7dB");

    using Phase = mon::ReceivedFrame::Phase;
    d.apply(mon::ReceivedFrame{mon::ReceivedFrame::Frame{"DataACK_Q90", Phase::receiving}});
    CHECK(d.receivedFrame() == display::Label{"DataACK_Q90", Colour::khaki});
    CHECK(d.receivedFrameStatus() == "receiving");
    d.apply(mon::ReceivedFrame{mon::ReceivedFrame::Frame{"DataACK_Q90", Phase::decoded}});
    CHECK(d.receivedFrame().background == Colour::lightGreen);
    CHECK(d.receivedFrameStatus() == "decoded");
    d.apply(mon::ReceivedFrame{mon::ReceivedFrame::Frame{"4PSK.500.100.E", Phase::failed}});
    CHECK(d.receivedFrame().background == Colour::lightSalmon);
    CHECK(d.receivedFrameStatus() == "failed");
    d.apply(mon::ReceivedFrame{});
    CHECK(d.receivedFrame() == display::Label{});
    CHECK(d.receivedFrameStatus().empty());

    d.apply(mon::TransmittedFrame{"ConReq500M W1AW>K1ABC"});
    CHECK(d.transmittedFrame() == display::Label{"ConReq500M W1AW>K1ABC", Colour::lightSalmon});
    d.apply(mon::TransmittedFrame{});
    CHECK(d.transmittedFrame().background == Colour::control);

    d.apply(mon::Activity{"Calling K1ABC"});
    CHECK(d.activity() == "Calling K1ABC");
    CHECK(d.activityVisible());
    d.apply(mon::Activity{});
    CHECK_FALSE(d.activityVisible());
    d.apply(mon::Busy{true});
    CHECK(d.activity() == "Channel Busy");
    CHECK(d.activityVisible());
    d.apply(mon::Busy{false});
    CHECK_FALSE(d.activityVisible());

    d.apply(mon::ReceiveLevel{50});
    CHECK(d.receiveLevelBar() == Colour::skyBlue);
    CHECK(d.receiveLevelStatus() == "low");
    d.apply(mon::ReceiveLevel{100});
    CHECK(d.receiveLevelBar() == Colour::lightGreen);
    CHECK(d.receiveLevelStatus() == "good");
    d.apply(mon::ReceiveLevel{171});
    CHECK(d.receiveLevel() == 171);
    CHECK(d.receiveLevelBar() == Colour::lightSalmon);
    CHECK(d.receiveLevelStatus() == "high");

    // A plottable constellation replaces the plot and the label; one
    // upstream rejects before plotting changes neither.
    core::Constellation c;
    c.modulation = core::Modulation::PSK4;
    c.phases = {0, 785};
    c.mags = {100, 100};
    c.quality = 88;
    d.apply(mon::Quality{c});
    CHECK(d.quality() == "4PSK Quality: 88");
    CHECK(d.constellation().at(72, 72) == Colour::yellow);
    c.mags = {100, -1};
    c.quality = 0;
    d.apply(mon::Quality{c});
    CHECK(d.quality() == "4PSK Quality: 88");
    CHECK(d.constellation().at(72, 72) == Colour::yellow);

    // Spectrum lines go to the panel the display mode selects.
    d.apply(flat(0, Lines::busy));
    CHECK(d.waterfall().lines()[0]->colour == Colour::fuchsia);
    d.setGraphMode(display::GraphMode::spectrum);
    CHECK_FALSE(d.waterfall().lines()[0]);  // cleared
    CHECK_FALSE(d.spectrum().lines());
    d.apply(flat(1, Lines::clear));
    CHECK(d.spectrum().lines()->colour == Colour::chartreuse);
    CHECK_FALSE(d.waterfall().lines()[0]);
    d.setGraphMode(display::GraphMode::off);
    d.apply(flat(1, Lines::busy));
    CHECK_FALSE(d.spectrum().lines());
    CHECK_FALSE(d.waterfall().lines()[0]);
}
