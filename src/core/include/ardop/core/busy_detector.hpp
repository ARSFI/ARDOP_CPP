// The channel busy detector of ARDOP_Win 1.0.2.9: FFT.FourierTransform,
// BusyDetector.BusyDetect3/ClearBusy and the DSP half of
// Main.UpdateBusyDetector.  The DISC-only BUSY TRUE/FALSE host messages are
// the protocol's (it calls BusySpectrum and BusyDetector from its capture
// handler).
//
// Upstream times the 5 s busy hold with Date.UtcNow; here the clock is
// injected, so tests can run on capture time.
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

namespace ardop::core {

/// FFT.FourierTransform: radix-2 decimation in time with upstream's twiddle
/// recurrence (so the rounding matches).  `n` must be a power of two >= 2
/// and every span at least n long; otherwise the outputs are untouched, as
/// upstream logs and returns.  The inverse transform divides by n.
void fourierTransform(int n, std::span<const double> realIn, std::span<const double> imagIn,
                      std::span<double> realOut, std::span<double> imagOut, bool inverse = false) noexcept;

/// UpdateBusyDetector's spectrum: 1024 samples in, the power of FFT bins
/// 25 .. 231 (about 293 to 2707 Hz, 11.72 Hz apart) out.
class BusySpectrum {
public:
    static constexpr int kBins = 207;
    using Bins = std::array<double, kBins>;

    /// Buffers capture samples; returns the bins each time 1024 have
    /// arrived.  As upstream, samples past the 1024th in one call are
    /// dropped.
    std::optional<Bins> feed(std::span<const std::int16_t> samples);

private:
    std::array<double, 1024> i_{}, q_{}, re_{}, im_{};
    int ptr_ = 0;
};

/// The tune lines UpdateBusyDetector passes to BusyDetect3: the bins either
/// side of 1500 Hz (bin 103) covering half the ARQ bandwidth plus the tuning
/// range.  `bandwidthHz` is ExtractARQBandwidth (200 when unset).
struct TuneLines {
    int low = 0, high = 0;
};
[[nodiscard]] TuneLines busyTuneLines(int bandwidthHz, int tuningRangeHz) noexcept;

class BusyDetector {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    using TimePoint = std::chrono::steady_clock::time_point;
    static constexpr std::chrono::milliseconds kHold{5000};

    explicit BusyDetector(Clock clock = {});

    /// BusyDetect3: updates the narrow (8 bin) and wide signal-to-baseline
    /// averages from `bins` between the tune lines and returns the filtered
    /// busy state.  `bandwidthHz` is the ARQ bandwidth (200, 500, 1000 or
    /// 2000; any other value keeps the last raw decision, as upstream's
    /// Select does) and `busyDet` MCB.BusyDet (1-10).
    bool detect(std::span<const double, BusySpectrum::kBins> bins, TuneLines lines, int bandwidthHz, int busyDet);

    /// ClearBusy: not busy, and the averages restart on the next detect().
    void clear();

    [[nodiscard]] bool busy() const noexcept { return lastBusy_; }  // BusyStatus
    [[nodiscard]] bool rawBusy() const noexcept { return busy_; }   // the unfiltered decision (blnBusy)
    [[nodiscard]] double averageNarrow() const noexcept { return avgStoNNarrow_; }
    [[nodiscard]] double averageWide() const noexcept { return avgStoNWide_; }
    [[nodiscard]] TimePoint lastBusyTrip() const noexcept { return lastBusyTrip_; }
    [[nodiscard]] TimePoint priorLastBusyTrip() const noexcept { return priorLastBusyTrip_; }
    [[nodiscard]] TimePoint lastBusyClear() const noexcept { return lastBusyClear_; }

private:
    TimePoint now() const { return clock_ ? clock_() : std::chrono::steady_clock::now(); }

    Clock clock_;
    int lastStart_ = 0, lastStop_ = 0;
    bool busy_ = false, lastBusy_ = false;
    int busyOnCount_ = 0, busyOffCount_ = 0;
    TimePoint lastBusyTrip_, priorLastBusyTrip_, lastTrip_, lastBusyClear_;
    double avgStoNNarrow_ = 0, avgStoNWide_ = 0;  // Static locals of BusyDetect3
};

}  // namespace ardop::core
