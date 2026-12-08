// Port of FFT.FourierTransform, BusyDetector.vb (BusyDetect3, SortSignals2,
// ClearBusy) and the DSP of Main.UpdateBusyDetector (ARDOP_Win 1.0.2.9).
//
// FFT.vb's FourierTransform is Murphy McCauley's VB FFT Release 2-B (1999),
// based on Don Cross's fourier.pas, adapted in ARDOP by Rick Muething, KN6KB
// (credited in THIRD_PARTY_NOTICES.md, as ARDOP_Win's Acknowledgments do).

#include "ardop/core/busy_detector.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

int bitsNeeded(int powerOfTwo) noexcept {  // NumberOfBitsNeeded
    for (int i = 0; i <= 16; ++i)
        if ((powerOfTwo & (1 << i)) != 0) return i;
    return 0;
}

int reverseBits(int index, int numBits) noexcept {
    int rev = 0;
    for (int i = 0; i < numBits; ++i) {
        rev = (rev * 2) | (index & 1);
        index /= 2;
    }
    return rev;
}

// SortSignals2: the mean of the `numBins` strongest bins in [start, stop] and
// of the rest.  Upstream divides the rest by (stop - start - numBins - 1),
// two fewer than it sums; kept.
void sortSignals(std::span<const double> mags, int start, int stop, int numBins, double& signalPerBin,
                 double& baselinePerBin) {
    std::vector<double> sorted(mags.begin() + start, mags.begin() + stop + 1);
    std::sort(sorted.begin(), sorted.end());
    double sum1 = 0, sum2 = 0;
    const auto len = static_cast<int>(sorted.size());
    for (int i = len - 1; i >= 0; --i) {
        if (i >= len - numBins)
            sum1 += sorted[static_cast<std::size_t>(i)];
        else
            sum2 += sorted[static_cast<std::size_t>(i)];
    }
    signalPerBin = sum1 / numBins;
    baselinePerBin = sum2 / (stop - start - numBins - 1);
}

}  // namespace

void fourierTransform(int n, std::span<const double> realIn, std::span<const double> imagIn,
                      std::span<double> realOut, std::span<double> imagOut, bool inverse) noexcept {
    if (n < 2 || (n & (n - 1)) != 0) return;  // upstream logs "not a positive integer power of two"
    const auto size = static_cast<std::size_t>(n);
    if (realIn.size() < size || imagIn.size() < size || realOut.size() < size || imagOut.size() < size) return;
    const double angleNumerator = inverse ? -2.0 * std::numbers::pi : 2.0 * std::numbers::pi;
    const int numBits = bitsNeeded(n);
    for (int i = 0; i < n; ++i) {
        const auto j = static_cast<std::size_t>(reverseBits(i, numBits));
        realOut[j] = realIn[static_cast<std::size_t>(i)];
        imagOut[j] = imagIn[static_cast<std::size_t>(i)];
    }
    int blockEnd = 1;
    for (int blockSize = 2; blockSize <= n; blockSize *= 2) {
        const double deltaAngle = angleNumerator / blockSize;
        double alpha = std::sin(0.5 * deltaAngle);
        alpha = 2.0 * alpha * alpha;
        const double beta = std::sin(deltaAngle);
        for (int i = 0; i < n; i += blockSize) {
            double ar = 1.0, ai = 0.0;
            for (int m = 0, j = i; m < blockEnd; ++m, ++j) {
                const auto uj = static_cast<std::size_t>(j);
                const auto uk = static_cast<std::size_t>(j + blockEnd);
                const double tr = ar * realOut[uk] - ai * imagOut[uk];
                const double ti = ai * realOut[uk] + ar * imagOut[uk];
                realOut[uk] = realOut[uj] - tr;
                imagOut[uk] = imagOut[uj] - ti;
                realOut[uj] = realOut[uj] + tr;
                imagOut[uj] = imagOut[uj] + ti;
                const double deltaAr = alpha * ar + beta * ai;
                ai = ai - (alpha * ai - beta * ar);
                ar = ar - deltaAr;
            }
        }
        blockEnd = blockSize;
    }
    if (inverse)
        for (std::size_t i = 0; i < size; ++i) {
            realOut[i] = realOut[i] / n;
            imagOut[i] = imagOut[i] / n;
        }
}

std::optional<BusySpectrum::Bins> BusySpectrum::feed(std::span<const std::int16_t> samples) {
    for (const auto s : samples) {
        i_[static_cast<std::size_t>(ptr_++)] = s;
        if (ptr_ > 1023) break;
    }
    if (ptr_ < 1024) return std::nullopt;
    ptr_ = 0;
    fourierTransform(1024, i_, q_, re_, im_);
    Bins bins{};
    for (std::size_t i = 0; i < bins.size(); ++i) bins[i] = re_[i + 25] * re_[i + 25] + im_[i + 25] * im_[i + 25];
    return bins;
}

TuneLines busyTuneLines(int bandwidthHz, int tuningRangeHz) noexcept {
    // ExtractARQBandwidth() \ 2 is an integer division upstream.
    const int delta = vb::cint((bandwidthHz / 2 + tuningRangeHz) / 11.719);  // NOLINT(bugprone-integer-division)
    return {std::max(103 - delta, 3), std::min(103 + delta, 203)};
}

BusyDetector::BusyDetector(Clock clock) : clock_(std::move(clock)) {
    const auto t = now();
    lastBusyTrip_ = t - kHold;
    priorLastBusyTrip_ = lastBusyTrip_;
    lastTrip_ = lastBusyTrip_;
    lastBusyClear_ = t;
}

bool BusyDetector::detect(std::span<const double, BusySpectrum::kBins> bins, TuneLines lines, int bandwidthHz,
                          int busyDet) {
    constexpr double slowAlpha = 0.2;
    constexpr int narrow = 8;  // 8 x 11.72 Hz, about 94 Hz
    const int start = lines.low, stop = lines.high;
    const auto wide = static_cast<int>(vb::round((stop - start) * 0.66));
    double signal = 0, baseline = 0;

    sortSignals(bins, start, stop, narrow, signal, baseline);
    if (lastStart_ == start && lastStop_ == stop) {
        avgStoNNarrow_ = (1 - slowAlpha) * avgStoNNarrow_ + slowAlpha * signal / baseline;
    } else {  // a bandwidth change restarts the narrow average
        avgStoNNarrow_ = signal / baseline;
        lastStart_ = start;
        lastStop_ = stop;
    }
    // Upstream tests the tune lines again after the narrow branch has just
    // updated them, so after a change the wide average is filtered, not
    // restarted.  Kept.
    sortSignals(bins, start, stop, wide, signal, baseline);
    if (lastStart_ == start && lastStop_ == stop) {
        avgStoNWide_ = (1 - slowAlpha) * avgStoNWide_ + slowAlpha * signal / baseline;
    } else {
        avgStoNWide_ = signal / baseline;
        lastStart_ = start;
        lastStop_ = stop;
    }

    const double level = static_cast<double>(busyDet) * busyDet * busyDet * busyDet;  // MCB.BusyDet ^ 4
    switch (bandwidthHz) {
        case 200: case 500:
            busy_ = avgStoNNarrow_ > (3 + 0.008 * level) || avgStoNWide_ > (5 + 0.02 * level);
            break;
        case 1000: case 2000:
            busy_ = avgStoNNarrow_ > (3 + 0.008 * level) || avgStoNWide_ > (5 + 0.016 * level);
            break;
        default: break;  // no Case matches: the last decision stands
    }

    // Three adjacent decisions are needed either way, so one nuisance trip
    // is skipped; busy is held for 5 s after the last trip.
    if (busy_) {
        ++busyOnCount_;
        busyOffCount_ = 0;
        if (busyOnCount_ >= 3) lastTrip_ = now();
    } else {
        busyOnCount_ = 0;
        ++busyOffCount_;
    }
    if (!lastBusy_ && busyOnCount_ >= 3) {
        priorLastBusyTrip_ = lastBusyTrip_;  // for BUSYBLOCKING
        lastBusyTrip_ = now();
        lastBusy_ = true;
    } else if (lastBusy_ && now() - lastTrip_ > kHold && busyOffCount_ >= 3) {
        lastBusyClear_ = now();
        lastBusy_ = false;
    }
    return lastBusy_;
}

void BusyDetector::clear() {
    const auto t = now();
    lastBusyTrip_ = t;
    priorLastBusyTrip_ = t;
    lastBusyClear_ = t + std::chrono::milliseconds(610);  // so the protocol's busy-clear test passes
    lastTrip_ = t - kHold;                                // clears the hold at once
    lastBusy_ = false;
    busyOnCount_ = 0;
    busyOffCount_ = 0;
    lastStart_ = 0;
    lastStop_ = 0;
}

}  // namespace ardop::core
