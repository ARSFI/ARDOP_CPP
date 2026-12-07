// Sample-rate conversion between a sound device and the modem's 12 kHz.
//
// ARDOP_Win 1.0.2.9 opens DirectSound at 12 kHz and lets Windows convert.
// Here the device runs at its own rate (usually 48 or 44.1 kHz) and this
// rational polyphase resampler converts, the same on every platform:
// a Kaiser-windowed sinc, flat to 4 kHz (ARDOP's signals end at 2.75 kHz),
// at least 80 dB down from the lower rate's Nyquist frequency.  Double
// precision, streaming, deterministic.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace ardop::audio {

class Resampler {
public:
    Resampler(int inputRate, int outputRate);

    /// Convert a block; appends to `out`.  Blocks may be any size.
    void process(std::span<const float> in, std::vector<float>& out);
    /// Forget the history (a new stream).
    void reset();

    [[nodiscard]] int inputRate() const noexcept { return inRate_; }
    [[nodiscard]] int outputRate() const noexcept { return outRate_; }
    /// Group delay, in output samples.
    [[nodiscard]] double delay() const noexcept;
    /// Taps per output sample.
    [[nodiscard]] int tapsPerPhase() const noexcept { return taps_; }

private:
    int inRate_, outRate_;
    int up_ = 1, down_ = 1;  // L, M
    int taps_ = 0;           // K: prototype length is K * L
    std::vector<double> phases_;  // [phase][k] = L * h[phase + k L], phase-major
    std::vector<double> history_; // input, oldest first; holds at least K - 1 before `next_`
    std::int64_t base_ = 0;       // absolute input index of history_[0]
    std::int64_t time_ = 0;       // next output's time in the upsampled domain (absolute)
};

/// 16-bit sample <-> float in [-1, 1).
[[nodiscard]] inline float toFloat(std::int16_t s) noexcept { return static_cast<float>(s) / 32768.0f; }
[[nodiscard]] std::int16_t toInt16(double v) noexcept;

}  // namespace ardop::audio
