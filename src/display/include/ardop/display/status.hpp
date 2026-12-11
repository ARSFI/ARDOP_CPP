// The main window's status display: what ARDOP_Win 1.0.2.9's tmrPoll does
// with each queTNCStatus record, applied to the monitor feed's events.
#pragma once

#include <string>
#include <string_view>

#include "ardop/display/canvas.hpp"
#include "ardop/display/graphs.hpp"
#include "ardop/protocol/monitor.hpp"

namespace ardop::display {

/// A label's text and background colour.
struct Label {
    std::string text;
    Colour background = Colour::control;
    bool operator==(const Label&) const = default;
};

/// What the waterfall panel shows (MCB.DisplayWaterfall / DisplaySpectrum;
/// with neither, upstream writes "Graphics Disabled").
enum class GraphMode : std::uint8_t { waterfall, spectrum, off };

/// lblState's background for a protocol state (SetARDOPProtocolState).
[[nodiscard]] Colour stateColour(protocol::ProtocolState state) noexcept;
/// prgReceiveLevel's bar colour: SkyBlue below 64, LightSalmon above 170,
/// else LightGreen.
[[nodiscard]] Colour receiveLevelColour(int level) noexcept;

class StatusDisplay {
public:
    explicit StatusDisplay(GraphMode mode = GraphMode::waterfall) : mode_(mode) {}

    /// Applies one monitor event, as the status poll applies a record.
    void apply(const protocol::monitor::Event& event);

    /// The display menu: switching clears the panel (ClearSpectrum).
    void setGraphMode(GraphMode mode);
    [[nodiscard]] GraphMode graphMode() const noexcept { return mode_; }

    [[nodiscard]] const Label& state() const noexcept { return state_; }                  // lblState
    [[nodiscard]] protocol::ProtocolState protocolState() const noexcept { return protocolState_; }
    [[nodiscard]] const std::string& offset() const noexcept { return offset_; }          // lblOffset
    [[nodiscard]] const Label& receivedFrame() const noexcept { return received_; }       // lblRcvFrame
    [[nodiscard]] const Label& transmittedFrame() const noexcept { return transmitted_; }  // lblXmtFrame
    [[nodiscard]] const std::string& quality() const noexcept { return quality_; }        // lblQuality
    [[nodiscard]] const Canvas& constellation() const noexcept { return constellation_; }
    [[nodiscard]] int receiveLevel() const noexcept { return level_; }  // prgReceiveLevel, 0-181
    [[nodiscard]] Colour receiveLevelBar() const noexcept { return receiveLevelColour(level_); }

    // What the colours say, in words, for screen readers (the colour is
    // never the only signal):
    /// lblRcvFrame's Khaki / LightGreen / LightSalmon: "receiving",
    /// "decoded", "failed"; empty when the label is blank.
    [[nodiscard]] std::string_view receivedFrameStatus() const noexcept;
    /// prgReceiveLevel's SkyBlue / LightGreen / LightSalmon: "low", "good",
    /// "high" (too loud).
    [[nodiscard]] std::string_view receiveLevelStatus() const noexcept;
    /// The status-bar item (mnuBusy / ChannelBusyToolStripMenuItem).
    [[nodiscard]] const std::string& activity() const noexcept { return activity_; }
    [[nodiscard]] bool activityVisible() const noexcept { return activityVisible_; }
    /// The waterfall and spectrum panels (what the mode selects is drawn;
    /// in `off` neither is updated and the GUI shows "Graphics Disabled").
    [[nodiscard]] const Waterfall& waterfall() const noexcept { return waterfall_; }
    [[nodiscard]] const SpectrumTrace& spectrum() const noexcept { return spectrum_; }
    /// The TUNE offset for a click on the panel at column x (see
    /// tuneOffsetForClick).
    [[nodiscard]] std::optional<int> tuneForClick(int x) const noexcept {
        return tuneOffsetForClick(x, protocolState_);
    }

private:
    GraphMode mode_;
    protocol::ProtocolState protocolState_ = protocol::ProtocolState::offline;
    Label state_{"OFFLINE", Colour::silver};
    std::string offset_;
    Label received_, transmitted_;
    std::string quality_;
    Canvas constellation_{kConstellationSize, kConstellationSize};
    int level_ = 0;
    std::string activity_;
    bool activityVisible_ = false;
    Waterfall waterfall_;
    SpectrumTrace spectrum_;
};

}  // namespace ardop::display
