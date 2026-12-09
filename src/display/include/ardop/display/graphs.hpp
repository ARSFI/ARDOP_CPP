// The main window's graphics (ARDOP_Win 1.0.2.9 Main.vb): UpdateWaterfall,
// UpdateSpectrum, Update4FSKConstellation and UpdatePhaseConstellation's
// plots, drawn from the monitor feed into Canvases.
#pragma once

#include <array>
#include <optional>

#include "ardop/core/demodulator.hpp"
#include "ardop/display/canvas.hpp"
#include "ardop/protocol/monitor.hpp"
#include "ardop/protocol/protocol_state.hpp"

namespace ardop::display {

/// pnlWaterfall's bitmap: intBMPSpectrumWidth × intBMPSpectrumHeight.  Only
/// columns 0-206 (FFT bins 25-231) are drawn; column 103 is 1500 Hz.
inline constexpr int kGraphWidth = 256;
inline constexpr int kGraphHeight = 62;
inline constexpr int kCentreColumn = 103;
/// The columns a window shows.  pnlWaterfall is 210 pixels wide with a 3D
/// border, so ARDOP_Win shows columns 0-205 of the 256 and never the black
/// ones beyond; this shows every drawn column, 0-206, with 1500 Hz in the
/// middle.
inline constexpr int kGraphVisibleWidth = core::BusySpectrum::kBins;
static_assert(kGraphVisibleWidth == 2 * kCentreColumn + 1);
/// The constellation bitmap.
inline constexpr int kConstellationSize = 89;

/// The tuning lines' colour: Chartreuse, Fuchsia or Goldenrod.
[[nodiscard]] Colour tuningLineColour(protocol::monitor::Spectrum::TuningLines lines) noexcept;

/// One waterfall row as UpdateWaterfall colours it: the AGC'd log power of
/// each bin (Orange strongest to Black weakest), Tomato at 1500 Hz, and the
/// tuning lines (two columns each side) in their colour.
[[nodiscard]] std::array<Colour, core::BusySpectrum::kBins> waterfallRow(
    const protocol::monitor::Spectrum& line);

/// The waterfall: a circular buffer of rows (bmpSpectrum), shown newest at
/// the top.
class Waterfall {
public:
    Waterfall() { clear(); }

    /// UpdateWaterfall: writes the row and moves back one.
    void add(const protocol::monitor::Spectrum& line);
    /// ClearSpectrum: a new (unset) bitmap; the row pointer stays.
    void clear();
    /// The panel as drawn: the latest row at the top, then older ones.
    [[nodiscard]] Canvas image() const;

private:
    Canvas rows_;
    int row_ = 0;     // intWaterfallRow: where the next row goes
    int latest_ = 0;  // the row last written (drawn at the top)
};

/// The spectrum display: UpdateSpectrum's smoothed (0.2 new, 0.8 old),
/// auto-scaled (fast attack, slow release) trace of yellow points over
/// gold, drawn onto the panel without clearing it.  Each update erases the
/// last point of each column and draws the new one; the centre and tuning
/// lines are redrawn when they move.
class SpectrumGraph {
public:
    SpectrumGraph() { clear(); }

    void add(const protocol::monitor::Spectrum& line);
    /// ClearSpectrum with the menu's intSavedTuneLine reset: a black panel,
    /// lines redrawn on the next update.  The smoothing, scale and last
    /// points carry over (they are Statics upstream).
    void clear();
    [[nodiscard]] const Canvas& image() const noexcept { return panel_; }

private:
    Canvas panel_;
    std::array<double, core::BusySpectrum::kBins> mag_{};  // dblMag
    std::array<int, 257> priorY_{};                                         // intPriorY
    double maxScale_ = 0;                                                   // dblMaxScale
    int savedLow_ = 0, savedHigh_ = 0;                                      // intSavedTuneLine*
    Colour lastLines_ = Colour::none;  // redraw the lines when their colour changes (see PORTING.md)
};

/// The constellation bitmap for a frame's symbols: 4FSK as bars on the
/// four axes (Tomato/Gold/Lime by how clean), PSK and 16QAM as points;
/// unset (black) elsewhere.  Nothing where upstream returns before making
/// the bitmap, which leaves the last plot showing.
[[nodiscard]] std::optional<Canvas> constellationImage(const core::Constellation& constellation);

/// The offset from 1500 Hz (Hz, rounded to even) of panel column x: one FFT
/// bin, 12000 / 1024 Hz, per column.
[[nodiscard]] int columnOffsetHz(int x) noexcept;

/// pnlWaterfall_MouseClick: the TUNE offset (Hz) for a click at column x,
/// in DISC or OFFLINE only, and not for the centre (0).  Upstream sends the
/// host `TUNE <offset>` (or retunes the radio under rig control).
[[nodiscard]] std::optional<int> tuneOffsetForClick(int x, protocol::ProtocolState state) noexcept;

}  // namespace ardop::display
