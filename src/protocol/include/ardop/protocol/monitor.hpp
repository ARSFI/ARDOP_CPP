// The monitor feed: what ARDOP_Win's main window shows, as typed events.
//
// Upstream (1.0.2.9) queues Status records (control name, text, colour,
// value) on queTNCStatus from the protocol, the decoders and the capture
// handler, and Main.vb's poll applies them to the form.  Each event here is
// one of those controls, posted at the same points with the same content;
// colours are left to the GUI (the phase of a received frame stands for
// upstream's Khaki / LightGreen / LightSalmon).  Not carried: the T>R
// latency label (an audio-level PTT measurement) and the statistics.
//
// The Modem posts these to its MonitorSink (Modem::setMonitorSink); with no
// sink nothing is computed.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>

#include "ardop/core/busy_detector.hpp"
#include "ardop/core/demodulator.hpp"
#include "ardop/protocol/protocol_state.hpp"

namespace ardop::protocol::monitor {

/// lblState (SetARDOPProtocolState, on a change).
struct State {
    ProtocolState state;
    bool operator==(const State&) const = default;
};

/// lblOffset at each leader detection; offsetText() formats it.
struct Leader {
    double offsetHz;
    int snDb;
    bool operator==(const Leader&) const = default;
};

/// lblRcvFrame.  `frame` empty clears it.
struct ReceivedFrame {
    enum class Phase : std::uint8_t {
        receiving,  // frame type known, frame still arriving (Khaki)
        decoded,    // LightGreen
        failed,     // LightSalmon
    };
    struct Frame {
        std::string label;  // DecodeFrame's text, e.g. "DataACK_Q90", "ConReq500M W1AW>K1ABC"
        Phase phase;
        bool operator==(const Frame&) const = default;
    };
    std::optional<Frame> frame;
    bool operator==(const ReceivedFrame&) const = default;
};

/// lblXmtFrame: strLastWavStream when a frame starts playing; empty when
/// playback ends.
struct TransmittedFrame {
    std::optional<std::string> label;
    bool operator==(const TransmittedFrame&) const = default;
};

/// lblQuality and ConstellationPlot, from Update4FSKConstellation and
/// UpdatePhaseConstellation; qualityText() formats the label.
struct Quality {
    core::Constellation constellation;  // .quality is the figure shown
};

/// The status-bar item (mnuBusy) with text: "Calling X", "Pinging X",
/// "Connected X", "Busy Det Disabled"; empty hides it.
struct Activity {
    std::optional<std::string> text;
    bool operator==(const Activity&) const = default;
};

/// The same item's "Channel Busy" ("TRUE"/"FALSE"): shown while busy.
/// The ARQ timeouts also hide the item this way.
struct Busy {
    bool busy;
    bool operator==(const Busy&) const = default;
};

/// One waterfall/spectrum line: |X(k)|^2 of the 1024-point FFT of a capture
/// block, bins 25-231 (about 293-2707 Hz in 11.719 Hz steps; index 103 is
/// 1500 Hz), with the tuning lines and upstream's colour rule.
struct Spectrum {
    enum class TuningLines : std::uint8_t {
        clear,         // Chartreuse
        busy,          // Fuchsia: busy in DISC, or any other state
        detectionOff,  // Goldenrod: BUSYDET 0
    };
    core::BusySpectrum::Bins power;
    int tuningLow = 0, tuningHigh = 0;  // indices into power
    TuningLines lines = TuningLines::clear;
};

/// prgReceiveLevel: sqrt of the peak sample, 0-181.
struct ReceiveLevel {
    int level;
    bool operator==(const ReceiveLevel&) const = default;
};

using Event = std::variant<State, Leader, ReceivedFrame, TransmittedFrame, Quality, Activity, Busy, Spectrum, ReceiveLevel>;

/// lblOffset's text: "Offset:" & Format(offset, "#0.0").PadLeft(7) & " Hz @ " & sn & "dB".
[[nodiscard]] std::string offsetText(double offsetHz, int snDb);
/// lblQuality's text: "4FSK Quality: 87", "16QAM Quality: 70".
[[nodiscard]] std::string qualityText(const core::Constellation& constellation);

/// The receive level's cadence (Main.ProcessCapturedData): the peak is
/// tracked on every captured sample, playing or not; while not playing,
/// every fifth 1024-sample block posts min(CInt(sqrt(peak)), 181) and then
/// decays the peak to CInt(peak * 0.9).
class LevelMeter {
public:
    /// One capture block; the level when this block posts one.
    std::optional<int> block(std::span<const std::int16_t> samples, bool playing);

private:
    int peak_ = 0;
    int blocks_ = 0;
};

}  // namespace ardop::protocol::monitor
