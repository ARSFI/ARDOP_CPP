// Test-only HF channel simulator.  Never linked into the TNC or the GUI.
//
// addPinkNoise ports ARDOP_Win 1.0.2.9's Channel.vb (AddPinkNoiseToFloat,
// GenRMSNoise, LPF3000_12000SR and its Taylor-series Erf), the noise source
// behind upstream's Test form, so an S:N here means what it means upstream.
// Driven by VbRandom (VB's Rnd), it reproduces upstream's noise bit for bit;
// the ardop_win_noisy vectors check that.
//
// The rest port SwiftARDOP's ARDOPChannel extensions (upstream has no
// fading, frequency offset or clock-error simulation): a single-sideband
// frequency shift, a sample-clock error in ppm, and Watterson two-path
// fading (ITU-R F.1487).  They use libm transcendental functions, so their
// output can differ by one LSB between platforms.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ardop::channel {

inline constexpr double kSampleRate = 12000.0;
inline constexpr int kNoiseLeaderSamples = 4096;  // noise alone before the signal

/// VB's Rnd (Microsoft.VisualBasic.VBMath): a 24-bit LCG returning Single.
/// The initial seed is VB's; rnd(negative) reseeds from the float's bits.
class VbRandom {
public:
    float rnd(float number = 1.0f) noexcept;
    double uniform() noexcept { return static_cast<double>(rnd(1.0f)); }

private:
    std::int32_t seed_ = 0x50000;
};

/// SplitMix64, the extensions' seedable generator (as SwiftARDOP).
class SplitMix64 {
public:
    explicit SplitMix64(std::uint64_t seed) noexcept : state_(seed) {}
    std::uint64_t next() noexcept;
    double uniform() noexcept;   // [0, 1)
    double gaussian() noexcept;  // standard normal (Box-Muller)

private:
    std::uint64_t state_;
};

/// Watterson profile: differential delay and two-sided (2 sigma) Doppler spread.
struct FadingProfile {
    double delaySeconds = 0;
    double dopplerSpreadHz = 0;
    /// "good", "moderate", "poor" (ITU-R F.1487 mid-latitude) or "flutter".
    static std::optional<FadingProfile> named(std::string_view name);
};

// ---- Channel.vb ----------------------------------------------------------

/// Channel.Erf: 21-term Taylor series, with upstream's tail approximation.
double erfTaylor(double z) noexcept;
/// LPF3000_12000SR: upstream's 35-tap 3 kHz lowpass.
std::vector<double> lowpass3000(std::span<const double> samples);
/// RMS as AddPinkNoiseToFloat computes it (sum of x^2 / n).
double rms(std::span<const double> samples) noexcept;

/// AddPinkNoiseToFloat(signal, snDb, 0): 0-3 kHz noise at snDb (power)
/// relative to the RMS of `signal` (or `referenceRms`, an extension),
/// preceded by 4096 samples of noise alone, clamped to +-32700.  Above
/// 30 dB the signal is returned unchanged.  `uniform` supplies Rnd(1).
std::vector<double> addPinkNoise(std::span<const double> signal, int snDb, const std::function<double()>& uniform,
                                 std::optional<double> referenceRms = std::nullopt);

/// Test.vb AddNoise on a fresh Rnd sequence: Rnd(-rndSeed), then
/// AddPinkNoiseToFloat, then CInt back to Int32.  This is how the harness
/// makes the ardop_win_noisy vectors.
std::vector<std::int32_t> addUpstreamNoise(std::span<const std::int32_t> samples, int snDb, float rndSeed);

// ---- SwiftARDOP extensions ------------------------------------------------

/// Shift every component up by `hertz` (down if negative).
std::vector<double> frequencyShift(std::span<const double> signal, double hertz);
/// Resample as if the transmitting sound card ran `ppm` fast.
std::vector<double> clockError(std::span<const double> signal, double ppm);
/// Two equal Rayleigh paths with Gaussian Doppler spectra, the second delayed.
std::vector<double> fade(std::span<const double> signal, const FadingProfile& profile, SplitMix64& random);

struct ChannelSettings {
    int snDb = 99;  // above 30: no noise
    double offsetHz = 0;
    double clockPpm = 0;
    std::optional<FadingProfile> fading;
    std::uint64_t seed = 1;
};

/// The whole chain on a transmitted frame (SwiftARDOP's apply): digital
/// silence trimmed, clock error, fading, frequency offset, then upstream's
/// pink noise relative to the unfaded frame's RMS, clamped to +-32700 (also
/// without noise); CInt back to Int32.
std::vector<std::int32_t> apply(std::span<const std::int32_t> samples, const ChannelSettings& settings);

}  // namespace ardop::channel
