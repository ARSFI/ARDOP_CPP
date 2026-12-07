// Port of FrameInfo.vb (ARDOP_Win 1.0.2.9, bc11cb3).  See frame_info.hpp.

#include "ardop/core/frame_info.hpp"

#include <array>

#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

// FrameInfo.InitFrameNames().  Index = frame type; empty = unassigned.
constexpr std::array<std::string_view, 256> kNames = [] {
    std::array<std::string_view, 256> n{};
    n[0x00] = "DataNAK";  // 0x00-0x1F carry a 5-bit quality
    n[0x23] = "BREAK";
    n[0x24] = "IDLE";
    n[0x29] = "DISC";
    n[0x2C] = "END";
    n[0x2D] = "ConRejBusy";
    n[0x2E] = "ConRejBW";
    n[0x30] = "IDFrame";
    n[0x31] = "ConReq200M";
    n[0x32] = "ConReq500M";
    n[0x33] = "ConReq1000M";
    n[0x34] = "ConReq2000M";
    n[0x35] = "ConReq200F";
    n[0x36] = "ConReq500F";
    n[0x37] = "ConReq1000F";
    n[0x38] = "ConReq2000F";
    n[0x39] = "ConAck200";
    n[0x3A] = "ConAck500";
    n[0x3B] = "ConAck1000";
    n[0x3C] = "ConAck2000";
    n[0x3D] = "PingAck";
    n[0x3E] = "Ping";
    n[0x40] = "4PSK.200.100.E";
    n[0x41] = "4PSK.200.100.O";
    n[0x42] = "4PSK.200.100S.E";
    n[0x43] = "4PSK.200.100S.O";
    n[0x44] = "8PSK.200.100.E";
    n[0x45] = "8PSK.200.100.O";
    n[0x46] = "16QAM.200.100.E";
    n[0x47] = "16QAM.200.100.O";
    n[0x48] = "4FSK.200.50S.E";
    n[0x49] = "4FSK.200.50S.O";
    n[0x4A] = "4FSK.500.100.E";
    n[0x4B] = "4FSK.500.100.O";
    n[0x4C] = "4FSK.500.100S.E";
    n[0x4D] = "4FSK.500.100S.O";
    n[0x50] = "4PSK.500.100.E";
    n[0x51] = "4PSK.500.100.O";
    n[0x52] = "8PSK.500.100.E";
    n[0x53] = "8PSK.500.100.O";
    n[0x54] = "16QAM.500.100.E";
    n[0x55] = "16QAM.500.100.O";
    n[0x60] = "4PSK.1000.100.E";
    n[0x61] = "4PSK.1000.100.O";
    n[0x62] = "8PSK.1000.100.E";
    n[0x63] = "8PSK.1000.100.O";
    n[0x64] = "16QAM.1000.100.E";
    n[0x65] = "16QAM.1000.100.O";
    n[0x70] = "4PSK.2000.100.E";
    n[0x71] = "4PSK.2000.100.O";
    n[0x72] = "8PSK.2000.100.E";
    n[0x73] = "8PSK.2000.100.O";
    n[0x74] = "16QAM.2000.100.E";
    n[0x75] = "16QAM.2000.100.O";
    n[0x7A] = "4FSK.2000.600.E";
    n[0x7B] = "4FSK.2000.600.O";
    n[0x7C] = "4FSK.2000.600S.E";
    n[0x7D] = "4FSK.2000.600S.O";
    n[0xD0] = "SOUND2K";
    n[0xE0] = "DataACK";  // 0xE0-0xFF carry a 5-bit quality
    return n;
}();

constexpr bool isValid(int t) noexcept {
    return (t >= 0x00 && t <= 0x1F) || t == 0x23 || t == 0x24 || t == 0x29 || t == 0x2C || t == 0x2D || t == 0x2E ||
           (t >= 0x30 && t <= 0x3E) || (t >= 0x40 && t <= 0x4D) || (t >= 0x50 && t <= 0x55) ||
           (t >= 0x60 && t <= 0x65) || (t >= 0x70 && t <= 0x75) || (t >= 0x7A && t <= 0x7D) || (t >= 0xE0 && t <= 0xFF);
}

constexpr bool isValidIss(int t) noexcept {
    return (t >= 0x00 && t <= 0x1F) || t == 0x23 || t == 0x29 || t == 0x2C || t == 0x2D || t == 0x2E ||
           (t >= 0x31 && t <= 0x3C) || (t >= 0xE0 && t <= 0xFF);
}

template <bool (*Pred)(int) noexcept, std::size_t N>
constexpr std::array<std::uint8_t, N> collect() {
    std::array<std::uint8_t, N> out{};
    std::size_t k = 0;
    for (int t = 0; t < 256; ++t)
        if (Pred(t)) out[k++] = static_cast<std::uint8_t>(t);
    return out;
}

template <bool (*Pred)(int) noexcept>
constexpr std::size_t countOf() {
    std::size_t n = 0;
    for (int t = 0; t < 256; ++t)
        if (Pred(t)) ++n;
    return n;
}

constexpr auto kValid = collect<isValid, countOf<isValid>()>();
constexpr auto kValidIss = collect<isValidIss, countOf<isValidIss>()>();

// GetDataModes / GetShiftUpThresholds (Rev 1.0.2.5 tables).
constexpr std::array<std::uint8_t, 5> kModes200{0x48, 0x42, 0x40, 0x44, 0x46};
constexpr std::array<std::uint8_t, 6> kModes500{0x48, 0x42, 0x40, 0x50, 0x52, 0x54};
constexpr std::array<std::uint8_t, 6> kModes1000{0x4C, 0x4A, 0x50, 0x60, 0x62, 0x64};
constexpr std::array<std::uint8_t, 7> kModes2000{0x4C, 0x4A, 0x50, 0x60, 0x70, 0x72, 0x74};
constexpr std::array<std::uint8_t, 4> kModes2000Fm{0x4C, 0x4A, 0x7C, 0x7A};
constexpr std::array<std::uint8_t, 5> kShift200{80, 84, 84, 85, 0};
constexpr std::array<std::uint8_t, 6> kShift500{80, 84, 84, 75, 79, 0};
constexpr std::array<std::uint8_t, 6> kShift1000{80, 80, 80, 80, 75, 0};
constexpr std::array<std::uint8_t, 7> kShift2000{80, 80, 80, 76, 85, 75, 0};
constexpr std::array<std::uint8_t, 4> kShift2000Fm{60, 85, 85, 0};

constexpr std::array<std::string_view, 18> kAllDataModes{
    "4FSK.200.50S",  "4PSK.200.100S", "4PSK.200.100",   "8PSK.200.100",  "16QAM.200.100",  "4FSK.500.100S",
    "4FSK.500.100",  "4PSK.500.100",  "8PSK.500.100",   "16QAM.500.100", "4PSK.1000.100",  "8PSK.1000.100",
    "16QAM.1000.100", "4PSK.2000.100", "8PSK.2000.100", "16QAM.2000.100", "4FSK.2000.600S", "4FSK.2000.600"};

// CInt(1.005 * n): Option Strict Off, ties to even.
int withMargin(int samples) noexcept { return vb::cint(1.005 * samples); }

}  // namespace

std::string_view modulationName(Modulation mod) noexcept {
    switch (mod) {
        case Modulation::FSK4: return "4FSK";
        case Modulation::PSK4: return "4PSK";
        case Modulation::PSK8: return "8PSK";
        case Modulation::QAM16: return "16QAM";
    }
    return {};
}

std::string_view frameName(std::uint8_t frameType) noexcept {
    if (frameType < 0x20) return kNames[0x00];
    if (frameType >= 0xE0) return kNames[0xE0];
    return kNames[frameType];
}

std::uint8_t frameCode(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kNames.size(); ++i)
        if (!kNames[i].empty() && kNames[i] == name) return static_cast<std::uint8_t>(i);
    return 0;
}

std::optional<FrameParameters> frameParameters(std::uint8_t t) noexcept {
    FrameParameters p;
    p.odd = (t & 0x01) != 0;
    auto set = [&p](int car, Modulation mod, int baud, int data, int rs) {
        p.numCarriers = car;
        p.modulation = mod;
        p.baud = baud;
        p.dataLength = data;
        p.rsLength = rs;
    };
    using enum Modulation;
    if (t <= 0x1F || t == 0x23 || t == 0x24 || t == 0x29 || t == 0x2C || t == 0x2D || t == 0x2E || t >= 0xE0)
        set(1, FSK4, 50, 0, 0);
    else if (t >= 0x30 && t <= 0x38) set(1, FSK4, 50, 12, 4);
    else if (t >= 0x39 && t <= 0x3D) set(1, FSK4, 50, 3, 0);
    else if (t == 0x3E) set(1, FSK4, 50, 12, 4);
    else if (t == 0x40 || t == 0x41) set(1, PSK4, 100, 64, 32);
    else if (t == 0x42 || t == 0x43) set(1, PSK4, 100, 16, 8);
    else if (t == 0x44 || t == 0x45) set(1, PSK8, 100, 108, 36);
    else if (t == 0x46 || t == 0x47) set(1, QAM16, 100, 128, 64);
    else if (t == 0x48 || t == 0x49) set(1, FSK4, 50, 16, 4);
    else if (t == 0x4A || t == 0x4B) set(1, FSK4, 100, 64, 16);
    else if (t == 0x4C || t == 0x4D) set(1, FSK4, 100, 32, 8);
    else if (t == 0x7A || t == 0x7B) set(1, FSK4, 600, 600, 150);
    else if (t == 0x7C || t == 0x7D) set(1, FSK4, 600, 200, 50);
    else if (t == 0x50 || t == 0x51) set(2, PSK4, 100, 64, 32);
    else if (t == 0x52 || t == 0x53) set(2, PSK8, 100, 108, 36);
    else if (t == 0x54 || t == 0x55) set(2, QAM16, 100, 128, 64);
    else if (t == 0x60 || t == 0x61) set(4, PSK4, 100, 64, 32);
    else if (t == 0x62 || t == 0x63) set(4, PSK8, 100, 108, 36);
    else if (t == 0x64 || t == 0x65) set(4, QAM16, 100, 128, 64);
    else if (t == 0x70 || t == 0x71) set(8, PSK4, 100, 64, 32);
    else if (t == 0x72 || t == 0x73) set(8, PSK8, 100, 108, 36);
    else if (t == 0x74 || t == 0x75) set(8, QAM16, 100, 128, 64);
    else return std::nullopt;
    p.name = frameName(t);
    return p;
}

bool isValidFrameType(std::uint8_t frameType) noexcept { return isValid(frameType); }
bool isValidIssFrameType(std::uint8_t frameType) noexcept { return isValidIss(frameType); }

bool isShortControlFrame(std::uint8_t t) noexcept {
    return t <= 0x1F || t == 0x23 || t == 0x24 || t == 0x29 || t == 0x2C || t == 0x2D || t == 0x2E || t >= 0xE0;
}

bool isDataFrame(std::uint8_t frameType) noexcept {
    const std::string_view name = frameName(frameType);
    return name.ends_with(".E") || name.ends_with(".O");
}

std::span<const std::uint8_t> validFrameTypes() noexcept { return kValid; }
std::span<const std::uint8_t> validIssFrameTypes() noexcept { return kValidIss; }

std::uint8_t computeTypeParity(std::uint8_t frameType) noexcept {
    unsigned mask = 0xC0;
    unsigned paritySum = 0x01;
    for (int k = 0; k < 4; ++k) {
        paritySum ^= (mask & frameType) >> (2 * (3 - k));
        mask >>= 2;
    }
    return static_cast<std::uint8_t>(paritySum & 0x03);
}

int samplesToComplete(std::uint8_t t) noexcept {
    // PSK/QAM counts exclude the reference symbols, which DemodPSK handles.
    if (t <= 0x1F || t >= 0xE0) return 0;
    if (t == 0x23 || t == 0x24 || t == 0x29 || t == 0x2C || t == 0x2D || t == 0x2E) return 0;
    if (t >= 0x30 && t <= 0x38) return withMargin((6 + 6 + 4) * 4 * 240);
    if (t >= 0x39 && t <= 0x3D) return withMargin(240 * 3 * 4);
    if (t == 0x3E) return withMargin((6 + 6 + 4) * 4 * 240);

    constexpr int psk4 = 120 + (1 + 64 + 2 + 32) * 4 * 120;
    constexpr int psk8 = 120 + (120 * (8 * (1 + 108 + 2 + 36))) / 3;
    constexpr int qam16 = 120 + (1 + 128 + 2 + 64) * 2 * 120;
    switch (t & 0xFE) {
        case 0x40: case 0x50: case 0x60: case 0x70: return withMargin(psk4);
        case 0x42: return withMargin(120 + (1 + 16 + 2 + 8) * 4 * 120);
        case 0x44: case 0x52: case 0x62: case 0x72: return withMargin(psk8);
        case 0x46: case 0x54: case 0x64: case 0x74: return withMargin(qam16);
        case 0x48: return withMargin(240 * 4 * (1 + 16 + 2 + 4));
        case 0x4A: return withMargin(120 * 4 * (1 + 64 + 2 + 16));
        case 0x4C: return withMargin(120 * 4 * (1 + 32 + 2 + 8));
        case 0x7A: return withMargin(20 * 4 * 3 * (1 + 200 + 2 + 50));
        case 0x7C: return withMargin(20 * 4 * (1 + 200 + 2 + 50));
        default: return -1;
    }
}

std::span<const std::uint8_t> dataModes(int bandwidthHz, int tuningRange) noexcept {
    switch (bandwidthHz) {
        case 200: return kModes200;
        case 500: return kModes500;
        case 1000: return kModes1000;
        case 2000: return tuningRange > 0 ? std::span<const std::uint8_t>(kModes2000) : kModes2000Fm;
        default: return {};
    }
}

std::span<const std::uint8_t> shiftUpThresholds(int bandwidthHz, int tuningRange) noexcept {
    switch (bandwidthHz) {
        case 200: return kShift200;
        case 500: return kShift500;
        case 1000: return kShift1000;
        case 2000: return tuningRange > 0 ? std::span<const std::uint8_t>(kShift2000) : kShift2000Fm;
        default: return {};
    }
}

std::span<const std::string_view> allDataModes() noexcept { return kAllDataModes; }

}  // namespace ardop::core
