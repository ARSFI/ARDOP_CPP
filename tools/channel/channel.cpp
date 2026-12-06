// See channel.hpp.  The Channel.vb part keeps upstream's expression order so
// the doubles round as they do in VB.

#include "ardop/channel/channel.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>

#include "ardop/core/vb.hpp"

namespace ardop::channel {
namespace {

constexpr double kPi = std::numbers::pi;

// Half coefficients of the 35-tap lowpass (passband 3000 Hz, stopband
// 4000 Hz at 12 kHz), mirrored about the last.
constexpr std::array<double, 18> kLpf3000{
    0.0025546434097917618,  0.0079080255867991934, 0.0058328730664431909,  -0.0059583900581947112,
    -0.0052880264690653824, 0.010591677144543607,  0.0042672811976305122,  -0.017882797330781967,
    0.000255932825403501,   0.027385809443113113,  -0.011539003243671417,  -0.037926607961169333,
    0.034960636005051844,   0.047680692955390985,  -0.086799518656023145,  -0.054614907106485748,
    0.31148884905113489,    0.55713392255360739};

double erfSeries(double z) noexcept {
    double erf = z;
    const double zSq = z * z;
    double zPwr = z;
    double nFact = 1;
    for (int i = 1; i <= 20; ++i) {
        nFact = nFact * i;
        zPwr = zPwr * zSq;
        if (i % 2 == 0) erf += zPwr / (nFact * (2 * i + 1));
        else erf -= zPwr / (nFact * (2 * i + 1));
    }
    return erf * 2 / std::sqrt(kPi);
}

const double kErf2 = erfSeries(2);  // dblErf2
const double kSqrt2 = std::sqrt(2.0);

// GenRMSNoise.  9.642 was found empirically upstream to give filtered noise
// of about `rmsValue` RMS.
double genRmsNoise(double rmsValue, double u) noexcept {
    const double normal = 0.5 + 0.5 * erfTaylor((u - 0.5) / kSqrt2);
    return 9.642 * std::abs(rmsValue) * (normal - 0.5);
}

std::vector<double> toDouble(std::span<const std::int32_t> samples) {
    return {samples.begin(), samples.end()};
}

std::vector<std::int32_t> toInt(std::span<const double> samples) {
    std::vector<std::int32_t> out(samples.size());
    std::ranges::transform(samples, out.begin(), [](double x) { return vb::cint(x); });
    return out;
}

// Analytic signal: in-phase as is, quadrature from a 255-tap
// Blackman-windowed Hilbert transformer (flat ~200 Hz to 5.8 kHz).
void analytic(std::span<const double> signal, std::vector<double>& q) {
    constexpr int taps = 255;
    constexpr int centre = taps / 2;
    std::array<double, taps> hilbert{};
    for (int n = 0; n < taps; ++n) {
        if ((n - centre) % 2 == 0) continue;
        const double k = n - centre;
        const double window = 0.42 - 0.5 * std::cos(2 * kPi * n / (taps - 1)) + 0.08 * std::cos(4 * kPi * n / (taps - 1));
        hilbert[static_cast<std::size_t>(n)] = 2 / (kPi * k) * window;
    }
    const auto len = static_cast<std::ptrdiff_t>(signal.size());
    q.assign(signal.size(), 0.0);
    for (std::ptrdiff_t n = 0; n < len; ++n) {
        double sum = 0;
        for (std::ptrdiff_t t = 0; t < taps; ++t) {
            const std::ptrdiff_t index = n + centre - t;
            if (index >= 0 && index < len)
                sum += hilbert[static_cast<std::size_t>(t)] * signal[static_cast<std::size_t>(index)];
        }
        q[static_cast<std::size_t>(n)] = sum;
    }
}

struct Gain {
    double re;
    double im;
};

// One Rayleigh tap: 32 random-frequency, random-phase complex exponentials
// with a Gaussian Doppler spectrum of standard deviation `sigma` Hz.
class RayleighTap {
public:
    RayleighTap(double sigma, SplitMix64& random) {
        for (std::size_t k = 0; k < 32; ++k) {
            frequencies_[k] = sigma * random.gaussian();
            phases_[k] = 2 * kPi * random.uniform();
        }
    }
    Gain gain(double time) const noexcept {
        double re = 0;
        double im = 0;
        for (std::size_t k = 0; k < 32; ++k) {
            const double angle = 2 * kPi * frequencies_[k] * time + phases_[k];
            re += std::cos(angle);
            im += std::sin(angle);
        }
        const double scale = 1 / std::sqrt(32.0);
        return {re * scale, im * scale};
    }

private:
    std::array<double, 32> frequencies_{};
    std::array<double, 32> phases_{};
};

}  // namespace

float VbRandom::rnd(float number) noexcept {
    if (number != 0.0f) {
        if (number < 0.0f) {
            const auto bits = static_cast<std::int64_t>(std::bit_cast<std::uint32_t>(number));
            seed_ = static_cast<std::int32_t>((bits + (bits >> 24)) & 0xFFFFFF);
        }
        seed_ = static_cast<std::int32_t>((static_cast<std::int64_t>(seed_) * 16598013 + 12820163) & 0xFFFFFF);
    }
    return static_cast<float>(seed_) / 16777216.0f;
}

std::uint64_t SplitMix64::next() noexcept {
    state_ += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

double SplitMix64::uniform() noexcept { return static_cast<double>(next() >> 11) * 0x1p-53; }

double SplitMix64::gaussian() noexcept {
    const double u = std::max(uniform(), std::numeric_limits<double>::denorm_min());
    return std::sqrt(-2 * std::log(u)) * std::cos(2 * kPi * uniform());
}

std::optional<FadingProfile> FadingProfile::named(std::string_view name) {
    if (name == "good") return FadingProfile{0.0005, 0.1};
    if (name == "moderate") return FadingProfile{0.001, 0.5};
    if (name == "poor") return FadingProfile{0.002, 1};
    if (name == "flutter") return FadingProfile{0.0005, 10};
    return std::nullopt;
}

double erfTaylor(double z) noexcept {
    // The series converges poorly past 2; upstream approximates the tails.
    if (z > 2) return kErf2 + ((z - 2) / z) * (1 - kErf2);
    if (z < -2) return -(kErf2 + ((z + 2) / z) * (1 - kErf2));
    return erfSeries(z);
}

std::vector<double> lowpass3000(std::span<const double> samples) {
    // A 35-long circular register; tap j uses coefficient j for j < 18 and
    // 35 - j after, so the last coefficient is used twice and the first once.
    constexpr std::size_t half = kLpf3000.size();
    constexpr std::size_t regLen = 2 * half - 1;
    std::array<double, regLen> reg{};
    std::size_t ptr = 0;
    std::vector<double> out(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        double sum = 0;
        reg[ptr] = samples[i];
        for (std::size_t j = 0; j < regLen; ++j) {
            const std::size_t at = ptr >= j ? ptr - j : ptr + regLen - j;
            sum += (j < half ? kLpf3000[j] : kLpf3000[2 * half - 1 - j]) * reg[at];
        }
        out[i] = sum;
        if (++ptr >= regLen) ptr = 0;
    }
    return out;
}

double rms(std::span<const double> samples) noexcept {
    double sum = 0;
    const auto n = static_cast<double>(samples.size());
    for (const double x : samples) sum += std::pow(x, 2) / n;
    return std::sqrt(sum);
}

std::vector<double> addPinkNoise(std::span<const double> signal, int snDb, const std::function<double()>& uniform,
                                 std::optional<double> referenceRms) {
    const double rmsSignal = referenceRms ? *referenceRms : rms(signal);
    if (snDb > 30) return {signal.begin(), signal.end()};

    const std::size_t length = signal.size() + kNoiseLeaderSamples;
    std::vector<double> white(length);
    for (double& w : white) w = genRmsNoise(rmsSignal, uniform());
    const std::vector<double> pink = lowpass3000(white);

    // Voltage ratio of signal RMS to noise RMS.
    const double ratio = snDb > 0 ? std::pow(10, snDb / 20.0) : 1 / std::pow(10, -snDb / 20.0);
    std::vector<double> out(length);
    for (std::size_t i = 0; i < length; ++i) {
        double v;
        if (i < kNoiseLeaderSamples) v = pink[i];
        else if (ratio >= 1) v = (signal[i - kNoiseLeaderSamples] * ratio + pink[i]) / (ratio + 1);
        else v = (signal[i - kNoiseLeaderSamples] + (pink[i] / ratio)) / (1 + (1 / ratio));
        out[i] = std::clamp(v, -32700.0, 32700.0);  // no sound card overload
    }
    return out;
}

std::vector<std::int32_t> addUpstreamNoise(std::span<const std::int32_t> samples, int snDb, float rndSeed) {
    VbRandom random;
    random.rnd(-rndSeed);
    const auto signal = toDouble(samples);
    return toInt(addPinkNoise(signal, snDb, [&random] { return random.uniform(); }));
}

std::vector<double> frequencyShift(std::span<const double> signal, double hertz) {
    if (hertz == 0) return {signal.begin(), signal.end()};
    std::vector<double> q;
    analytic(signal, q);
    std::vector<double> out(signal.size());
    for (std::size_t n = 0; n < signal.size(); ++n) {
        const double phase = 2 * kPi * hertz * static_cast<double>(n) / kSampleRate;
        out[n] = signal[n] * std::cos(phase) - q[n] * std::sin(phase);
    }
    return out;
}

std::vector<double> clockError(std::span<const double> signal, double ppm) {
    if (ppm == 0 || signal.size() < 2) return {signal.begin(), signal.end()};
    const double step = 1 + ppm * 1e-6;
    const auto count = static_cast<std::size_t>(static_cast<double>(signal.size() - 1) / step) + 1;
    std::vector<double> out(count);
    for (std::size_t n = 0; n < count; ++n) {
        const double position = static_cast<double>(n) * step;
        const auto index = static_cast<std::size_t>(position);
        const double fraction = position - static_cast<double>(index);
        out[n] = index + 1 < signal.size() ? signal[index] * (1 - fraction) + signal[index + 1] * fraction
                                           : signal[index];
    }
    return out;
}

std::vector<double> fade(std::span<const double> signal, const FadingProfile& profile, SplitMix64& random) {
    std::vector<double> q;
    analytic(signal, q);
    const double sigma = profile.dopplerSpreadHz / 2;
    const std::array<RayleighTap, 2> taps{RayleighTap(sigma, random), RayleighTap(sigma, random)};
    const auto delay = static_cast<std::size_t>(std::llround(profile.delaySeconds * kSampleRate));

    // The gains vary at a few hertz at most: evaluate every 1 ms, interpolate.
    constexpr std::size_t stride = 12;
    const std::size_t points = signal.size() / stride + 2;
    std::array<std::vector<Gain>, 2> gains;
    for (std::size_t path = 0; path < 2; ++path) {
        gains[path].resize(points);
        for (std::size_t k = 0; k < points; ++k)
            gains[path][k] = taps[path].gain(static_cast<double>(k * stride) / kSampleRate);
    }
    const double pathScale = 1 / std::sqrt(2.0);
    std::vector<double> out(signal.size());
    for (std::size_t n = 0; n < signal.size(); ++n) {
        const double position = static_cast<double>(n) / static_cast<double>(stride);
        const auto k = static_cast<std::size_t>(position);
        const double fraction = position - static_cast<double>(k);
        double sum = 0;
        for (std::size_t path = 0; path < 2; ++path) {
            if (n < path * delay) continue;
            const std::size_t source = n - path * delay;
            const Gain a = gains[path][k];
            const Gain b = gains[path][k + 1];
            const double re = a.re + (b.re - a.re) * fraction;
            const double im = a.im + (b.im - a.im) * fraction;
            sum += (re * signal[source] - im * q[source]) * pathScale;  // Re{(re + j im)(I + j Q)}
        }
        out[n] = sum;
    }
    return out;
}

std::vector<std::int32_t> apply(std::span<const std::int32_t> samples, const ChannelSettings& settings) {
    const auto first = std::ranges::find_if(samples, [](std::int32_t s) { return s != 0; });
    if (first == samples.end()) return {samples.begin(), samples.end()};
    const auto last = std::find_if(samples.rbegin(), samples.rend(), [](std::int32_t s) { return s != 0; }).base();
    std::vector<double> signal(first, last);

    SplitMix64 random(settings.seed);
    signal = clockError(signal, settings.clockPpm);
    const double reference = rms(signal);
    if (settings.fading) signal = fade(signal, *settings.fading, random);
    signal = frequencyShift(signal, settings.offsetHz);
    signal = addPinkNoise(signal, settings.snDb, [&random] { return random.uniform(); }, reference);
    // Upstream clamps only when it adds noise; the shift and fading can push
    // peaks past 16 bits even without noise, so clamp on every path.
    for (double& x : signal) x = std::clamp(x, -32700.0, 32700.0);
    return toInt(signal);
}

}  // namespace ardop::channel
