#include "ardop/audio/resampler.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace ardop::audio {

namespace {

// Modified Bessel function of the first kind, order 0 (for the Kaiser window).
double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    const double q = x * x / 4.0;
    for (int k = 1; k < 64; ++k) {
        term *= q / (static_cast<double>(k) * static_cast<double>(k));
        sum += term;
        if (term < sum * 1e-17) break;
    }
    return sum;
}

constexpr double kPassEdgeHz = 4000.0;
constexpr double kStopDb = 80.0;

}  // namespace

std::int16_t toInt16(double v) noexcept {
    const double s = std::round(v * 32768.0);
    return static_cast<std::int16_t>(std::clamp(s, -32768.0, 32767.0));
}

Resampler::Resampler(int inputRate, int outputRate) : inRate_(inputRate), outRate_(outputRate) {
    if (inputRate <= 0 || outputRate <= 0) throw std::invalid_argument("Resampler: rates must be positive");
    const int g = std::gcd(inputRate, outputRate);
    up_ = outputRate / g;
    down_ = inputRate / g;
    // The prototype runs at inputRate * L.  Its stopband starts at the lower
    // rate's Nyquist frequency; its passband is flat to 4 kHz (or 3/8 of the
    // lower rate, for low rates).
    const double low = std::min(inputRate, outputRate);
    const double stop = low / 2.0;
    const double pass = std::min(kPassEdgeHz, low * 0.375);
    const double fsUp = static_cast<double>(inputRate) * up_;
    const double cutoff = (pass + stop) / 2.0 / fsUp;     // cycles/sample at fsUp
    const double transition = (stop - pass) / fsUp;
    const double beta = 0.1102 * (kStopDb - 8.7);
    // Kaiser's estimate of the length.
    const int length = static_cast<int>(std::ceil((kStopDb - 7.95) / (14.36 * transition))) + 1;
    taps_ = (length + up_ - 1) / up_;
    const int n = taps_ * up_;
    const double centre = (n - 1) / 2.0;
    std::vector<double> h(static_cast<std::size_t>(n));
    const double i0Beta = besselI0(beta);
    for (int i = 0; i < n; ++i) {
        const double x = i - centre;
        const double sinc = x == 0 ? 2 * cutoff : std::sin(2 * std::numbers::pi * cutoff * x) / (std::numbers::pi * x);
        const double r = 2.0 * i / (n - 1) - 1.0;
        const double w = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0Beta;
        h[static_cast<std::size_t>(i)] = sinc * w * up_;  // gain L for the zeros stuffed in
    }
    phases_.resize(static_cast<std::size_t>(n));
    for (int p = 0; p < up_; ++p)
        for (int k = 0; k < taps_; ++k)
            phases_[static_cast<std::size_t>(p * taps_ + k)] = h[static_cast<std::size_t>(p + k * up_)];
    reset();
}

void Resampler::reset() {
    // Start with K - 1 zeros of history, so the first output needs only the
    // first input sample.
    history_.assign(static_cast<std::size_t>(taps_ - 1), 0.0);
    base_ = -(taps_ - 1);
    time_ = 0;
}

double Resampler::delay() const noexcept {
    // (N - 1) / 2 samples at fsUp, in output samples.
    return (static_cast<double>(taps_ * up_) - 1.0) / 2.0 / down_;
}

void Resampler::process(std::span<const float> in, std::vector<float>& out) {
    history_.insert(history_.end(), in.begin(), in.end());
    const std::int64_t end = base_ + static_cast<std::int64_t>(history_.size());  // one past the last input
    for (;;) {
        const std::int64_t n = time_ / up_;  // newest input sample this output uses
        if (n >= end) break;
        const int p = static_cast<int>(time_ % up_);
        const double* coeff = &phases_[static_cast<std::size_t>(p * taps_)];
        const double* x = &history_[static_cast<std::size_t>(n - base_)];
        double acc = 0.0;
        for (int k = 0; k < taps_; ++k) acc += coeff[k] * x[-k];
        out.push_back(static_cast<float>(acc));
        time_ += down_;
    }
    // Keep the K - 1 samples before the next output's newest input.
    const std::int64_t keepFrom = time_ / up_ - (taps_ - 1);
    if (keepFrom > base_) {
        const auto drop = static_cast<std::size_t>(std::min<std::int64_t>(keepFrom - base_,
                                                                         static_cast<std::int64_t>(history_.size())));
        history_.erase(history_.begin(), history_.begin() + static_cast<std::ptrdiff_t>(drop));
        base_ += static_cast<std::int64_t>(drop);
    }
}

}  // namespace ardop::audio
