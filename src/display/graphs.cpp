// Main.vb's graphics (ARDOP_Win 1.0.2.9): UpdateWaterfall, UpdateSpectrum,
// Update4FSKConstellation and UpdatePhaseConstellation's plots, and
// pnlWaterfall_MouseClick's TUNE offset.

#include "ardop/display/graphs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

#include "ardop/core/vb.hpp"

namespace ardop::display {

namespace mon = protocol::monitor;

Colour tuningLineColour(mon::Spectrum::TuningLines lines) noexcept {
    switch (lines) {
        case mon::Spectrum::TuningLines::clear: return Colour::chartreuse;
        case mon::Spectrum::TuningLines::busy: return Colour::fuchsia;
        case mon::Spectrum::TuningLines::detectionOff: return Colour::goldenrod;
    }
    return Colour::chartreuse;
}

// ---- UpdateWaterfall --------------------------------------------------------

std::array<Colour, core::BusySpectrum::kBins> waterfallRow(const mon::Spectrum& line) {
    double sum = 0;  // dblMagAvg: the sum, despite the name
    for (const double p : line.power) sum += p;
    const double average = std::log10(sum / 5000);
    const Colour lines = tuningLineColour(line.lines);
    std::array<Colour, core::BusySpectrum::kBins> row{};
    for (int i = 0; i < core::BusySpectrum::kBins; ++i) {
        // Some AGC over the waterfall for the average input level.
        const double y1 = (0.25 + 2.5 / average) * std::log10(0.01 + line.power[static_cast<std::size_t>(i)]);
        Colour c = Colour::black;  // weakest
        if (y1 > 6.5)
            c = Colour::orange;  // strongest
        else if (y1 > 6)
            c = Colour::khaki;
        else if (y1 > 5.5)
            c = Colour::cyan;
        else if (y1 > 5)
            c = Colour::deepSkyBlue;
        else if (y1 > 4.5)
            c = Colour::royalBlue;
        else if (y1 > 4)
            c = Colour::navy;
        if (i == kCentreColumn)
            c = Colour::tomato;  // 1500 Hz
        else if (i == line.tuningLow || i == line.tuningLow - 1 || i == line.tuningHigh || i == line.tuningHigh + 1)
            c = lines;
        row[static_cast<std::size_t>(i)] = c;
    }
    return row;
}

void Waterfall::add(const mon::Spectrum& line) {
    const auto row = waterfallRow(line);
    for (int i = 0; i < core::BusySpectrum::kBins; ++i) rows_.set(i, row_, row[static_cast<std::size_t>(i)]);
    latest_ = row_;
    if (--row_ < 0) row_ = kGraphHeight - 1;  // a circular buffer
}

void Waterfall::clear() { rows_ = Canvas(kGraphWidth, kGraphHeight); }

Canvas Waterfall::image() const {
    // Rows latest_ .. end on top, then 0 .. latest_ - 1.
    Canvas out(kGraphWidth, kGraphHeight);
    for (int y = 0; y < kGraphHeight; ++y) {
        const int source = (latest_ + y) % kGraphHeight;
        for (int x = 0; x < kGraphWidth; ++x) out.set(x, y, rows_.at(x, source));
    }
    return out;
}

// ---- UpdateSpectrum ---------------------------------------------------------

void SpectrumGraph::clear() {
    panel_ = Canvas(kGraphWidth, kGraphHeight);
    panel_.fill(Colour::black);  // graFrequency.Clear(Color.Black)
    savedLow_ = savedHigh_ = 0;
    lastLines_ = Colour::none;
}

void SpectrumGraph::add(const mon::Spectrum& line) {
    constexpr int h = kGraphHeight;
    double magMax = 0.0000000001, magMin = 10000000000.0;
    for (std::size_t i = 0; i < mag_.size(); ++i) {
        mag_[i] = 0.2 * line.power[i] + 0.8 * mag_[i];
        magMax = std::max(magMax, mag_[i]);
        magMin = std::min(magMin, mag_[i]);
    }
    // Auto scaling with fast attack and slow release.
    if (magMin / magMax < 0.0001)  // more than 10000:1
        maxScale_ = std::max(magMax, maxScale_ * 0.9);
    else
        maxScale_ = std::max(10000 * magMin, magMax);

    // Each update is drawn on a new (unset) bitmap over the panel.
    Canvas overlay(kGraphWidth, kGraphHeight);
    const int low = line.tuningLow, high = line.tuningHigh;
    const Colour lines = tuningLineColour(line.lines);
    if (low != savedLow_ || lines != lastLines_) {
        // Upstream tests this inside the column loop; it can only fire on the
        // first column, before any point is drawn, and redrawing is idempotent.
        for (int j = 0; j < h; ++j) {
            overlay.set(kCentreColumn, j, Colour::tomato);
            overlay.set(savedLow_, j, Colour::black);
            overlay.set(savedHigh_, j, Colour::black);
            overlay.set(std::max(0, savedLow_ - 1), j, Colour::black);
            overlay.set(savedHigh_ + 1, j, Colour::black);
            overlay.set(low, j, lines);
            overlay.set(high, j, lines);
            overlay.set(low - 1, j, lines);
            overlay.set(high + 1, j, lines);
        }
        savedHigh_ = high;
        savedLow_ = low;
    }
    for (int i = 0; i < core::BusySpectrum::kBins; ++i) {
        const double m = mag_[static_cast<std::size_t>(i)];
        const int y1 = vb::cint(-0.25 * (h - 1) * std::log10(std::max(m, maxScale_ / 10000) / maxScale_));  // 0 .. h - 1
        if (i == kCentreColumn || i == high || i == low || i == high + 1 || i == low - 1) continue;
        auto& prior = priorY_[static_cast<std::size_t>(i)];
        overlay.set(i, prior, Colour::black);  // erase the last point
        if (prior < h - 2) overlay.set(i, prior + 1, Colour::black);
        prior = y1;
        overlay.set(i, y1, Colour::yellow);
        if (y1 < h - 2) overlay.set(i, y1 + 1, Colour::gold);
    }
    panel_.drawOver(overlay);
    lastLines_ = lines;
}

// ---- Update4FSKConstellation / UpdatePhaseConstellation ---------------------

namespace {

std::optional<Canvas> fsk4Plot(std::span<const std::int32_t> mags) {
    if (mags.size() < 40 || mags.size() % 4 != 0) return std::nullopt;  // upstream keeps the last plot
    Canvas c(kConstellationSize, kConstellationSize);
    const int centre = (kConstellationSize - 2) / 2;
    for (int x = 0; x < kConstellationSize; ++x)
        for (int y = 0; y < kConstellationSize; ++y)
            if (y == centre || x == centre) c.set(x, y, Colour::deepSkyBlue);
    for (std::size_t i = 0; i < mags.size(); i += 4) {
        const std::int64_t m0 = mags[i], m1 = mags[i + 1], m2 = mags[i + 2], m3 = mags[i + 3];
        const double scale = static_cast<double>(m0 + m1 + m2 + m3) / 80.0;
        if (!(scale > 0)) continue;
        const auto radius = [&](std::int64_t others) {
            return vb::cint(std::max(5.0, 42 - static_cast<double>(others) / scale));
        };
        const auto colour = [](int r) { return r < 15 ? Colour::tomato : r < 30 ? Colour::gold : Colour::lime; };
        // A bar of four pixels across the axis of the strongest tone, nearer
        // the end the cleaner the symbol.
        if (m0 > m1 && m0 > m2 && m0 > m3) {
            const int r = radius(m1 + m2 + m3);
            for (const int d : {1, -1, 2, -2}) c.set(centre + r, centre + d, colour(r));
        } else if (m1 > m0 && m1 > m2 && m1 > m3) {
            const int r = radius(m0 + m2 + m3);
            for (const int d : {1, -1, 2, -2}) c.set(centre + d, centre + r, colour(r));
        } else if (m2 > m0 && m2 > m1 && m2 > m3) {
            const int r = radius(m1 + m0 + m3);
            for (const int d : {1, -1, 2, -2}) c.set(centre - r, centre + d, colour(r));
        } else {
            const int r = radius(m1 + m2 + m0);
            for (const int d : {1, -1, 2, -2}) c.set(centre + d, centre - r, colour(r));
        }
    }
    return c;
}

std::optional<Canvas> phasePlot(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags, bool qam) {
    // The early returns before the bitmap is made: upstream keeps the last plot.
    if (phases.size() <= 1 || phases.size() != mags.size()) return std::nullopt;
    double magMax = 0;
    for (std::size_t j = 1; j < mags.size(); ++j) {
        if (mags[j] < 0) return std::nullopt;
        magMax = std::max(magMax, static_cast<double>(mags[j]));
    }
    if (magMax <= 0) return std::nullopt;
    if (qam) {
        double inner = 0, outer = 0;
        int innerCount = 0, outerCount = 0;
        for (std::size_t k = 1; k < mags.size(); ++k) {
            if (mags[k] < 0.75 * magMax) {
                inner += mags[k];
                ++innerCount;
            } else {
                outer += mags[k];
                ++outerCount;
            }
        }
        if (innerCount == 0 || outerCount == 0) return std::nullopt;
        if (inner / innerCount <= 0 || outer / outerCount <= 0) return std::nullopt;
    }
    Canvas c(kConstellationSize, kConstellationSize);
    const int centre = (kConstellationSize - 1) / 2;
    for (int x = 0; x < kConstellationSize; ++x)
        for (int y = 0; y < kConstellationSize; ++y)
            if (y == centre || x == centre) c.set(x, y, Colour::tomato);
    for (std::size_t i = 1; i < phases.size(); ++i) {  // element 0 is the reference
        const double r = 40 * mags[i] / magMax;
        const double angle = phases[i] / 1000.0;
        const int x = vb::cint(centre + r * std::cos(angle));
        const int y = vb::cint(centre + r * std::sin(angle));
        if (x != centre && y != centre) c.set(x, y, Colour::yellow);  // not on the axes
    }
    return c;
}

}  // namespace

std::optional<Canvas> constellationImage(const core::Constellation& constellation) {
    switch (constellation.modulation) {
        case core::Modulation::FSK4: return fsk4Plot(constellation.toneMags);
        case core::Modulation::PSK4:
        case core::Modulation::PSK8: return phasePlot(constellation.phases, constellation.mags, false);
        case core::Modulation::QAM16: return phasePlot(constellation.phases, constellation.mags, true);
    }
    return std::nullopt;
}

// ---- pnlWaterfall_MouseClick -------------------------------------------------

int columnOffsetHz(int x) noexcept { return vb::cint((x - kCentreColumn) * 11.71875); }

std::optional<int> tuneOffsetForClick(int x, protocol::ProtocolState state) noexcept {
    if (state != protocol::ProtocolState::disc && state != protocol::ProtocolState::offline) return std::nullopt;
    const int offset = columnOffsetHz(x);
    if (offset == 0) return std::nullopt;
    return offset;
}

}  // namespace ardop::display
