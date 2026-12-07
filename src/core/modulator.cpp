// Port of the modulators and transmit filters in EncodeModulate.vb.
// See modulator.hpp.  Expression order follows the VB so the doubles round
// the same way; no FMA contraction (cmake/ArdopCompilerOptions.cmake).

#include "ardop/core/modulator.hpp"

#include <cmath>
#include <numbers>

#include "ardop/core/frame_info.hpp"
#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

constexpr double kPi = std::numbers::pi;  // Math.PI
constexpr int kAmp = 26000;               // intAmp

// "Integer = Double" under Option Strict Off.
std::int32_t toInt(double x) noexcept { return vb::cint(x); }

struct CarrierLayout {
    int startIndex;
    double scale;
};

std::optional<CarrierLayout> pskLayout(int carriers) noexcept {
    switch (carriers) {
        case 1: return CarrierLayout{4, 1.0};   // 1500 Hz
        case 2: return CarrierLayout{3, 0.53};  // 1400, 1600 Hz
        case 4: return CarrierLayout{2, 0.29};  // 1200 .. 1800 Hz
        case 8: return CarrierLayout{0, 0.17};  // 800 .. 2200 Hz, skipping 1500
        default: return std::nullopt;
    }
}

Modulator::Filter filterForCarriers(int carriers) noexcept {
    switch (carriers) {
        case 1: return Modulator::Filter::Bw200;
        case 2: return Modulator::Filter::Bw500;
        case 4: return Modulator::Filter::Bw1000;
        default: return Modulator::Filter::Bw2000;
    }
}

constexpr std::size_t idx(int i) noexcept { return static_cast<std::size_t>(i); }

}  // namespace

Modulator::Modulator() {
    // Generate50BaudTwoToneLeaderTemplate: 1475 Hz minus 1525 Hz.
    for (int i = 0; i < 240; ++i) {
        const double t = i / 8.0 * 2 * kPi;
        leaderTemplate_[idx(i)] =
            toInt(kAmp * 0.55 * (std::sin((1500.0 - 25) / 1500 * t) - std::sin((1500.0 + 25) / 1500 * t)));
    }

    // GeneratePSKTemplates: 9 carriers, phases 0..3 (of 8), one 100 baud symbol.
    constexpr std::array<double, 9> pskFreq{800, 1000, 1200, 1400, 1500, 1600, 1800, 2000, 2200};
    for (std::size_t i = 0; i < 9; ++i) {
        const double inc = 2 * kPi * pskFreq[i] / 12000;
        for (int j = 0; j < 4; ++j) {
            double angle = 2 * kPi * j / 8;
            for (std::size_t k = 0; k < 120; ++k) {
                psk100_[i][idx(j)][k] = toInt(kAmp * std::sin(angle));
                angle += inc;
                if (angle >= 2 * kPi) angle -= 2 * kPi;
            }
        }
    }

    // GenerateFSKTemplates.  The factor 1.1 keeps the FSK peak just under the
    // two-tone peak.
    std::array<double, 20> fskFreq{1425, 1475, 1525, 1575, 600,  700,  800,  900,  1100, 1200,
                                   1300, 1400, 1600, 1700, 1800, 1900, 2100, 2200, 2300, 2400};
    for (std::size_t i = 0; i < 4; ++i) {
        const double inc = 2 * kPi * fskFreq[i] / 12000;
        double angle = 0;
        for (std::size_t k = 0; k < 240; ++k) {
            fsk50_[i][k] = toInt(kAmp * 1.1 * std::sin(angle));
            angle += inc;
            if (angle >= 2 * kPi) angle -= 2 * kPi;
        }
    }
    for (int i = 0; i < 4; ++i) {
        double angle = 0;
        for (std::size_t k = 0; k < 20; ++k) {
            fsk600_[idx(i)][k] = toInt(kAmp * 1.1 * std::sin(angle));
            angle += (2 * kPi / 12000) * (600 + i * 600);
            if (angle >= 2 * kPi) angle -= 2 * kPi;
        }
    }
    fskFreq[0] = 1350;  // 100 baud single carrier: 1350 .. 1650 Hz
    fskFreq[1] = 1450;
    fskFreq[2] = 1550;
    fskFreq[3] = 1650;
    for (std::size_t i = 0; i < 20; ++i) {
        const double inc = 2 * kPi * fskFreq[i] / 12000;
        double angle = 0;
        for (std::size_t k = 0; k < 120; ++k) {
            fsk100_[i][k] = toInt(kAmp * 1.1 * std::sin(angle));
            angle += inc;
            if (angle >= 2 * kPi) angle -= 2 * kPi;
        }
    }
}

Samples Modulator::leaderWithSync(int symbols) const {
    // GetTwoToneLeaderWithSync: alternating sign per symbol, the last symbol
    // inverted (the sync).
    Samples leader(static_cast<std::size_t>(240 * std::max(symbols, 0)));
    int sign = symbols % 2 == 1 ? -1 : 1;
    std::size_t ptr = 0;
    for (int i = 0; i < symbols; ++i) {
        const int s = i != symbols - 1 ? sign : -sign;
        for (std::size_t j = 0; j < 240; ++j) leader[ptr++] = s * leaderTemplate_[j];
        sign = -sign;
    }
    return leader;
}

void Modulator::appendFrameType(Samples& out, std::size_t& ptr, std::span<const std::uint8_t> encoded) const {
    // 10 symbols at 50 baud: 4 per byte plus a parity symbol, which is the
    // parity of the frame type byte both times.
    for (int j = 0; j < 2; ++j) {
        unsigned mask = 0xC0;
        for (int k = 0; k < 5; ++k) {
            const unsigned sym = k < 4 ? (mask & encoded[idx(j)]) >> (2 * (3 - k)) : computeTypeParity(encoded[0]);
            const int sign = (5 * j + k) % 2 == 0 ? 1 : -1;
            for (std::size_t n = 0; n < 240; ++n) out[ptr + n] = sign * fsk50_[sym][n];
            ptr += 240;
            mask >>= 2;
        }
    }
}

void Modulator::addTrailer(Samples& samples, int trailerMs) const {
    const int symbols = 1 + trailerMs / 10;  // 1 + MCB.TrailerLength \ 10
    for (int i = 0; i < symbols; ++i) samples.insert(samples.end(), psk100_[4][0].begin(), psk100_[4][0].end());
}

Samples Modulator::transmitFilter(Filter filter, Samples in, int trailerMs) const {
    addTrailer(in, trailerMs);

    // Frequency-sampling filter: a comb (N = 120) feeding resonators at
    // 100 Hz bins around 1500 Hz, alternating in sign, with tapered edges.
    int first = 0;
    int last = 0;
    switch (filter) {
        case Filter::Bw200: first = 14; last = 16; break;
        case Filter::Bw500: first = 12; last = 18; break;
        case Filter::Bw1000: first = 10; last = 20; break;
        case Filter::Bw2000: first = 5; last = 25; break;
    }
    const double r = 0.9995;
    const int n = 120;
    const double rn = std::pow(r, n);
    const double r2 = std::pow(r, 2);
    const int filLen = n / 2;
    std::array<double, 26> coef{};
    for (int j = first; j <= last; ++j) coef[idx(j)] = 2 * r * std::cos(2 * kPi * j / n);

    const auto len = static_cast<int>(in.size());
    Samples out(in.size(), 0);
    double zin1 = 0;
    double zin2 = 0;
    std::array<double, 26> z0{};
    std::array<double, 26> z1{};
    std::array<double, 26> z2{};
    for (int i = 0; i < len + filLen; ++i) {
        double zin;
        if (i < n) zin = in[idx(i)];
        else if (i < len) zin = in[idx(i)] - rn * in[idx(i - n)];
        else zin = -rn * in[idx(i - n)];
        const double zcomb = zin - zin2 * r2;
        zin2 = zin1;
        zin1 = zin;

        std::int32_t* o = i >= filLen ? &out[idx(i - filLen)] : nullptr;
        for (int j = first; j <= last; ++j) {
            const auto uj = idx(j);
            z0[uj] = zcomb + coef[uj] * z1[uj] - r2 * z2[uj];
            z2[uj] = z1[uj];
            z1[uj] = z0[uj];
            if (!o) continue;
            const double z = z0[uj];
            switch (filter) {
                case Filter::Bw200:
                    *o = (j == 14 || j == 16) ? toInt(*o + 0.7389 * z) : toInt(*o - z);
                    break;
                case Filter::Bw500:
                    if (j == 12 || j == 18) *o = toInt(*o + 0.10601 * z);
                    else if (j == 13 || j == 17) *o = toInt(*o - 0.59383 * z);
                    else *o = j % 2 == 0 ? toInt(*o + z) : toInt(*o - z);
                    break;
                case Filter::Bw1000:
                    if (j == 10 || j == 20) *o = toInt(*o + 0.377 * z);
                    else *o = j % 2 == 0 ? toInt(*o + z) : toInt(*o - z);
                    break;
                case Filter::Bw2000:
                    if (j == 5 || j == 25) *o = toInt(*o - 0.371 * z);
                    else *o = j % 2 == 0 ? toInt(*o + z) : toInt(*o - z);
                    break;
            }
        }
        if (o) {
            *o = toInt(*o * 0.00833333333);  // filter gain
            if (*o > 32700) *o = 32700;      // hard clip
            else if (*o < -32700) *o = -32700;
        }
    }
    return out;
}

std::optional<Samples> Modulator::mod4FskData(std::span<const std::uint8_t> encoded,
                                              const ModulationTiming& timing) const {
    if (encoded.size() < 2) return std::nullopt;
    const auto info = frameParameters(encoded[0]);
    if (!info || info->modulation != Modulation::FSK4) return std::nullopt;
    // Upstream only handles 50 and 100 baud here (anything else throws), and
    // no classic 4FSK frame has more than one carrier.
    if ((info->baud != 50 && info->baud != 100) || info->numCarriers != 1) return std::nullopt;

    const int sps = info->baud == 50 ? 240 : 120;
    const int bodyBytes = static_cast<int>(encoded.size()) - 2;
    const int sampleLen = timing.leaderMs * 12 + 240 * 10 + sps * (4 * bodyBytes / info->numCarriers);
    Samples samples(static_cast<std::size_t>(sampleLen), 0);
    const Samples leader = leaderWithSync(timing.leaderMs / 20);
    std::copy(leader.begin(), leader.end(), samples.begin());
    std::size_t ptr = leader.size();
    appendFrameType(samples, ptr, encoded);

    for (int m = 0; m < bodyBytes; ++m) {
        unsigned mask = 0xC0;
        for (int k = 0; k < 4; ++k) {
            const unsigned sym = (mask & encoded[idx(2 + m)]) >> (2 * (3 - k));
            const int sign = k % 2 == 0 ? 1 : -1;
            for (std::size_t n = 0; n < static_cast<std::size_t>(sps); ++n)
                samples[ptr + n] = sign * (info->baud == 50 ? fsk50_[sym][n] : fsk100_[sym][n]);
            mask >>= 2;
            ptr += static_cast<std::size_t>(sps);
        }
    }
    return transmitFilter(info->baud == 50 ? Filter::Bw200 : Filter::Bw500, std::move(samples), timing.trailerMs);
}

std::optional<Samples> Modulator::mod4Fsk600BdData(std::span<const std::uint8_t> encoded,
                                                   const ModulationTiming& timing) const {
    if (encoded.size() < 2) return std::nullopt;
    const auto info = frameParameters(encoded[0]);
    if (!info || info->baud != 600) return std::nullopt;  // upstream indexes past its 600 baud template

    constexpr int sps = 20;
    const int bodyBytes = static_cast<int>(encoded.size()) - 2;
    const int sampleLen = timing.leaderMs * 12 + 240 * 10 + sps * (4 * bodyBytes);
    Samples samples(static_cast<std::size_t>(sampleLen), 0);
    const Samples leader = leaderWithSync(timing.leaderMs / 20);
    std::copy(leader.begin(), leader.end(), samples.begin());
    std::size_t ptr = leader.size();
    appendFrameType(samples, ptr, encoded);

    for (int m = 0; m < bodyBytes / info->numCarriers; ++m) {
        unsigned mask = 0xC0;
        for (int k = 0; k < 4; ++k) {
            const unsigned sym = (mask & encoded[idx(2 + m)]) >> (2 * (3 - k));
            for (std::size_t n = 0; n < sps; ++n) samples[ptr + n] = fsk600_[sym][n];
            mask >>= 2;
            ptr += sps;
        }
    }
    return transmitFilter(Filter::Bw2000, std::move(samples), timing.trailerMs);
}

std::optional<Samples> Modulator::modPsk(std::span<const std::uint8_t> encoded, const ModulationTiming& timing) const {
    if (encoded.size() < 2) return std::nullopt;
    const auto info = frameParameters(encoded[0]);
    if (!info || info->baud != 100) return std::nullopt;
    if (info->modulation != Modulation::PSK4 && info->modulation != Modulation::PSK8) return std::nullopt;
    const auto layout = pskLayout(info->numCarriers);
    if (!layout) return std::nullopt;

    constexpr int sps = 120;
    const int blockBytes = info->dataLength + info->rsLength + 3;
    const int symbols = info->modulation == Modulation::PSK4 ? 4 * blockBytes : (8 * blockBytes) / 3;
    const int sampleLen = timing.leaderMs * 12 + 10 * 240 + sps + sps * symbols;
    // Dim intSamples(intSampleLen): one sample longer than filled.
    Samples samples(static_cast<std::size_t>(sampleLen) + 1, 0);
    const Samples leader = leaderWithSync(timing.leaderMs / 20);
    std::copy(leader.begin(), leader.end(), samples.begin());
    std::size_t ptr = leader.size();
    appendFrameType(samples, ptr, encoded);

    const int carriers = info->numCarriers;
    const int bytesPerCar = (static_cast<int>(encoded.size()) - 2) / carriers;
    std::array<unsigned, 9> lastSym{};
    auto nextCarrier = [](int c) { return c + 1 == 4 ? 5 : c + 1; };  // multi-carrier modes skip 1500 Hz

    // Reference symbol (phase 0) on every carrier.
    int car = layout->startIndex;
    for (int i = 0; i < carriers; ++i) {
        for (std::size_t n = 0; n < sps; ++n) {
            samples[ptr + n] += psk100_[idx(car)][0][n];
            if (i == carriers - 1) samples[ptr + n] = toInt(samples[ptr + n] * layout->scale);
        }
        car = nextCarrier(car);
    }
    ptr += sps;

    auto addSymbol = [&](int c, unsigned phase, bool lastCarrier, unsigned half) {
        // Phases >= half use the negated template of phase - half.
        for (std::size_t n = 0; n < sps; ++n) {
            if (phase < half) samples[ptr + n] += psk100_[idx(c)][phase * (4 / half)][n];
            else samples[ptr + n] -= psk100_[idx(c)][(phase - half) * (4 / half)][n];
            if (lastCarrier) samples[ptr + n] = toInt(samples[ptr + n] * layout->scale);
        }
    };

    int dataPtr = 2;
    if (info->modulation == Modulation::PSK4) {
        for (int m = 0; m < bytesPerCar; ++m) {
            unsigned mask = 0xC0;
            for (int k = 0; k < 4; ++k) {
                car = layout->startIndex;
                for (int i = 0; i < carriers; ++i) {
                    const unsigned sym = (mask & encoded[idx(dataPtr + i * bytesPerCar)]) >> (2 * (3 - k));
                    const unsigned send = (lastSym[idx(car)] + sym) % 4;
                    addSymbol(car, send, i == carriers - 1, 2);
                    lastSym[idx(car)] = send;
                    car = nextCarrier(car);
                }
                mask >>= 2;
                ptr += sps;
            }
            ++dataPtr;
        }
    } else {
        for (int m = 0; m < bytesPerCar / 3; ++m) {
            for (int k = 0; k < 8; ++k) {
                car = layout->startIndex;
                for (int i = 0; i < carriers; ++i) {
                    // GetSym8PSK: 3 bytes = 8 symbols of 3 bits, MSB first.
                    const std::size_t at = idx(dataPtr + i * bytesPerCar);
                    const std::uint32_t bits = (std::uint32_t{encoded[at]} << 16) |
                                               (std::uint32_t{encoded[at + 1]} << 8) | encoded[at + 2];
                    const unsigned sym = (bits >> (3 * (7 - k))) & 0x7;
                    const unsigned send = (lastSym[idx(car)] + sym) % 8;
                    addSymbol(car, send, i == carriers - 1, 4);
                    lastSym[idx(car)] = send;
                    car = nextCarrier(car);
                }
                ptr += sps;
            }
            dataPtr += 3;
        }
    }
    return transmitFilter(filterForCarriers(carriers), std::move(samples), timing.trailerMs);
}

std::optional<Samples> Modulator::modQam(std::span<const std::uint8_t> encoded, const ModulationTiming& timing) const {
    if (encoded.size() < 2) return std::nullopt;
    const auto info = frameParameters(encoded[0]);
    if (!info || info->baud != 100 || info->modulation != Modulation::QAM16) return std::nullopt;
    const auto layout = pskLayout(info->numCarriers);
    if (!layout) return std::nullopt;

    constexpr int sps = 120;
    const int sampleLen =
        timing.leaderMs * 12 + 10 * 240 + sps + sps * (2 * (info->dataLength + info->rsLength + 3));
    Samples samples(static_cast<std::size_t>(sampleLen) + 1, 0);
    const Samples leader = leaderWithSync(timing.leaderMs / 20);
    std::copy(leader.begin(), leader.end(), samples.begin());
    std::size_t ptr = leader.size();
    appendFrameType(samples, ptr, encoded);

    const int carriers = info->numCarriers;
    const int bytesPerCar = (static_cast<int>(encoded.size()) - 2) / carriers;
    std::array<unsigned, 9> lastSym{};
    auto nextCarrier = [](int c) { return c + 1 == 4 ? 5 : c + 1; };

    int car = layout->startIndex;
    for (int i = 0; i < carriers; ++i) {
        for (std::size_t n = 0; n < sps; ++n) {
            samples[ptr + n] += psk100_[idx(car)][0][n];
            if (i == carriers - 1) samples[ptr + n] = toInt(samples[ptr + n] * layout->scale);
        }
        car = nextCarrier(car);
    }
    ptr += sps;

    // 16QAM = 8PSK phase (3 bits) and two amplitudes (bit 3: half amplitude).
    int dataPtr = 2;
    for (int m = 0; m < bytesPerCar; ++m) {
        unsigned mask = 0xF0;
        for (int k = 0; k < 2; ++k) {
            car = layout->startIndex;
            for (int i = 0; i < carriers; ++i) {
                const unsigned sym = (mask & encoded[idx(dataPtr + i * bytesPerCar)]) >> (4 * (1 - k));
                const unsigned send = (lastSym[idx(car)] + (sym & 0x7)) % 8;
                const auto& tmpl = psk100_[idx(car)][send < 4 ? send : send - 4];
                for (std::size_t n = 0; n < sps; ++n) {
                    std::int32_t& s = samples[ptr + n];
                    if (sym < 8) {
                        if (send < 4) s += tmpl[n];
                        else s -= tmpl[n];
                    } else {
                        s = send < 4 ? toInt(s + 0.5 * tmpl[n]) : toInt(s - 0.5 * tmpl[n]);
                    }
                    if (i == carriers - 1) s = toInt(s * layout->scale);
                }
                lastSym[idx(car)] = send;
                car = nextCarrier(car);
            }
            mask >>= 4;
            ptr += sps;
        }
        ++dataPtr;
    }
    return transmitFilter(filterForCarriers(carriers), std::move(samples), timing.trailerMs);
}

std::optional<Samples> Modulator::modulate(std::span<const std::uint8_t> encoded, const ModulationTiming& timing) const {
    if (encoded.empty()) return std::nullopt;
    const auto info = frameParameters(encoded[0]);
    if (!info) return std::nullopt;
    switch (info->modulation) {
        case Modulation::FSK4: return info->baud == 600 ? mod4Fsk600BdData(encoded, timing) : mod4FskData(encoded, timing);
        case Modulation::QAM16: return modQam(encoded, timing);
        case Modulation::PSK4:
        case Modulation::PSK8: return modPsk(encoded, timing);
    }
    return std::nullopt;
}

Samples Modulator::cwId(std::string_view id) const {
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/";
    // One bit per dot time; three adjacent bits are a dash.  "/" repeats
    // "-"'s pattern, as upstream's table does.
    constexpr std::array<int, 38> cw{0x17,   0x1D5,  0x75D,  0x75,   0x1,    0x15D,  0x1DD,  0x55,   0x5,   0x1777,
                                     0x1D7,  0x175,  0x77,   0x1D,   0x777,  0x5DD,  0x1DD7, 0x5D,   0x15,  0x7,
                                     0x57,   0x157,  0x177,  0x757,  0x1D77, 0x775,  0x77777, 0x17777, 0x5777, 0x1577,
                                     0x557,  0x155,  0x755,  0x1DD5, 0x7775, 0x1DDDD, 0x1D57, 0x1D57};
    if (const auto dash = id.find('-'); dash != std::string_view::npos) id = id.substr(0, dash);
    constexpr int dotSamples = 768;  // about 12 WPM
    const double hiInc = 2 * kPi * 1609.375 / 12000;
    const double loInc = 2 * kPi * 1390.625 / 12000;
    double hi = 0, lo = 0;
    std::array<std::int32_t, dotSamples> dot{}, space{};
    for (std::size_t i = 0; i < dot.size(); ++i) {
        space[i] = vb::cshort(std::sin(lo) * 0.9 * kAmp);
        dot[i] = vb::cshort(std::sin(hi) * 0.9 * kAmp);
        hi += hiInc;
        if (hi > 2 * kPi) hi -= 2 * kPi;
        lo += loInc;
        if (lo > 2 * kPi) lo -= 2 * kPi;
    }
    Samples out;
    const auto spaces = [&](int n) {
        for (int k = 0; k < n; ++k) out.insert(out.end(), space.begin(), space.end());
    };
    spaces(6);  // lead-in for VOX
    for (const char c : id) {
        const auto upper = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
        const auto at = alphabet.find(upper);
        if (at == std::string_view::npos) {
            spaces(6);
        } else {
            const int code = cw[at];
            int mask = 0x40000000;
            while (mask > 0 && (mask & code) == 0) mask /= 2;
            for (; mask > 0; mask /= 2) {
                const auto& sym = (mask & code) != 0 ? dot : space;
                out.insert(out.end(), sym.begin(), sym.end());
            }
        }
        spaces(3);  // between letters
    }
    spaces(3);  // tail
    return out;
}

Samples Modulator::twoToneTest() const { return leaderWithSync(250); }

}  // namespace ardop::core
