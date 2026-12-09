// Port of the PSK and 16QAM frame bodies in DemodulateDecode12K.vb
// (ARDOP_Win 1.0.2.9): DemodPSK, Demod16QAM, Demod1CarPSK, Demod1Car16QAM,
// Track1CarPSK, CorrectPhaseForTuningOffset, DecodePSKData,
// Decode16QAMData (with their memory ARQ), Decode1CarPSK, Decode1Car16QAM,
// and Main.UpdatePhaseConstellation's quality.  Deviations are in
// docs/PORTING.md.

#include <algorithm>
#include <cmath>
#include <numbers>

#include "ardop/core/crc.hpp"
#include "ardop/core/demodulator.hpp"
#include "ardop/core/frame_decoder.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

constexpr double kPi = std::numbers::pi;
constexpr double k2Pi = 2 * kPi;  // dbl2Pi
constexpr int kSamplesPerSymbol = 120;  // every PSK and 16QAM frame is 100 baud

double power(GoertzelBin b) noexcept { return b.real * b.real + b.imag * b.imag; }  // re ^ 2 + im ^ 2

// ComputeAng1_Ang2: the difference wrapped into -3142 .. 3142 milliradians.
std::int32_t angleDifference(std::int32_t a1, std::int32_t a2) noexcept {
    std::int32_t diff = a1 - a2;
    if (diff < -3142)
        diff += 6284;
    else if (diff > 3142)
        diff -= 6284;
    return diff;
}

std::int16_t wrapPhase(std::int16_t p) noexcept {
    if (p > 3142) return static_cast<std::int16_t>(p - 6284);
    if (p < -3142) return static_cast<std::int16_t>(p + 6284);
    return p;
}

// WeightedAngleAvg.
std::int16_t weightedAngleAvg(std::int16_t ang1, std::int16_t ang2, std::int16_t mag1, std::int16_t mag2) noexcept {
    const double x = std::cos(ang1 / 1000.0) * mag1 + std::cos(ang2 / 1000.0) * mag2;
    const double y = std::sin(ang1 / 1000.0) * mag1 + std::sin(ang2 / 1000.0) * mag2;
    return vb::cshort(1000 * std::atan2(y, x));
}

// WeightedMagnitudeAvg (with upstream's 2026-07-15 guards, already in 1.0.2.9).
std::int16_t weightedMagnitudeAvg(std::int16_t mag1, std::int16_t mag2) noexcept {
    if (mag1 < 0 || mag2 < 0) return 0;
    const double denominator = static_cast<double>(mag1) + static_cast<double>(mag2);
    if (denominator <= 0) return 0;
    double magnitude = (static_cast<double>(mag1) * mag1 + static_cast<double>(mag2) * mag2) / denominator;
    if (std::isnan(magnitude) || std::isinf(magnitude)) return 0;
    magnitude = std::max(0.0, std::min(32767.0, magnitude));
    return vb::cshort(magnitude);
}

// The 4PSK decision: 2 bits per phase.
int phase4(std::int16_t p) noexcept {
    if (p < 786 && p > -786) return 0;
    if (p >= 786 && p < 2356) return 1;
    if (p >= 2356 || p <= -2356) return 2;
    return 3;
}

// The 8PSK (and 16QAM angle) decision: 3 bits per phase, upstream's
// boundaries kept exactly (they are not symmetric).
int phase8(std::int16_t p) noexcept {
    if (p < 393 && p > -393) return 0;
    if (p >= 393 && p < 1179) return 1;
    if (p >= 1179 && p < 1965) return 2;
    if (p >= 1965 && p < 2751) return 3;
    if (p >= 2751 || p < -2751) return 4;
    if (p >= -2751 && p < -1965) return 5;
    if (p >= -1965 && p <= -1179) return 6;
    return 7;
}

enum class CarrierResult { pass, fail, threw };

// The common tail of Decode1CarPSK and Decode1Car16QAM: CRC, else RS then
// CRC; the byte count selects the data.  Upstream's Array.Copy throws when
// the count is longer than the block (only after a false CRC match).
// `confirm`: a CRC that checks is trusted only if the RS parity agrees, and
// no count may exceed the data (confirmCrcWithParity, plan 05 item 16; off
// as upstream by default).
CarrierResult checkCarrier(std::span<const std::uint8_t> raw, int rsLen, std::uint8_t frameType,
                           const ReedSolomon8& rs, bool confirm, std::vector<std::uint8_t>& out) {
    const auto finish = [&](std::span<const std::uint8_t> noRs) {
        const std::size_t count = noRs[0];
        if (confirm && count + 3 > noRs.size()) return CarrierResult::fail;
        if (count > noRs.size() - 1) return CarrierResult::threw;
        out.assign(noRs.begin() + 1, noRs.begin() + 1 + static_cast<std::ptrdiff_t>(count));
        return CarrierResult::pass;
    };
    const auto noRs = raw.first(raw.size() - static_cast<std::size_t>(rsLen));
    if (checkCrc16FrameType(noRs, frameType)) {
        if (!confirm) return finish(noRs);
        const auto confirmed = confirmCrcWithParity(raw, noRs.size(), rs, frameType);
        return confirmed ? finish(*confirmed) : CarrierResult::fail;
    }
    const auto decoded = rs.decode(raw);
    if (decoded.data.size() < 2) return CarrierResult::fail;
    if (checkCrc16FrameType(decoded.data, frameType)) return finish(decoded.data);
    return CarrierResult::fail;
}

// Decode1CarPSK.  `raw` is DecodePSKData's bytRawData, shared by every
// carrier and pass of one call.
CarrierResult decode1CarPsk(std::span<const std::int16_t> phases, Modulation mod, std::vector<std::uint8_t>& raw,
                            int rsLen, std::uint8_t frameType, const ReedSolomon8& rs, bool confirm,
                            std::vector<std::uint8_t>& out) {
    for (std::size_t j = 0; j < raw.size(); ++j) {
        if (mod == Modulation::PSK4) {
            unsigned b = 0;
            for (std::size_t k = 0; k < 4; ++k) b = ((b << 2) & 0xFF) + static_cast<unsigned>(phase4(phases[4 * j + k]));
            raw[j] = static_cast<std::uint8_t>(b);
        } else if ((j + 1) % 3 == 0) {  // 8PSK: 8 phases give 3 bytes
            std::int32_t bits24 = 0;
            for (int k = 0; k < 8; ++k)
                bits24 += phase8(phases[((j - 2) / 3) * 8 + static_cast<std::size_t>(k)]) << (21 - 3 * k);
            raw[j - 2] = static_cast<std::uint8_t>((bits24 & 0xFF0000) >> 16);
            raw[j - 1] = static_cast<std::uint8_t>((bits24 & 0xFF00) >> 8);
            raw[j] = static_cast<std::uint8_t>(bits24 & 0xFF);
        }
    }
    return checkCarrier(raw, rsLen, frameType, rs, confirm, out);
}

// Decode1Car16QAM: the 8PSK angle plus an inner/outer ring decision against
// a threshold that tracks the magnitudes.
CarrierResult decode1Car16Qam(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags,
                              std::int16_t ref, std::vector<std::uint8_t>& raw, int rsLen, std::uint8_t frameType,
                              const ReedSolomon8& rs, bool confirm, std::vector<std::uint8_t>& out) {
    constexpr double alpha = 0.1;
    double tracking = 0.75 * ref;
    std::int16_t threshold = vb::cshort(tracking);
    for (std::size_t j = 0; j < raw.size(); ++j) {
        for (std::size_t k = 0; k < 2; ++k) {
            const std::size_t p = j * 2 + k;
            int data = phase8(phases[p]);
            if (mags[p] < threshold) {
                data += 8;  // inner ring
                tracking = ((1 - alpha) * tracking) + (alpha * 1.5 * mags[p]);
            } else {
                tracking = ((1 - alpha) * tracking) + (alpha * 0.75 * mags[p]);
            }
            threshold = vb::cshort(tracking);
            raw[j] = static_cast<std::uint8_t>(k == 0 ? data << 4 : raw[j] + data);
        }
    }
    return checkCarrier(raw, rsLen, frameType, rs, confirm, out);
}

}  // namespace

std::vector<double> hanningWindow(int n) {
    std::vector<double> window(static_cast<std::size_t>(std::max(n, 0)));
    const double angle = 2 * kPi / (n - 1);
    for (int i = 0; i < n; ++i) window[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(i * angle);
    return window;
}

int phaseQuality(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags,
                 Modulation modulation) noexcept {
    return std::max(0, detail::phaseQualityOrMissing(phases, mags, modulation));
}

// Main.UpdatePhaseConstellation, less the plot.
int detail::phaseQualityOrMissing(std::span<const std::int16_t> phases, std::span<const std::int16_t> mags,
                                  Modulation modulation) noexcept {
    if (phases.size() <= 1 || phases.size() != mags.size()) return -1;
    const bool qam = modulation == Modulation::QAM16;
    // CInt(strMod.Substring(0, 1)): "16QAM" gives 1.
    int pskPhase = modulation == Modulation::PSK4 ? 4 : modulation == Modulation::PSK8 ? 8 : qam ? 1 : 4;
    if (!qam && pskPhase != 4 && pskPhase != 8) return -1;
    double magMax = 0;
    for (std::size_t j = 1; j < mags.size(); ++j) {
        if (mags[j] < 0) return -1;
        magMax = std::max(magMax, static_cast<double>(mags[j]));
    }
    if (magMax <= 0) return -1;
    double phaseStep = 2 * kPi / pskPhase;
    double avgInner = 0, avgOuter = 0;
    std::int32_t nInner = 0, nOuter = 0;
    if (qam) {
        pskPhase = 8;
        phaseStep = 2 * kPi / pskPhase;
        for (std::size_t k = 1; k < mags.size(); ++k) {
            if (mags[k] < 0.75 * magMax) {
                avgInner += mags[k];
                ++nInner;
            } else {
                avgOuter += mags[k];
                ++nOuter;
            }
        }
        if (nInner == 0 || nOuter == 0) return -1;
        avgInner /= nInner;
        avgOuter /= nOuter;
        if (avgInner <= 0 || avgOuter <= 0) return -1;
    }
    double errInner = 0, errOuter = 0, phaseErrorSum = 0;
    for (std::size_t i = 1; i < phases.size(); ++i) {
        const double nearest = vb::round(0.001 * phases[i] / phaseStep);
        if (mags[i] > (avgInner + avgOuter) / 2)
            errOuter += std::abs(avgOuter - mags[i]);
        else
            errInner += std::abs(avgInner - mags[i]);
        phaseErrorSum += std::abs((0.001 * phases[i]) - nearest * phaseStep);
    }
    const auto symbols = static_cast<double>(phases.size() - 1);
    if (qam)
        return vb::cint(std::max(0.0, (1 - (errInner / (nInner * avgInner) + errOuter / (nOuter * avgOuter))) *
                                          (100 - 200 * (phaseErrorSum / symbols) / phaseStep)));
    return std::max(0, vb::cint(100 - 200 * (phaseErrorSum / symbols) / phaseStep));
}

void correctPhaseForTuningOffset(std::span<std::int16_t> phases, Modulation modulation,
                                 bool rampTestCountsSymbols) noexcept {
    int mode = 0;
    if (modulation == Modulation::PSK8 || modulation == Modulation::QAM16)
        mode = 8;
    else if (modulation == Modulation::PSK4)
        mode = 4;
    else
        return;  // upstream logs "unknown strMod"
    const int margin = 2793 / mode;  // +/-40 degrees for 4PSK, +/-20 for 8PSK and 16QAM
    const int increment = 6284 / mode;
    const auto len = static_cast<std::int32_t>(phases.size());
    std::int32_t count = 0, countBegin = 0, countEnd = 0, acc = 0, accBegin = 0, accEnd = 0;
    for (std::int32_t i = 0; i < len; ++i) {
        const auto test = static_cast<std::int32_t>(vb::round(static_cast<double>(phases[static_cast<std::size_t>(i)]) /
                                                              increment));
        const std::int32_t offset = phases[static_cast<std::size_t>(i)] - test * increment;
        if (offset >= -margin && offset <= margin) {
            ++count;
            acc += offset;
            if (i <= len / 4) {
                ++countBegin;
                accBegin += offset;
            } else if (i >= (3 * len) / 4) {
                ++countEnd;
                accEnd += offset;
            }
        }
    }
    const auto average = [](std::int32_t sum, std::int32_t n) {
        return n > 0 ? static_cast<std::int32_t>(vb::round(static_cast<double>(sum) / n)) : 0;
    };
    const std::int32_t avg = average(acc, count), avgBegin = average(accBegin, countBegin),
                       avgEnd = average(accEnd, countEnd);
    // 1.0.2.9 tests the signed sum of the leading offsets, so a negative drift
    // is never ramp-corrected; upstream's 2026-10-10 fix tests their count.
    const std::int32_t beginTest = rampTestCountsSymbols ? countBegin : accBegin;
    if (beginTest > len / 8 && countEnd > len / 8) {
        for (std::int32_t i = 0; i < len; ++i) {
            auto& p = phases[static_cast<std::size_t>(i)];
            p = wrapPhase(vb::cshort(p - ((static_cast<double>(avgBegin * (len - i)) / len) +
                                          (static_cast<double>(avgEnd * i) / len))));
        }
    } else if (count > len / 2) {
        for (auto& p : phases) p = wrapPhase(static_cast<std::int16_t>(p - avg));
    }
}

// Track1CarPSK: a slow phase-offset tracker that moves the symbol pointer by
// one sample when the filtered offset drifts by a sample's worth of phase.
int Demodulator::track1CarPsk(int& ptr, int carFreq, Modulation mod, double unfilteredPhase, bool init) {
    constexpr double alpha = 0.3;
    auto& t = pskTrack_;
    if (init) {
        t.trackingPhase = unfilteredPhase;
        if (mod == Modulation::PSK8 || mod == Modulation::QAM16)
            t.modFactor = kPi / 4;
        else if (mod == Modulation::PSK4)
            t.modFactor = kPi / 2;
        t.radiansPerSample = carFreq * k2Pi / 12000;
        const double offset = unfilteredPhase - t.modFactor * vb::round(unfilteredPhase / t.modFactor);
        t.phaseAtLastTrack = offset;
        t.filteredPhaseOffset = offset;
        t.countAtLastTrack = 0;
        return 0;
    }
    ++t.countAtLastTrack;
    const double offset = unfilteredPhase - t.modFactor * vb::round(unfilteredPhase / t.modFactor);
    t.filteredPhaseOffset = (1 - alpha) * t.filteredPhaseOffset + alpha * offset;
    if ((t.filteredPhaseOffset - t.phaseAtLastTrack) > t.radiansPerSample) {
        t.filteredPhaseOffset = offset - t.radiansPerSample;
        t.phaseAtLastTrack = t.filteredPhaseOffset;
        --ptr;
        return -1;
    }
    if ((t.phaseAtLastTrack - t.filteredPhaseOffset) > t.radiansPerSample) {
        t.filteredPhaseOffset = offset + t.radiansPerSample;
        t.phaseAtLastTrack = t.filteredPhaseOffset;
        ++ptr;
        return +1;
    }
    return 0;
}

// Demod1CarPSK / Demod1Car16QAM (identical at 100 baud with no cyclic
// prefix, except that 16QAM also returns the reference magnitude).  Phases
// are differential, relative to the previous symbol.  Leaves the outputs
// untouched when the samples do not hold the reference plus numSymbols.
bool Demodulator::demod1CarPhase(int ptr, int carFreq, int numSymbols, Modulation mod,
                                 std::vector<std::int16_t>& phases, std::vector<std::int16_t>& mags,
                                 std::int16_t* refMag) {
    if (static_cast<std::int64_t>(filtered_.size()) - ptr <
        static_cast<std::int64_t>(kSamplesPerSymbol) + static_cast<std::int64_t>(kSamplesPerSymbol) * numSymbols)
        return false;  // upstream logs "Insufficient Samples"
    phases.resize(static_cast<std::size_t>(numSymbols));
    mags.resize(static_cast<std::size_t>(numSymbols));
    if (hanning_.size() != static_cast<std::size_t>(kSamplesPerSymbol)) hanning_ = hanningWindow(kSamplesPerSymbol);
    const double bin = carFreq / 100.0;
    const auto at = [&](int p) { return goertzelWindowed(filtered_, p, kSamplesPerSymbol, bin, hanning_); };

    GoertzelBin b = at(ptr);  // reference symbol
    const double refPhase = std::atan2(b.imag, b.real);
    if (refMag) *refMag = vb::cshort(std::sqrt(power(b)));
    track1CarPsk(ptr, carFreq, mod, refPhase, true);
    std::int32_t phase1 = vb::cshort(1000 * refPhase);
    ptr += kSamplesPerSymbol;

    for (std::size_t i = 0; i < static_cast<std::size_t>(numSymbols); ++i) {
        b = at(ptr);
        mags[i] = vb::cshort(std::sqrt(power(b)));
        std::int32_t phase0 = vb::cint(1000 * std::atan2(b.imag, b.real));
        phases[i] = static_cast<std::int16_t>(-angleDifference(phase0, phase1));
        if (track1CarPsk(ptr, carFreq, mod, std::atan2(b.imag, b.real), false) != 0) {
            b = at(ptr);  // re-measure at the adjusted pointer
            phase0 = vb::cint(1000 * std::atan2(b.imag, b.real));
        }
        phase1 = phase0;
        ptr += kSamplesPerSymbol;
    }
    correctPhaseForTuningOffset(phases, mod, settings_.phaseRampFix);
    return true;
}

// DemodPSK / Demod16QAM: every carrier from the read pointer, the highest
// frequency first (the lowest transmitted carrier after reverse-sideband
// mixing), 200 Hz apart.
Demodulator::PhaseSymbols Demodulator::demodPhaseFrame(const FrameParameters& info, int& quality) {
    const int numCar = info.numCarriers;
    int carFreq = numCar == 1 ? 1500 : 1400 + (numCar / 2) * 200;
    const int bytesPerCar = 1 + info.dataLength + 2 + info.rsLength;  // count, data, CRC, RS
    int perCar = 0;
    switch (info.modulation) {
        case Modulation::PSK4: perCar = bytesPerCar * 4; break;
        case Modulation::PSK8: perCar = bytesPerCar * 8 / 3; break;
        case Modulation::QAM16: perCar = bytesPerCar * 2; break;
        default: break;
    }
    PhaseSymbols s;
    const auto total = static_cast<std::size_t>(std::max(0, perCar * numCar));
    s.phases.assign(total, 0);
    s.mags.assign(total, 0);
    if (info.modulation == Modulation::QAM16) s.refMags.assign(static_cast<std::size_t>(numCar), 0);
    // Upstream's per-carrier buffers start with one element and keep the
    // previous carrier's values if a carrier is short of samples.
    std::vector<std::int16_t> carPhases(1, 0), carMags(1, 0);
    for (std::size_t i = 0; i < static_cast<std::size_t>(numCar); ++i) {
        std::int16_t* ref = s.refMags.empty() ? nullptr : &s.refMags[i];
        demod1CarPhase(mfsReadPtr_, carFreq, perCar, info.modulation, carPhases, carMags, ref);
        const std::size_t at = i * carPhases.size();
        if (at + carPhases.size() <= total) {
            std::copy(carPhases.begin(), carPhases.end(), s.phases.begin() + static_cast<std::ptrdiff_t>(at));
            std::copy(carMags.begin(), carMags.end(), s.mags.begin() + static_cast<std::ptrdiff_t>(at));
        }
        carFreq -= 200;
    }
    quality = plotPhase(s.phases, s.mags, info.modulation);
    return s;
}

// DecodePSKData / Decode16QAMData.  A carrier that passed is kept until the
// frame type changes; a carrier that failed is averaged with its earlier
// failures (weighted by magnitude) and tried again: analog memory ARQ.
// `threw` reports upstream's exception path (see checkCarrier).
bool Demodulator::decodePhaseData(std::uint8_t frameType, const FrameParameters& info, PhaseSymbols& symbols,
                                  std::vector<std::uint8_t>& data, bool& threw) {
    threw = false;
    const bool qam = info.modulation == Modulation::QAM16;
    auto& mem = qam ? qamMem_ : pskMem_;
    const auto numCar = static_cast<std::size_t>(info.numCarriers);
    if (numCar == 0 || numCar > 8) return false;
    const std::size_t total = symbols.phases.size();
    const std::size_t carLen = total / numCar;
    std::size_t rawLen = 0;
    switch (info.modulation) {
        case Modulation::PSK4: rawLen = (total / 4) / numCar; break;
        case Modulation::PSK8: rawLen = (total * 3 / 8) / numCar; break;
        case Modulation::QAM16: rawLen = (total / 2) / numCar; break;
        default: return false;
    }
    if (rawLen <= static_cast<std::size_t>(info.rsLength) + 2) return false;  // upstream: invalid array bounds
    std::vector<std::uint8_t> raw(rawLen, 0);
    std::vector<std::int16_t> carPhases(carLen), carMags(symbols.mags.size() / numCar);
    ReedSolomon8 rs;
    rs.setMaxCorrections(info.rsLength / 2);

    if (lastDataFrameType_ != frameType) {
        mem = {};
        lastDataFrameType_ = frameType;
        for (std::size_t c = 0; c < 8; ++c) {
            mem.phaseAvg[c].assign(carLen, 0);
            mem.magAvg[c].assign(carLen, 0);
        }
    }

    const auto decode = [&](std::size_t car, std::vector<std::uint8_t>& out) {
        const bool confirm = settings_.confirmCrcWithParity;
        return qam ? decode1Car16Qam(carPhases, carMags, symbols.refMags[car], raw, info.rsLength, frameType, rs,
                                     confirm, out)
                   : decode1CarPsk(carPhases, info.modulation, raw, info.rsLength, frameType, rs, confirm, out);
    };

    std::uint8_t mask = 0x80;
    for (std::size_t i = 0; i < numCar; ++i, mask = static_cast<std::uint8_t>(mask >> 1)) {
        if ((mask & mem.pass) != 0) continue;  // decoded on an earlier repeat
        std::copy_n(symbols.phases.begin() + static_cast<std::ptrdiff_t>(i * carLen), carLen, carPhases.begin());
        std::copy_n(symbols.mags.begin() + static_cast<std::ptrdiff_t>(i * carMags.size()), carMags.size(),
                    carMags.begin());
        auto& phaseAvg = mem.phaseAvg[i];
        auto& magAvg = mem.magAvg[i];
        if (phaseAvg.size() < carLen) phaseAvg.resize(carLen, 0);
        if (magAvg.size() < carLen) magAvg.resize(carLen, 0);

        std::vector<std::uint8_t> carData;
        auto result = decode(i, carData);
        if (result == CarrierResult::threw) {
            threw = true;
            return false;
        }
        if (result == CarrierResult::pass) {
            mem.corrected[i] = std::move(carData);
            mem.pass = static_cast<std::uint8_t>(mem.pass | mask);
            mem.sumCounts[i] = 0;
            continue;
        }
        if (mem.sumCounts[i] == 0) {  // first failure: start the averages
            for (std::size_t m = 0; m < carLen; ++m) {
                phaseAvg[m] = carPhases[m];
                magAvg[m] = carMags[m];
            }
            mem.sumCounts[i] = 1;
            continue;
        }
        const std::int32_t n = mem.sumCounts[i];
        for (std::size_t k = 0; k < carLen; ++k) {
            phaseAvg[k] = weightedAngleAvg(phaseAvg[k], carPhases[k], magAvg[k], carMags[k]);
            carPhases[k] = phaseAvg[k];
            if (qam) {
                // Upstream: CShort(avg * n + mag) / (n + 1), which overflows
                // Int16 for large sums (fixed upstream 2026-10-10); computed
                // in Double here, same value otherwise.
                magAvg[k] = vb::cshort((static_cast<double>(magAvg[k]) * n + carMags[k]) / (static_cast<double>(n) + 1));
                carMags[k] = magAvg[k];
            } else {
                magAvg[k] = weightedMagnitudeAvg(magAvg[k], carMags[k]);
            }
        }
        ++mem.sumCounts[i];
        result = decode(i, carData);
        if (result == CarrierResult::threw) {
            threw = true;
            return false;
        }
        if (result == CarrierResult::pass) {
            mem.corrected[i] = std::move(carData);
            mem.pass = static_cast<std::uint8_t>(mem.pass | mask);
        }
    }

    std::uint8_t target = 0;
    switch (numCar) {
        case 1: target = 0x80; break;
        case 2: target = 0xC0; break;
        case 4: target = 0xF0; break;
        case 8: target = 0xFF; break;
        default: return false;
    }
    if (mem.pass != target) return false;
    data.clear();
    for (std::size_t i = 0; i < numCar; ++i) data.insert(data.end(), mem.corrected[i].begin(), mem.corrected[i].end());
    return true;
}

}  // namespace ardop::core
