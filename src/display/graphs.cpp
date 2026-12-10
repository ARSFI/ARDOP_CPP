// Main.vb's graphics (ARDOP_Win 1.0.2.9): UpdateWaterfall, UpdateSpectrum,
// Update4FSKConstellation and UpdatePhaseConstellation's plots, and
// pnlWaterfall_MouseClick's TUNE offset.  The waterfall and spectrum are
// drawn finer than upstream's (see graphs.hpp and PORTING.md).

#include "ardop/display/graphs.hpp"

#include <algorithm>
#include <array>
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

GraphLines graphLines(const mon::Spectrum& line) noexcept {
    // The busy detector's bin b is display columns 2b - 1 .. 2b + 1.
    return {2.0 * line.tuningLow - 1, 2.0 * line.tuningHigh + 1, tuningLineColour(line.lines)};
}

// ---- UpdateWaterfall --------------------------------------------------------

Rgb waterfallColour(double level) noexcept {
    static constexpr std::array stops{Colour::black,       Colour::navy, Colour::royalBlue, Colour::deepSkyBlue,
                                      Colour::cyan,        Colour::khaki, Colour::orange};
    constexpr int last = static_cast<int>(stops.size()) - 1;
    const double t = std::clamp(level, 0.0, 1.0) * last;
    const int i = std::min(static_cast<int>(t), last - 1);
    const double f = t - i;
    const Rgb a = rgb(stops[static_cast<std::size_t>(i)]), b = rgb(stops[static_cast<std::size_t>(i + 1)]);
    const auto mix = [f](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(x + (y - x) * f));
    };
    return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b)};
}

double Waterfall::level(double powerDb, double floorDb) noexcept {
    // A bin of noise has an exponential power distribution: its median is
    // 8.2 dB above the 10th percentile.  Put that median low in the Navy
    // (0.05), and 45 dB of range above it: a weak ARDOP signal (-5 dB in
    // 3 kHz, ~7 dB above the noise in a bin) shows blue, a strong one Khaki
    // to Orange.
    constexpr double rangeDb = 45;
    constexpr double medianAboveFloorDb = 8.2;
    constexpr double medianLevel = 0.05;
    return (powerDb - floorDb - medianAboveFloorDb) / rangeDb + medianLevel;
}

void Waterfall::add(const mon::Spectrum& line) {
    const int n = std::min(kGraphColumns, static_cast<int>(line.power.size()));
    if (n == 0) return;
    std::vector<double> db(static_cast<std::size_t>(n));
    for (std::size_t i = 0; i < db.size(); ++i)
        db[i] = 10 * std::log10(static_cast<double>(line.power[i]) + 1e-3);  // silence: -30 dB

    // The noise floor: the line's 10th percentile, which even a 2000 Hz
    // signal (83 % of the panel) leaves in the noise.  It follows a drop
    // fast (half per line) and a rise a little slower (a tenth per line,
    // ~0.4 s: a radio's AGC recovering after a strong signal), so a short
    // burst across the whole panel still shows.
    std::vector<double> sorted = db;
    const auto tenth = sorted.begin() + n / 10;
    std::nth_element(sorted.begin(), tenth, sorted.end());
    const double p10 = *tenth;
    if (!floorDb_)
        floorDb_ = p10;
    else if (p10 < *floorDb_)
        *floorDb_ += 0.5 * (p10 - *floorDb_);
    else
        *floorDb_ += 0.1 * (p10 - *floorDb_);

    latest_ = (latest_ + kWaterfallRows - 1) % kWaterfallRows;  // a circular buffer, moving back
    for (int x = 0; x < kGraphColumns; ++x)
        rows_.set(x, latest_, x < n ? waterfallColour(level(db[static_cast<std::size_t>(x)], *floorDb_)) : Rgb{0, 0, 0});
    lines_[static_cast<std::size_t>(latest_)] = graphLines(line);
}

void Waterfall::clear() {
    rows_ = RgbImage(kGraphColumns, kWaterfallRows);
    lines_.assign(kWaterfallRows, std::nullopt);
}

RgbImage Waterfall::image() const {
    // Rows latest_ .. end on top, then 0 .. latest_ - 1.
    RgbImage out(kGraphColumns, kWaterfallRows);
    for (int y = 0; y < kWaterfallRows; ++y) {
        const int source = (latest_ + y) % kWaterfallRows;
        for (int x = 0; x < kGraphColumns; ++x) out.set(x, y, rows_.at(x, source));
    }
    return out;
}

std::vector<std::optional<GraphLines>> Waterfall::lines() const {
    std::vector<std::optional<GraphLines>> out;
    out.reserve(lines_.size());
    for (int y = 0; y < kWaterfallRows; ++y) out.push_back(lines_[static_cast<std::size_t>((latest_ + y) % kWaterfallRows)]);
    return out;
}

// ---- UpdateSpectrum ---------------------------------------------------------

void SpectrumTrace::clear() {
    trace_.clear();
    lines_.reset();
}

void SpectrumTrace::add(const mon::Spectrum& line) {
    const std::size_t n = std::min(mag_.size(), line.power.size());
    if (n == 0) return;
    double magMax = 0.0000000001, magMin = 10000000000.0;
    for (std::size_t i = 0; i < n; ++i) {
        mag_[i] = 0.1 * static_cast<double>(line.power[i]) + 0.9 * mag_[i];
        magMax = std::max(magMax, mag_[i]);
        magMin = std::min(magMin, mag_[i]);
    }
    // Auto scaling with fast attack and slow release.
    if (magMin / magMax < 0.0001)  // more than 10000:1
        maxScale_ = std::max(magMax, maxScale_ * 0.95);
    else
        maxScale_ = std::max(10000 * magMin, magMax);

    trace_.resize(n);
    for (std::size_t i = 0; i < n; ++i)
        trace_[i] = -0.25 * std::log10(std::max(mag_[i], maxScale_ / 10000) / maxScale_);  // 0 .. 1
    lines_ = graphLines(line);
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

int columnOffsetHz(int x) noexcept { return vb::cint((x - kCentreColumn) * mon::Spectrum::kBinHz); }

std::optional<int> tuneOffsetForClick(int x, protocol::ProtocolState state) noexcept {
    if (state != protocol::ProtocolState::disc && state != protocol::ProtocolState::offline) return std::nullopt;
    const int offset = columnOffsetHz(x);
    if (offset == 0) return std::nullopt;
    return offset;
}

}  // namespace ardop::display
