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
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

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

/// One waterfall/spectrum line: |X(k)|^2 of a Hann-windowed 2048-point FFT
/// of the latest capture, a line every 512 samples (SpectrumAnalyser), bins
/// 50-462: 293-2707 Hz in 5.859 Hz steps, index kCentreBin is 1500 Hz.
/// ARDOP_Win draws one line per 1024-sample block from the busy detector's
/// 1024-point FFT (11.719 Hz bins 25-231); the finer line is the port's,
/// for today's displays, and is used only for drawing (see PORTING.md).
/// The tuning lines and their colour are upstream's.
struct Spectrum {
    static constexpr int kFftSize = 2048;
    static constexpr int kHop = 512;
    static constexpr double kBinHz = 12000.0 / kFftSize;
    static constexpr int kFirstFftBin = 50;  // 2 x the busy detector's 25
    static constexpr int kBins = 413;        // 2 x 207 - 1: the same span
    static constexpr int kCentreBin = 206;   // 1500 Hz
    static_assert(kBins == 2 * kCentreBin + 1);
    static_assert((kFirstFftBin + kCentreBin) * 12000 == 1500 * kFftSize);

    enum class TuningLines : std::uint8_t {
        clear,         // Chartreuse
        busy,          // Fuchsia: busy in DISC, or any other state
        detectionOff,  // Goldenrod: BUSYDET 0
    };
    std::vector<float> power;  // kBins
    /// The busy detector's tune lines (busyTuneLines): indices of its
    /// 11.719 Hz bins, 103 at 1500 Hz.  Upstream draws each as two columns,
    /// low - 1 and low, high and high + 1.
    int tuningLow = 0, tuningHigh = 0;
    TuningLines lines = TuningLines::clear;
};

/// The display's FFT (the port's; see Spectrum): keeps the latest 2048
/// capture samples and, for every 512 new ones, returns a line's power.
class SpectrumAnalyser {
public:
    SpectrumAnalyser();
    /// Feeds capture samples; calls `line` with each line's power.
    void feed(std::span<const std::int16_t> samples, const std::function<void(std::vector<float>)>& line);

private:
    std::vector<double> window_;
    std::vector<double> history_;  // a ring of the latest kFftSize samples
    std::vector<double> re_, im_, outRe_, outIm_;
    int next_ = 0;      // where the next sample goes in history_
    int filled_ = 0;    // samples so far, up to kFftSize
    int sinceLine_ = 0;  // samples since the last line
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
