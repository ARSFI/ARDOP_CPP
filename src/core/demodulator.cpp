// Port of the receive front end of DemodulateDecode12K.vb (ARDOP_Win 1.0.2.9)
// and Main.Update4FSKConstellation's quality.  Comments name the upstream
// routine; deviations are in docs/PORTING.md.

#include "ardop/core/demodulator.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "ardop/core/frame_info.hpp"
#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double k2Pi = 2 * kPi;  // dbl2Pi

double power(GoertzelBin b) noexcept { return b.real * b.real + b.imag * b.imag; }  // re ^ 2 + im ^ 2

// Int32 += Double (Option Strict Off): the sum is a Double, stored with CInt.
// Upstream throws OverflowException past Int32; the port clamps.
std::int32_t addRounded(std::int32_t acc, double value) noexcept {
    return vb::cint(static_cast<double>(acc) + value);
}

// Product of two Int32s, which VB computes in Int32 with overflow checks.
// Upstream throws past Int32; the port keeps the exact product.
double intProduct(std::int32_t a, std::int32_t b) noexcept {
    return static_cast<double>(static_cast<std::int64_t>(a) * b);
}

}  // namespace

// ---- Goertzel -------------------------------------------------------------

GoertzelBin goertzel(std::span<const std::int32_t> samples, int ptr, int n, double m) noexcept {
    // GoertzelRealImag's sanity check.
    if (ptr < 0 || static_cast<std::int64_t>(samples.size()) - ptr < n) return {};
    double z1 = 0, z2 = 0, w = 0;
    const double coeff = 2 * std::cos(k2Pi * m / n);
    for (int i = 0; i <= n; ++i) {
        if (i == n)
            w = z1 * coeff - z2;
        else
            w = samples[static_cast<std::size_t>(ptr + i)] + z1 * coeff - z2;
        z2 = z1;
        z1 = w;
    }
    return {2 * (w - std::cos(k2Pi * m / n) * z2) / n, 2 * (std::sin(k2Pi * m / n) * z2) / n};
}

std::vector<double> hammingWindow(int n) {
    std::vector<double> window(static_cast<std::size_t>(std::max(n, 0)));
    const double angle = 2 * kPi / (n - 1);
    for (int i = 0; i < n; ++i) window[static_cast<std::size_t>(i)] = 0.54 - 0.46 * std::cos(i * angle);
    return window;
}

GoertzelBin goertzelWindowed(std::span<const std::int32_t> samples, int ptr, int n, double m,
                             std::span<const double> window) noexcept {
    // GoertzelRealImagHamming's sanity check.
    if (n <= 1 || ptr < 0 || ptr > static_cast<std::int64_t>(samples.size()) - n) return {};
    if (window.size() != static_cast<std::size_t>(n)) return {};
    double z1 = 0, z2 = 0, w = 0;
    const double coeff = 2 * std::cos(k2Pi * m / n);
    for (int i = 0; i <= n; ++i) {
        if (i == n)
            w = z1 * coeff - z2;
        else
            w = samples[static_cast<std::size_t>(ptr + i)] * window[static_cast<std::size_t>(i)] + z1 * coeff - z2;
        z2 = z1;
        z1 = w;
    }
    return {2 * (w - std::cos(k2Pi * m / n) * z2) / n, 2 * (std::sin(k2Pi * m / n) * z2) / n};
}

double spectralPeakLocator(GoertzelBin below, GoertzelBin centre, GoertzelBin above, double& centreMag) noexcept {
    centreMag = std::sqrt(power(centre));
    const double left = std::sqrt(power(below));
    const double right = std::sqrt(power(above));
    return 1.22 * (right - left) / (left + centreMag + right);  // 1.22 suits the Hamming window
}

// ---- Main.Update4FSKConstellation / UpdatePhaseConstellation's plot -------

int Demodulator::plot4Fsk(std::span<const std::int32_t> toneMags) {
    const int q = fsk4Quality(toneMags);
    if (q >= 0) {
        constellation_ = Constellation{Modulation::FSK4, {toneMags.begin(), toneMags.end()}, {}, {}, q};
        if (settings_.accumulateStats) {
            ++stats_.fsk4QualityCount;
            stats_.fsk4Quality += q;
        }
    }
    return q;
}

int Demodulator::plotPhase(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags,
                           Modulation modulation) {
    // -1 is upstream's early return, which plots and counts nothing.
    const int q = detail::phaseQualityOrMissing(phases, mags, modulation);
    if (q < 0) return 0;
    constellation_ = Constellation{modulation, {}, {phases.begin(), phases.end()}, {mags.begin(), mags.end()}, q};
    if (settings_.accumulateStats) {
        if (modulation == Modulation::QAM16) {
            ++stats_.qamQualityCount;
            stats_.qamQuality += q;
        } else {
            const std::size_t i = modulation == Modulation::PSK8 ? 1 : 0;  // intPSKIndex
            ++stats_.pskQualityCount[i];
            stats_.pskQuality[i] += q;
        }
    }
    return q;
}

// ---- Main.Update4FSKConstellation (quality only) --------------------------

int fsk4Quality(std::span<const std::int32_t> toneMags) noexcept {
    if (toneMags.size() < 40 || toneMags.size() % 4 != 0) return -1;
    double distanceSum = 0;
    for (std::size_t i = 0; i < toneMags.size(); i += 4) {
        const std::int64_t m0 = toneMags[i], m1 = toneMags[i + 1], m2 = toneMags[i + 2], m3 = toneMags[i + 3];
        const double scale = static_cast<double>(m0 + m1 + m2 + m3) / 80.0;
        // Radius from the three tones that are not the largest.
        std::int64_t others = 0;
        if (m0 > m1 && m0 > m2 && m0 > m3)
            others = m1 + m2 + m3;
        else if (m1 > m0 && m1 > m2 && m1 > m3)
            others = m0 + m2 + m3;
        else if (m2 > m0 && m2 > m1 && m2 > m3)
            others = m1 + m0 + m3;
        else
            others = m1 + m2 + m0;
        std::int32_t radius = 0;
        if (scale > 0) radius = vb::cint(std::max(5.0, 42 - static_cast<double>(others) / scale));
        distanceSum += 43 - radius;
    }
    const auto symbols = static_cast<double>(toneMags.size() / 4);  // NOLINT(bugprone-integer-division): VB \ 4
    return std::max(0, vb::cint(100 - 2.4 * (distanceSum / symbols)));
}

// ---- Demodulator ----------------------------------------------------------

Demodulator::Demodulator(std::span<const std::int32_t, 240> leaderTemplate, ReceiveSettings settings, Clock clock)
    : settings_(settings), clock_(clock ? std::move(clock) : Clock([] { return std::chrono::steady_clock::now(); })) {
    std::copy(leaderTemplate.begin(), leaderTemplate.end(), leaderTemplate_.begin());
    const auto now = clock_();
    lastGoodFrameTypeDecode_ = now - std::chrono::hours(1);
    startRmtLeaderMeasure_ = now;
    // FSMixFilter2000Hz's coefficients, bins 4-26 of 100 Hz.
    for (int i = 4; i <= 26; ++i)
        mix_.coef[static_cast<std::size_t>(i)] = 2 * 0.9995 * std::cos(2 * kPi * i / 120);
}

void Demodulator::forceCoarseSearch() { lastGoodFrameTypeDecode_ = clock_() - std::chrono::seconds(30); }

// SearchFor2ToneLeader3: find the 50 baud two-tone leader (nominally 1475 and
// 1525 Hz), its tuning offset and S:N.  A coarse scan over the tuning range
// with 10 Hz bins when no frame type has decoded for 20 s, then a fine
// measurement at the trial offset; two fine detects within 2.9 Hz in a row
// are needed.
bool Demodulator::searchForLeader(std::span<const std::int32_t> samples, int& ptr, double& offsetHz, int& snDb) {
    if (ptr < 0 || ptr > static_cast<std::int64_t>(samples.size()) - 1200) return false;
    if (hamming_.size() != 1200) hamming_ = hammingWindow(1200);
    const auto bin = [&](double m) { return goertzelWindowed(samples, ptr, 1200, m, hamming_); };

    double coarseOffset = 1000;  // impossible value
    const auto now = clock_();
    if (now - lastGoodFrameTypeDecode_ > std::chrono::seconds(20) && settings_.tuningRange > 0) {
        std::array<GoertzelBin, 56> bins{};
        std::array<double, 56> mags{};
        const int startBin = vb::cint(vb::round((200 - settings_.tuningRange) / 10.0));
        const int stopBin = 55 - startBin;
        const auto at = [](int i) { return static_cast<std::size_t>(i); };
        for (int i = startBin; i <= stopBin; ++i) {
            bins[at(i)] = bin(i + 122.5);
            mags[at(i)] = power(bins[at(i)]);
        }
        double maxPeakSn = 0;
        int iAtMaxPeak = 0;
        for (int i = startBin + 5; i <= stopBin - 10; ++i) {
            const double pwr = std::sqrt(mags[at(i)] * mags[at(i + 5)]);
            const double noise = (mags[at(i - 5)] + mags[at(i - 3)] + mags[at(i + 8)] + mags[at(i + 10)]) * 0.25;
            const double peak = pwr / noise;
            if (peak > maxPeakSn) {
                maxPeakSn = peak;
                iAtMaxPeak = i + 122;
            }
        }
        if (iAtMaxPeak - 123 >= startBin && iAtMaxPeak - 118 <= stopBin) {
            double binAdj = 0, mag = 0;
            int interpolations = 0;
            const double adj1475 = spectralPeakLocator(bins[at(iAtMaxPeak - 123)], bins[at(iAtMaxPeak - 122)],
                                                       bins[at(iAtMaxPeak - 121)], mag);
            if (adj1475 < 1 && adj1475 > -1) {
                binAdj = adj1475;
                ++interpolations;
            }
            const double adj1525 = spectralPeakLocator(bins[at(iAtMaxPeak - 118)], bins[at(iAtMaxPeak - 117)],
                                                       bins[at(iAtMaxPeak - 116)], mag);
            if (adj1525 < 1 && adj1525 > -1) {
                binAdj += adj1525;
                ++interpolations;
            }
            if (interpolations == 0) {
                advanceAfterMiss(ptr);
                leaderDetected_ = false;
                priorFineOffset_ = 1000;
                return false;
            }
            binAdj = binAdj / interpolations;
            coarseOffset = 10 * (iAtMaxPeak + binAdj - 147);
        } else {
            advanceAfterMiss(ptr);
            priorFineOffset_ = 1000;
            return false;
        }
    }

    const double trialOffset = coarseOffset < 999 ? coarseOffset : offsetHz;
    if (std::fabs(trialOffset) > settings_.tuningRange && settings_.tuningRange > 0) {
        lastGoodFrameTypeDecode_ = now - std::chrono::seconds(30);
        advanceAfterMiss(ptr);
        priorFineOffset_ = 1000;
        return false;
    }

    // Fine: Hamming windowed 1200 samples (5 symbols), 10 Hz bins.
    double leftCar = 147.5 + trialOffset / 10;
    double rightCar = 152.5 + trialOffset / 10;
    double noise = power(bin(142.5 + trialOffset / 10));
    noise += power(bin(145.0 + trialOffset / 10));
    noise += power(bin(155.0 + trialOffset / 10));
    // Upstream also computes the 157.5 bin here but leaves it out of the average.
    noise = noise * 0.25;
    const std::array left{bin(leftCar - 1), bin(leftCar), bin(leftCar + 1)};
    const std::array right{bin(rightCar - 1), bin(rightCar), bin(rightCar + 1)};
    double leftP = power(left[1]);
    double rightP = power(right[1]);
    double pwr = 0;
    if (leftP > 4 * rightP)
        pwr = rightP;
    else if (rightP > 4 * leftP)
        pwr = leftP;
    else
        pwr = std::sqrt(leftP * rightP);
    const double snDbPwr = 10 * std::log10(pwr / std::max(noise, 1000.0));

    // Early: the first 2 symbols, 25 Hz bins, no window.
    const auto early = [&](double m) { return power(goertzel(samples, ptr, 480, m)); };
    double earlyNoise = early(57 + trialOffset / 25);
    earlyNoise += early(58 + trialOffset / 25);
    earlyNoise += early(62 + trialOffset / 25);
    earlyNoise = std::max(1000.0, 0.25 * (earlyNoise + early(63 + trialOffset / 25)));
    leftCar = 59 + trialOffset / 25;
    rightCar = 61 + trialOffset / 25;
    leftP = early(leftCar);
    rightP = early(rightCar);
    double powerEarly = 0;
    if (leftP > 4 * rightP)
        powerEarly = rightP;
    else if (rightP > 4 * leftP)
        powerEarly = leftP;
    else
        powerEarly = std::sqrt(leftP * rightP);
    const double snDbEarly = 10 * std::log10(powerEarly / earlyNoise);

    if (!(snDbPwr > 4 + settings_.squelch && snDbEarly > settings_.squelch)) {
        advanceAfterMiss(ptr);
        leaderDetected_ = false;
        priorFineOffset_ = 1000;
        return false;
    }
    double leftMag = 0, rightMag = 0;
    double interpLeft = spectralPeakLocator(left[0], left[1], left[2], leftMag);
    double interpRight = spectralPeakLocator(right[0], right[1], right[2], rightMag);
    interpLeft = interpLeft * leftMag / (leftMag + rightMag);
    interpRight = interpRight * rightMag / (leftMag + rightMag);
    if (!(std::fabs(interpLeft + interpRight) < 1.0)) {
        advanceAfterMiss(ptr);
        leaderDetected_ = false;
        priorFineOffset_ = 1000;
        return false;
    }
    if (interpLeft + interpRight > 0)
        offsetHz = trialOffset + std::min((interpLeft + interpRight) * 10, 3.0);
    else
        offsetHz = trialOffset + std::max((interpLeft + interpRight) * 10, -3.0);
    if (std::fabs(priorFineOffset_ - offsetHz) < 2.9) {
        leaderDetected_ = true;
        if (settings_.accumulateStats) {
            stats_.leaderSnAvg = (stats_.leaderSnAvg * stats_.leaderDetects + snDbPwr) / (1 + stats_.leaderDetects);
            ++stats_.leaderDetects;
        }
        snDb = vb::cint(snDbPwr - 24.77);  // 10 log(3000 / 10): S:N in 3 kHz
        leaderSnEarlyDb_ = snDbEarly - 20.8;
        leaderSnFullDb_ = snDbPwr - 24.77;
        startRmtLeaderMeasure_ = now;
        priorFineOffset_ = 1000;
        return true;
    }
    priorFineOffset_ = offsetHz;
    ptr += 240;  // always one symbol when looking for the confirming detect
    leaderDetected_ = false;
    return false;
}

// ---- Mixer and filters ----------------------------------------------------

void Demodulator::mixNcoFilter(std::vector<std::int32_t>& samples, int& readPtr, double offsetHz) {
    if (samples.empty()) return;
    if (readPtr < 0 || static_cast<std::size_t>(readPtr) >= samples.size()) {
        readPtr = 0;
        samples.clear();
        return;
    }
    // NCO at 3000 + offset: mixes the signal down to 1500 Hz and inverts it.
    const double ncoFreq = 3000 + offsetHz;
    const double ncoPhaseInc = ncoFreq * k2Pi / 12000;
    std::vector<std::int32_t> mixed(samples.size() - static_cast<std::size_t>(readPtr));
    for (std::size_t i = 0; i < mixed.size(); ++i) {
        mixed[i] = vb::cint(samples[static_cast<std::size_t>(readPtr) + i] * std::cos(ncoPhase_));
        ncoPhase_ += ncoPhaseInc;
        if (ncoPhase_ > k2Pi) ncoPhase_ -= k2Pi;
    }
    readPtr = 0;
    samples.clear();
    fsMixFilter2000Hz(mixed);
}

void Demodulator::initializeMixedSamples() {
    priorMixed_.fill(0);
    filtered_.clear();
    mfsReadPtr_ = 30;  // filter delay
}

void Demodulator::clearAllMixedSamples() {
    filtered_.clear();
    priorMixed_.fill(0);
    mfsReadPtr_ = 0;
}

// FSMixFilter2000Hz: comb plus 23 resonators at 100 Hz spacing (bins 4-26),
// ~2000 Hz wide centred on 1500 Hz.  Its state persists for the object's
// lifetime (VB Static locals); only the prior samples are reset.
void Demodulator::fsMixFilter2000Hz(std::span<const std::int32_t> mixed) {
    constexpr double r = 0.9995;
    constexpr std::size_t n = 120;
    static const double rn = std::pow(r, static_cast<double>(n));
    static const double r2 = std::pow(r, 2.0);
    auto& s = mix_;
    std::vector<std::int32_t> out(mixed.size());
    for (std::size_t i = 0; i < mixed.size(); ++i) {
        if (i < n)
            s.zin = mixed[i] - rn * priorMixed_[i];
        else
            s.zin = mixed[i] - rn * mixed[i - n];
        s.zcomb = s.zin - s.zin2 * r2;
        s.zin2 = s.zin1;
        s.zin1 = s.zin;
        std::int32_t acc = 0;
        for (std::size_t j = 4; j <= 26; ++j) {
            s.zout0[j] = s.zcomb + s.coef[j] * s.zout1[j] - r2 * s.zout2[j];
            s.zout2[j] = s.zout1[j];
            s.zout1[j] = s.zout0[j];
            // Edge resonators scaled by 0.389; even bins added, odd subtracted.
            if (j == 4 || j == 26)
                acc = addRounded(acc, 0.389 * s.zout0[j]);
            else if (j % 2 == 0)
                acc = addRounded(acc, s.zout0[j]);
            else
                acc = addRounded(acc, -s.zout0[j]);
        }
        out[i] = vb::cint(acc * 0.00833333333);  // filter gain
    }
    if (mixed.size() >= n) {
        std::copy(mixed.end() - static_cast<std::ptrdiff_t>(n), mixed.end(), priorMixed_.begin());
    } else {
        const std::size_t keep = n - mixed.size();
        std::copy(priorMixed_.begin() + static_cast<std::ptrdiff_t>(mixed.size()), priorMixed_.end(),
                  priorMixed_.begin());
        std::copy(mixed.begin(), mixed.end(), priorMixed_.begin() + static_cast<std::ptrdiff_t>(keep));
    }
    filtered_.insert(filtered_.end(), out.begin(), out.end());
}

// Filter75Hz(True, n): comb plus 3 resonators at 50 Hz spacing (bins 29-31),
// ~75 Hz wide, over filtered samples from the read pointer.  Its only
// caller initialises it every time, so the prior samples are always zero.
std::vector<std::int32_t> Demodulator::filter75Hz(int samplesToFilter) {
    constexpr double r = 0.99995;
    constexpr int n = 240;
    static const double rn = std::pow(r, static_cast<double>(n));
    static const double r2 = std::pow(r, 2.0);
    static const std::array<double, 3> coef{2 * r * std::cos(2 * kPi * 29 / n), 2 * r * std::cos(2 * kPi * 30 / n),
                                            2 * r * std::cos(2 * kPi * 31 / n)};
    double zin = 0, zin1 = 0, zin2 = 0, zcomb = 0;
    std::array<double, 3> zout0{}, zout1{}, zout2{};
    std::vector<std::int32_t> out(static_cast<std::size_t>(std::max(samplesToFilter, 0)));
    const auto f = [&](int i) { return filtered_[static_cast<std::size_t>(mfsReadPtr_ + i)]; };
    for (int i = 0; i < samplesToFilter; ++i) {
        if (i < n)
            zin = f(i) - rn * 0.0;
        else
            zin = f(i) - rn * f(i - n);
        zcomb = zin - zin2 * r2;
        zin2 = zin1;
        zin1 = zin;
        std::int32_t acc = 0;
        for (std::size_t j = 0; j < 3; ++j) {
            zout0[j] = zcomb + coef[j] * zout1[j] - r2 * zout2[j];
            zout2[j] = zout1[j];
            zout1[j] = zout0[j];
            if (j == 0 || j == 2)
                acc = addRounded(acc, -(0.39811 * zout0[j]));
            else
                acc = addRounded(acc, zout0[j]);
        }
        out[static_cast<std::size_t>(i)] = vb::cint(acc * 0.0041);
    }
    return out;
}

// ---- Symbol framing and frame sync ---------------------------------------

// EnvelopeCorrelator: correlate one leader symbol with the 75 Hz filtered
// envelope at 360 offsets; the best offset if the correlation is strong.
int Demodulator::envelopeCorrelator() {
    if (filtered_.size() < static_cast<std::size_t>(mfsReadPtr_) + 720) return -1;
    const auto filtered75 = filter75Hz(720);
    double corMax = -1000000.0;
    double corMaxProduct = 0;
    int jAtMax = 0;
    for (int j = 0; j < 360; ++j) {
        double corSum = 0;
        for (int i = 0; i < 240; ++i) {
            const double product =
                intProduct(leaderTemplate_[static_cast<std::size_t>(i)], filtered75[static_cast<std::size_t>(120 + i + j)]);
            corSum += product;
            if (std::fabs(product) > corMaxProduct) corMaxProduct = std::fabs(product);
        }
        if (std::fabs(corSum) > corMax) {
            corMax = std::fabs(corSum);
            jAtMax = j;
        }
    }
    return corMax > 40 * corMaxProduct ? jAtMax : -1;
}

// Acquire2ToneLeaderSymbolFraming: envelope correlation, then the sample
// within +/-2 whose 1500 Hz phase is closest to 0 or pi.
bool Demodulator::acquireSymbolFraming() {
    const int localPtr = mfsReadPtr_ + envelopeCorrelator();
    if (localPtr < mfsReadPtr_) return false;
    double minAbsPhErr = 5000;
    int iAtMinErr = 0;
    for (int i = -2; i <= 2; ++i) {
        const auto b = goertzel(filtered_, localPtr + i, 240, 30);
        const double carPh = std::atan2(b.imag, b.real);
        const double absPhErr = std::fabs(carPh - vb::round(carPh / kPi) * kPi);
        if (absPhErr < minAbsPhErr) {
            minAbsPhErr = absPhErr;
            iAtMinErr = i;
        }
    }
    mfsReadPtr_ = localPtr + iAtMinErr;
    if (settings_.accumulateStats) ++stats_.leaderSyncs;
    return true;
}

// AcquireFrameSyncRSB: the sync symbol is the first leader symbol without a
// phase reversal from the one before it.
bool Demodulator::acquireFrameSync() {
    int localPtr = mfsReadPtr_;
    const int availableSymbols = static_cast<int>((static_cast<std::int64_t>(filtered_.size()) - mfsReadPtr_) / 240);
    if (availableSymbols < 3) return false;
    const auto phase = [&](int p) {
        const auto b = goertzel(filtered_, p, 240, 30);
        return std::atan2(b.imag, b.real);
    };
    const auto bound = [](double d) {
        if (d > kPi) return d - k2Pi;
        if (d < -kPi) return d + k2Pi;
        return d;
    };
    double phase1 = phase(localPtr);
    localPtr += 240;
    double phase2 = phase(localPtr);
    localPtr += 240;
    for (int i = 0; i <= availableSymbols - 3; ++i) {
        const double phase3 = phase(localPtr);
        const double diff12 = bound(phase1 - phase2);
        const double diff23 = bound(phase2 - phase3);
        if (std::fabs(diff12) > 0.6667 * kPi && std::fabs(diff23) < 0.3333 * kPi) {
            leaderRcvdMs_ = vb::cint((localPtr - 30) / 12.0);
            mfsReadPtr_ = localPtr + 240;  // first frame type symbol
            if (settings_.accumulateStats) ++stats_.frameSyncs;
            return true;
        }
        phase1 = phase2;
        phase2 = phase3;
        localPtr += 240;
    }
    mfsReadPtr_ = localPtr - 480;  // back up 2 symbols for the next attempt
    return false;
}

// ---- Frame type -----------------------------------------------------------

// DemodFrameType4FSK: tone powers of the 10 frame type symbols, 4 per symbol
// (1575, 1525, 1475, 1425 Hz after mixing).
bool Demodulator::demodFrameType4Fsk(int ptr, std::array<std::int32_t, 40>& toneMags) const {
    toneMags.fill(0);
    if (static_cast<std::int64_t>(filtered_.size()) - ptr < 2400) return false;
    for (std::size_t i = 0; i < 10; ++i) {
        toneMags[4 * i] = vb::cint(power(goertzel(filtered_, ptr, 240, 1575.0 / 50)));
        toneMags[1 + 4 * i] = vb::cint(power(goertzel(filtered_, ptr, 240, 1525.0 / 50)));
        toneMags[2 + 4 * i] = vb::cint(power(goertzel(filtered_, ptr, 240, 1475.0 / 50)));
        toneMags[3 + 4 * i] = vb::cint(power(goertzel(filtered_, ptr, 240, 1425.0 / 50)));
        ptr += 240;
    }
    return true;
}

namespace {

// ComputeDecodeDistance: 0 when every symbol's energy is in the expected
// tone, 1 when none is.
double decodeDistance(int tonePtr, std::span<const std::int32_t, 40> toneMags, std::uint8_t frameType,
                      std::uint8_t id) {
    double distance = 0;
    unsigned mask = 0xC0;
    for (int j = 0; j < 5; ++j) {
        const auto base = static_cast<std::size_t>(tonePtr + 4 * j);
        // Int32 sum upstream (which would throw past Int32).
        std::int64_t sum = 0;
        for (std::size_t k = 0; k < 4; ++k) sum += toneMags[base + k];
        if (sum == 0) sum = 1;
        const unsigned toneIndex = j < 4 ? ((static_cast<unsigned>(frameType ^ id) & mask) >> (6 - 2 * j))
                                         : computeTypeParity(frameType);
        distance += 1 - static_cast<double>(toneMags[base + toneIndex]) / static_cast<double>(sum);
        mask >>= 2;
    }
    return distance / 5;
}

bool isCritical(int type) { return (type >= 0xE0 && type <= 0xFF) || type == 0x23 || type == 0x2C || type == 0x29; }

}  // namespace

// MinimalDistanceFrameType: the valid type closest to the received tones,
// for the first byte (ID 0) and the second (XOR session ID), with the
// acceptance rules for FEC/unconnected, pending and connected states, plus
// the three classic fixes PORTING.md lists as adopted.
FrameTypeDecision minimalDistanceFrameType(std::span<const std::int32_t, 40> toneMags,
                                           const FrameTypeContext& context) {
    // Acquire4FSKFrameType's choice of session ID.
    const std::uint8_t sessionId = context.pending     ? context.pendingSessionId
                                   : context.connected ? context.sessionId
                                                       : std::uint8_t{0xFF};
    double minDistance1 = 5, minDistance2 = 5, minDistance3 = 5;
    int iAtMin1 = 0, iAtMin2 = 0, iAtMin3 = 0;
    const auto valid = context.issOrIdle ? validIssFrameTypes() : validFrameTypes();
    for (const std::uint8_t type : valid) {
        // Adopted fix (2026-10-27): awaiting the ConAck, no data frame can arrive.
        if (context.awaitingConAck && isDataFrame(type)) continue;
        const double distance1 = decodeDistance(0, toneMags, type, 0x00);
        const double distance2 = decodeDistance(20, toneMags, type, sessionId);
        const double distance3 =
            decodeDistance(20, toneMags, type, context.pending ? std::uint8_t{0xFF} : context.lastArqSessionId);
        if (distance1 < minDistance1) {
            minDistance1 = distance1;
            iAtMin1 = type;
        }
        if (distance2 < minDistance2) {
            minDistance2 = distance2;
            iAtMin2 = type;
        }
        if (distance3 < minDistance3) {
            minDistance3 = distance3;
            iAtMin3 = type;
        }
    }
    // Every decision carries the minimum distances for the debug log, and
    // `rule` is the N of upstream's "[Frame Type OK]N" line.
    const auto withDistances = [&](FrameTypeDecision d) {
        d.typeAtMin = {iAtMin1, iAtMin2, iAtMin3};
        d.minDistance = {minDistance1, minDistance2, minDistance3};
        return d;
    };
    const auto good = [&](int type, int rule) { return withDistances({type, true, -1, rule}); };
    const auto plain = [&](int type, int rule) { return withDistances({type, false, -1, rule}); };
    const FrameTypeDecision none = withDistances({});

    if (sessionId == 0xFF) {
        // DISC from the previous session (its END was missed).
        if (iAtMin1 == 0x29 && iAtMin3 == 0x29 && (minDistance1 < 0.3 || minDistance3 < 0.3)) return plain(iAtMin1, 1);
        if (iAtMin1 == iAtMin2 && (minDistance1 < 0.4 || minDistance2 < 0.4)) {
            return good(iAtMin1, 2);
        }
        if (minDistance1 < 0.4 && minDistance1 < minDistance2 && isDataFrame(static_cast<std::uint8_t>(iAtMin1)))
            return plain(iAtMin1, 3);
        if (minDistance2 < 0.4 && minDistance2 < minDistance1 && isDataFrame(static_cast<std::uint8_t>(iAtMin2)))
            return plain(iAtMin2, 4);
        return none;
    }
    if (context.pending) {
        if (iAtMin1 == iAtMin2) {
            if (minDistance1 < 0.4 || minDistance2 < 0.4) {
                return good(iAtMin1, 5);
            }
            return none;
        }
        if (iAtMin1 == iAtMin3) {  // a repeated ConReq (the ISS missed our ConAck)
            if (iAtMin1 >= 0x31 && iAtMin1 <= 0x38 && (minDistance1 < 0.4 || minDistance3 < 0.4)) {
                return good(iAtMin1, 6);
            }
            return none;
        }
        // Adopted fixes: compare the two minimum distances (2026-10-18; 1.0.2.9
        // used the last candidate's), and one disagreeing copy cannot give
        // ConRejBusy/ConRejBW (2026-10-26).
        const auto conRej = [](int type) { return type == 0x2D || type == 0x2E; };
        if (minDistance1 < minDistance2 && minDistance1 < 0.3 && !conRej(iAtMin1)) return plain(iAtMin1, 7);
        if (minDistance2 < minDistance1 && minDistance2 < 0.3 && !conRej(iAtMin2)) return plain(iAtMin2, 8);
        return none;
    }
    if (context.connected) {
        const auto decide = [&]() -> FrameTypeDecision {
            if (iAtMin1 == iAtMin2) {
                const bool critical = isCritical(iAtMin1);
                const double limit = critical ? 0.35 : 0.4;  // tighter for ACK, BREAK, END, DISC
                if (minDistance1 < limit || minDistance2 < limit) {
                    return good(iAtMin1, critical ? 9 : 10);
                }
                return none;
            }
            // Adopted fix (2026-10-18): the two minimum distances, not the last
            // candidate's.
            if (minDistance1 < minDistance2 && minDistance1 < 0.3 && !isCritical(iAtMin1)) {
                return good(iAtMin1, 11);
            }
            if (minDistance2 < minDistance1 && minDistance2 < 0.3 && !isCritical(iAtMin2)) {
                return good(iAtMin2, 12);
            }
            return none;
        };
        auto decision = decide();
        decision.connectedDistance = 0.5 * (minDistance1 + minDistance2);
        return decision;
    }
    return none;
}

int Demodulator::acquireFrameType(const FrameTypeContext& context, double offsetHz) {
    if (static_cast<std::int64_t>(filtered_.size()) - mfsReadPtr_ < 240 * 10) return -2;
    std::array<std::int32_t, 40> toneMags{};
    if (!demodFrameType4Fsk(mfsReadPtr_, toneMags)) {
        lastFrameTypeDecision_.reset();
        if (const int q = plot4Fsk(toneMags); q >= 0) lastRcvdFrameQuality_ = q;
        mfsReadPtr_ += 240 * 10;
        return -1;
    }
    rmtLeaderMeasureMs_ = vb::cint(
        std::chrono::duration<double, std::milli>(clock_() - startRmtLeaderMeasure_).count());
    const auto decision = minimalDistanceFrameType(toneMags, context);
    lastFrameTypeDecision_ = decision;
    if (decision.connectedDistance >= 0 && settings_.accumulateStats) {
        stats_.avgDecodeDistance = (stats_.avgDecodeDistance * stats_.decodeDistanceCount + decision.connectedDistance) /
                                   (stats_.decodeDistanceCount + 1);
        ++stats_.decodeDistanceCount;
    }
    if (decision.refreshesTuning) {
        offsetLastGoodDecode_ = offsetHz;
        lastGoodFrameTypeDecode_ = clock_();
    }
    const int type = decision.frameType;
    if (type >= 0 && isShortControlFrame(static_cast<std::uint8_t>(type))) {
        if (const int q = plot4Fsk(toneMags); q >= 0) lastRcvdFrameQuality_ = q;
    }
    if (settings_.accumulateStats) ++(type > 0 ? stats_.goodFrameTypes : stats_.failedFrameTypes);
    mfsReadPtr_ += 240 * 10;
    return type;
}

}  // namespace ardop::core
