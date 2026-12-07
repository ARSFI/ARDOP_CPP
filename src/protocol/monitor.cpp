// The monitor feed's formatting and receive level (Main.vb, 1.0.2.9).

#include "ardop/protocol/monitor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ardop/core/vb.hpp"

namespace ardop::protocol::monitor {

std::string offsetText(double offsetHz, int snDb) {
    // Format(x, "#0.0") rounds half away from zero, and .NET Framework
    // prints no minus sign on a value that rounds to zero.
    double tenths = std::round(offsetHz * 10.0);
    if (tenths == 0) tenths = 0;  // drops -0
    char value[32];
    std::snprintf(value, sizeof value, "%.1f", tenths / 10.0);
    std::string padded(value);
    if (padded.size() < 7) padded.insert(0, 7 - padded.size(), ' ');
    return "Offset:" + padded + " Hz @ " + std::to_string(snDb) + "dB";
}

std::string qualityText(const core::Constellation& constellation) {
    const char* mod = "4FSK";
    switch (constellation.modulation) {
        case core::Modulation::FSK4: mod = "4FSK"; break;
        case core::Modulation::PSK4: mod = "4PSK"; break;
        case core::Modulation::PSK8: mod = "8PSK"; break;
        case core::Modulation::QAM16: mod = "16QAM"; break;
    }
    return std::string(mod) + " Quality: " + std::to_string(constellation.quality);
}

std::optional<int> LevelMeter::block(std::span<const std::int16_t> samples, bool playing) {
    for (const std::int16_t s : samples) peak_ = std::max(peak_, std::abs(static_cast<int>(s)));
    if (playing) return std::nullopt;  // upstream leaves before the level update
    if (blocks_ >= 4) {
        const int level = std::min(vb::cint(std::sqrt(static_cast<double>(peak_))), 181);
        blocks_ = 0;
        peak_ = vb::cint(peak_ * 0.9);
        return level;
    }
    ++blocks_;
    return std::nullopt;
}

}  // namespace ardop::protocol::monitor
