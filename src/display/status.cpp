// Main.vb's status poll (ARDOP_Win 1.0.2.9 tmrPoll / MainPoll): each
// queTNCStatus record applied to its control.

#include "ardop/display/status.hpp"

#include <type_traits>
#include <variant>

namespace ardop::display {

namespace mon = protocol::monitor;
using protocol::ProtocolState;

Colour stateColour(ProtocolState state) noexcept {
    switch (state) {
        case ProtocolState::disc: return Colour::white;
        case ProtocolState::fecRcv: return Colour::powderBlue;
        case ProtocolState::fecSend: return Colour::orange;
        case ProtocolState::irs:
        case ProtocolState::irsToIss: return Colour::lightGreen;
        case ProtocolState::iss:
        case ProtocolState::idle: return Colour::lightSalmon;
        case ProtocolState::offline: return Colour::silver;
    }
    return Colour::control;
}

Colour receiveLevelColour(int level) noexcept {
    if (level < 64) return Colour::skyBlue;       // < 12 % of full scale
    if (level > 170) return Colour::lightSalmon;  // > 88 % of full scale
    return Colour::lightGreen;
}

void StatusDisplay::apply(const mon::Event& event) {
    std::visit(
        [this](const auto& e) {
            using E = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<E, mon::State>) {  // lblState
                protocolState_ = e.state;
                state_ = {std::string(protocol::displayName(e.state)), stateColour(e.state)};
            } else if constexpr (std::is_same_v<E, mon::Leader>) {  // lblOffset
                offset_ = mon::offsetText(e.offsetHz, e.snDb);
            } else if constexpr (std::is_same_v<E, mon::ReceivedFrame>) {  // lblRcvFrame
                if (!e.frame) {
                    received_ = {};
                } else {
                    Colour c = Colour::khaki;  // still arriving
                    if (e.frame->phase == mon::ReceivedFrame::Phase::decoded) c = Colour::lightGreen;
                    if (e.frame->phase == mon::ReceivedFrame::Phase::failed) c = Colour::lightSalmon;
                    received_ = {e.frame->label, c};
                }
            } else if constexpr (std::is_same_v<E, mon::TransmittedFrame>) {  // lblXmtFrame
                transmitted_ = e.label ? Label{*e.label, Colour::lightSalmon} : Label{};
            } else if constexpr (std::is_same_v<E, mon::Quality>) {  // lblQuality, ConstellationPlot
                // Where upstream returns before plotting it sets no label either.
                if (auto image = constellationImage(e.constellation)) {
                    constellation_ = std::move(*image);
                    quality_ = mon::qualityText(e.constellation);
                }
            } else if constexpr (std::is_same_v<E, mon::Activity>) {  // mnuBusy with text
                activity_ = e.text.value_or("");
                activityVisible_ = e.text.has_value();
            } else if constexpr (std::is_same_v<E, mon::Busy>) {  // mnuBusy "TRUE"/"FALSE"
                activity_ = "Channel Busy";
                activityVisible_ = e.busy;
            } else if constexpr (std::is_same_v<E, mon::Spectrum>) {
                if (mode_ == GraphMode::waterfall) waterfall_.add(e);
                if (mode_ == GraphMode::spectrum) spectrum_.add(e);
            } else if constexpr (std::is_same_v<E, mon::ReceiveLevel>) {  // prgReceiveLevel
                level_ = e.level;
            }
        },
        event);
}

void StatusDisplay::setGraphMode(GraphMode mode) {
    // WaterfallToolStripMenuItem_Click / SpectrumToolStripMenuItem_Click.
    mode_ = mode;
    waterfall_.clear();
    spectrum_.clear();
}

Canvas StatusDisplay::graph() const {
    switch (mode_) {
        case GraphMode::waterfall: return waterfall_.image();
        case GraphMode::spectrum: return spectrum_.image();
        case GraphMode::off: break;
    }
    Canvas blank(kGraphWidth, kGraphHeight);
    blank.fill(Colour::black);  // the GUI writes "Graphics Disabled" on it
    return blank;
}

std::string_view StatusDisplay::receivedFrameStatus() const noexcept {
    if (received_.text.empty()) return {};
    switch (received_.background) {
        case Colour::khaki: return "receiving";
        case Colour::lightGreen: return "decoded";
        case Colour::lightSalmon: return "failed";
        default: return {};
    }
}

std::string_view StatusDisplay::receiveLevelStatus() const noexcept {
    switch (receiveLevelBar()) {
        case Colour::skyBlue: return "low";
        case Colour::lightSalmon: return "high";
        default: return "good";
    }
}

}  // namespace ardop::display
