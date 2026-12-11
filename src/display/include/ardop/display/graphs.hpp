// The main window's graphics (ARDOP_Win 1.0.2.9 Main.vb): UpdateWaterfall,
// UpdateSpectrum, Update4FSKConstellation and UpdatePhaseConstellation's
// plots, drawn from the monitor feed: the constellation into a Canvas, the
// waterfall into an RgbImage and the spectrum as a trace, which the GUI
// scales to its panel.
#pragma once

#include <array>
#include <optional>
#include <vector>

#include "ardop/core/demodulator.hpp"
#include "ardop/display/canvas.hpp"
#include "ardop/protocol/monitor.hpp"
#include "ardop/protocol/protocol_state.hpp"

namespace ardop::display {

/// The waterfall and spectrum panel: one column per monitor::Spectrum bin
/// (5.859 Hz, 293-2707 Hz), 1500 Hz in the middle column.  ARDOP_Win's
/// panel is 62 rows of 206 columns of 11.719 Hz, drawn two screen pixels
/// each; the port draws a finer image, scaled smoothly to the panel's size
/// (see PORTING.md).
inline constexpr int kGraphColumns = protocol::monitor::Spectrum::kBins;
inline constexpr int kCentreColumn = protocol::monitor::Spectrum::kCentreBin;
/// The waterfall's history: 124 lines of 512 samples, 5.3 s, as long as
/// ARDOP_Win's 62 lines of 1024.
inline constexpr int kWaterfallRows = 124;
/// The constellation bitmap.
inline constexpr int kConstellationSize = 89;

/// The tuning lines' colour: Chartreuse, Fuchsia or Goldenrod.
[[nodiscard]] Colour tuningLineColour(protocol::monitor::Spectrum::TuningLines lines) noexcept;

/// Where a line's tuning lines are drawn, in panel columns (fractional, a
/// column's centre at its index): upstream's two-column lines low - 1, low
/// and high, high + 1, at their middle.  The centre line (Tomato) is always
/// at kCentreColumn.
struct GraphLines {
    double low = 0, high = 0;
    Colour colour = Colour::chartreuse;
    bool operator==(const GraphLines&) const = default;
};
[[nodiscard]] GraphLines graphLines(const protocol::monitor::Spectrum& line) noexcept;

/// The waterfall's colour for a level from 0 (weakest) to 1 (strongest):
/// upstream's seven colours (Black, Navy, RoyalBlue, DeepSkyBlue, Cyan,
/// Khaki, Orange) as a continuous gradient instead of seven bands.
[[nodiscard]] Rgb waterfallColour(double level) noexcept;

/// The waterfall: a circular buffer of coloured lines, shown newest at the
/// top.  Each line is levelled against a tracked noise floor (the port's;
/// upstream scales by the line's average power): noise is near black, a
/// signal 30 dB above it near Orange.
class Waterfall {
public:
    Waterfall() { clear(); }

    void add(const protocol::monitor::Spectrum& line);
    /// ClearSpectrum: a black panel.  The noise floor carries over.
    void clear();
    /// kGraphColumns x kWaterfallRows, the latest line at the top.
    [[nodiscard]] RgbImage image() const;
    /// Each row's tuning lines, the latest first; none for a cleared row.
    [[nodiscard]] std::vector<std::optional<GraphLines>> lines() const;

    /// The level (0-1, before clamping) of a bin's power, given the noise
    /// floor (the line's 10th percentile, in dB, as tracked).
    [[nodiscard]] static double level(double powerDb, double floorDb) noexcept;

private:
    RgbImage rows_;
    std::vector<std::optional<GraphLines>> lines_;
    int latest_ = 0;  // the row last written (drawn at the top)
    std::optional<double> floorDb_;
};

/// The spectrum display: UpdateSpectrum's smoothed, auto-scaled (fast
/// attack, slow release, 4 decades) trace, as a line across the panel
/// rather than upstream's points.  The smoothing and release are per line,
/// so with twice upstream's line rate they are set for the same time
/// constants (0.1 new / 0.9 old, release 0.95).
class SpectrumTrace {
public:
    void add(const protocol::monitor::Spectrum& line);
    /// ClearSpectrum: nothing drawn until the next line.  The smoothing
    /// and scale carry over (they are Statics upstream).
    void clear();
    /// Per column, 0 at the top (the scale) to 1 at the bottom (4 decades
    /// down); empty when cleared.
    [[nodiscard]] const std::vector<double>& trace() const noexcept { return trace_; }
    [[nodiscard]] const std::optional<GraphLines>& lines() const noexcept { return lines_; }

private:
    std::vector<double> mag_ = std::vector<double>(kGraphColumns);  // dblMag
    double maxScale_ = 0;                                            // dblMaxScale
    std::vector<double> trace_;
    std::optional<GraphLines> lines_;
};

/// The constellation bitmap for a frame's symbols: 4FSK as bars on the
/// four axes (Tomato/Gold/Lime by how clean), PSK and 16QAM as points;
/// unset (black) elsewhere.  Nothing where upstream returns before making
/// the bitmap, which leaves the last plot showing.
[[nodiscard]] std::optional<Canvas> constellationImage(const core::Constellation& constellation);

/// The offset from 1500 Hz (Hz, rounded to even) of panel column x: one
/// display FFT bin, 12000 / 2048 Hz, per column (upstream's are 12000 / 1024).
[[nodiscard]] int columnOffsetHz(int x) noexcept;

/// pnlWaterfall_MouseClick: the TUNE offset (Hz) for a click at column x,
/// in DISC or OFFLINE only, and not for the centre (0).  Upstream sends the
/// host `TUNE <offset>` (or retunes the radio under rig control).
[[nodiscard]] std::optional<int> tuneOffsetForClick(int x, protocol::ProtocolState state) noexcept;

}  // namespace ardop::display
