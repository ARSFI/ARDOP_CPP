// The GUI's graphics and status display (src/display), against values
// worked by hand from Main.vb's formulas (ARDOP_Win 1.0.2.9).

#include <doctest/doctest.h>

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

mon::Spectrum flat(double power, Lines lines = Lines::clear) {
    mon::Spectrum s;
    s.power.fill(power);
    s.tuningLow = kLow;
    s.tuningHigh = kHigh;
    s.lines = lines;
    return s;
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

TEST_CASE("display: waterfall row colours (UpdateWaterfall)") {
    // The bins sum to 50000, so the AGC term is 0.25 + 2.5 / Log10(50000 / 5000)
    // = 2.75 and y1 = 2.75 * Log10(0.01 + p): Orange above p = 231, Khaki
    // above 152, Cyan above 100, DeepSkyBlue above 65.8, RoyalBlue above
    // 43.3, Navy above 28.5.
    mon::Spectrum s = flat(0);
    const double powers[] = {400, 200, 120, 80, 50, 35, 10};
    double sum = 0;
    for (std::size_t i = 0; i < std::size(powers); ++i) sum += s.power[i] = powers[i];
    s.power[200] = 50000 - sum;
    const auto row = display::waterfallRow(s);
    CHECK(row[0] == Colour::orange);
    CHECK(row[1] == Colour::khaki);
    CHECK(row[2] == Colour::cyan);
    CHECK(row[3] == Colour::deepSkyBlue);
    CHECK(row[4] == Colour::royalBlue);
    CHECK(row[5] == Colour::navy);
    CHECK(row[6] == Colour::black);
    CHECK(row[7] == Colour::black);  // power 0
    CHECK(row[200] == Colour::orange);
    CHECK(row[103] == Colour::tomato);  // 1500 Hz
    for (const int c : {kLow - 1, kLow, kHigh, kHigh + 1}) CHECK(row[static_cast<std::size_t>(c)] == Colour::chartreuse);
    CHECK(row[kLow + 1] == Colour::black);

    CHECK(display::waterfallRow(flat(0, Lines::busy))[kLow] == Colour::fuchsia);
    CHECK(display::waterfallRow(flat(0, Lines::detectionOff))[kHigh + 1] == Colour::goldenrod);
}

TEST_CASE("display: the waterfall scrolls newest first and wraps") {
    display::Waterfall w;
    CHECK(w.image().at(kLow, 0) == Colour::none);
    w.add(flat(0, Lines::clear));
    w.add(flat(0, Lines::busy));
    w.add(flat(0, Lines::detectionOff));
    auto image = w.image();
    CHECK(image.at(kLow, 0) == Colour::goldenrod);  // the latest at the top
    CHECK(image.at(kLow, 1) == Colour::fuchsia);
    CHECK(image.at(kLow, 2) == Colour::chartreuse);
    CHECK(image.at(kLow, 3) == Colour::none);
    CHECK(image.at(220, 0) == Colour::none);  // past bin 231: never drawn

    // 63 lines in all: the first has scrolled off, the second is at the bottom.
    display::Waterfall full;
    for (int k = 0; k < 63; ++k) full.add(flat(0, k == 1 ? Lines::busy : Lines::clear));
    image = full.image();
    CHECK(image.at(kLow, display::kGraphHeight - 1) == Colour::fuchsia);
    CHECK(image.at(kLow, 0) == Colour::chartreuse);
    CHECK(image.at(kLow, display::kGraphHeight - 2) == Colour::chartreuse);

    full.clear();  // ClearSpectrum: a new bitmap
    CHECK(full.image().at(kLow, 0) == Colour::none);
}

TEST_CASE("display: nothing is drawn beyond the shown columns (pnlWaterfall shows 0-205)") {
    display::Waterfall w;
    display::SpectrumGraph s;
    for (int k = 0; k < display::kGraphHeight + 1; ++k) {
        w.add(flat(k * 10, k % 2 ? Lines::busy : Lines::clear));
        s.add(flat(k * 10, Lines::clear));
    }
    for (const auto& image : {w.image(), s.image()}) {
        for (int y = 0; y < display::kGraphHeight; ++y) {
            for (int x = display::kGraphVisibleWidth; x < display::kGraphWidth; ++x) {
                const auto c = image.at(x, y);  // never drawn, or the spectrum panel's black
                CHECK_MESSAGE((c == Colour::none || c == Colour::black), "column " << x << " row " << y);
            }
        }
    }
    CHECK(w.image().at(display::kGraphVisibleWidth - 1, 0) != Colour::none);  // the last bin is shown
}

TEST_CASE("display: spectrum smoothing, scaling and points (UpdateSpectrum)") {
    display::SpectrumGraph g;
    // 1: every bin 1, smoothed to 0.2.  Max = Min, so the scale is
    // 10000 * 0.2 = 2000 and every point is at y = CInt(-0.25 * 61 * -4) = 61.
    g.add(flat(1));
    const auto& p = g.image();
    CHECK(p.at(103, 10) == Colour::tomato);
    CHECK(p.at(kLow, 10) == Colour::chartreuse);
    CHECK(p.at(kLow - 1, 10) == Colour::chartreuse);
    CHECK(p.at(kHigh + 1, 10) == Colour::chartreuse);
    CHECK(p.at(5, 61) == Colour::yellow);
    CHECK(p.at(0, 61) == Colour::yellow);  // column 0 was blacked as an old line, then plotted
    CHECK(p.at(5, 0) == Colour::black);    // the erased prior point
    CHECK(p.at(5, 30) == Colour::black);
    CHECK(p.at(kLow, 61) == Colour::chartreuse);  // no point on a line

    // 2: bin 10 jumps to 10^6.  Fast attack: the scale becomes the maximum,
    // 0.2e6 + 0.16, so bin 10 plots at the top with gold below it.
    auto s = flat(1);
    s.power[10] = 1e6;
    g.add(s);
    CHECK(g.image().at(10, 0) == Colour::yellow);
    CHECK(g.image().at(10, 1) == Colour::gold);
    CHECK(g.image().at(10, 61) == Colour::black);  // its last point erased
    CHECK(g.image().at(11, 61) == Colour::yellow);  // others stay on the floor

    // 3: back to 1.  Slow release: the scale is 0.9 * 200000.16, above the new
    // maximum 160000.328, so bin 10 plots at CInt(-15.25 * Log10(0.8889)) = 1.
    g.add(flat(1));
    CHECK(g.image().at(10, 0) == Colour::black);
    CHECK(g.image().at(10, 1) == Colour::yellow);
    CHECK(g.image().at(10, 2) == Colour::gold);

    // The lines are redrawn when the busy colour changes.
    g.add(flat(1, Lines::busy));
    CHECK(g.image().at(kLow, 20) == Colour::fuchsia);
    CHECK(g.image().at(103, 20) == Colour::tomato);

    g.clear();
    CHECK(g.image().at(103, 20) == Colour::black);
    g.add(flat(1, Lines::busy));  // the saved lines were reset: drawn again
    CHECK(g.image().at(kLow, 20) == Colour::fuchsia);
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
    CHECK(display::tuneOffsetForClick(104, ProtocolState::disc) == 12);  // CInt(11.71875)
    CHECK(display::tuneOffsetForClick(100, ProtocolState::offline) == -35);
    CHECK(display::tuneOffsetForClick(119, ProtocolState::disc) == 188);  // 187.5 to even
    CHECK(display::tuneOffsetForClick(151, ProtocolState::disc) == 562);  // 562.5 to even
    CHECK_FALSE(display::tuneOffsetForClick(103, ProtocolState::disc));  // no offset
    CHECK(display::columnOffsetHz(151) == 562);
    CHECK(display::columnOffsetHz(0) == -1207);  // -103 * 11.71875 = -1207.03
    CHECK_FALSE(display::tuneOffsetForClick(120, ProtocolState::irs));  // only in DISC/OFFLINE
}

TEST_CASE("display: status labels from the monitor feed (tmrPoll)") {
    display::StatusDisplay d;
    CHECK(d.state() == display::Label{"OFFLINE", Colour::silver});

    d.apply(mon::State{protocol::ProtocolState::irsToIss});
    CHECK(d.state() == display::Label{"IRStoISS", Colour::lightGreen});
    d.apply(mon::State{protocol::ProtocolState::fecSend});
    CHECK(d.state().background == Colour::orange);
    CHECK_FALSE(d.tuneForClick(120));
    d.apply(mon::State{protocol::ProtocolState::disc});
    CHECK(d.state().background == Colour::white);
    CHECK(d.tuneForClick(104) == 12);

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
    CHECK(d.graph().at(kLow, 0) == Colour::fuchsia);
    d.setGraphMode(display::GraphMode::spectrum);
    CHECK(d.graph().at(kLow, 0) == Colour::black);
    d.apply(flat(1, Lines::clear));
    CHECK(d.graph().at(kLow, 0) == Colour::chartreuse);
    d.setGraphMode(display::GraphMode::off);
    d.apply(flat(1, Lines::busy));
    CHECK(d.graph().at(kLow, 0) == Colour::black);
}
