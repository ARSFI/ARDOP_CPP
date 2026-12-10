// Port of DecodeFrame and the 4FSK frame bodies in DemodulateDecode12K.vb
// (ARDOP_Win 1.0.2.9): control frames (ConReq, Ping, ID, ConAck, PingAck),
// 50/100 baud data on 1, 2 or 4 carriers and 600 baud data.  PSK and 16QAM
// bodies are in demodulator_psk.cpp.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

#include "ardop/core/callsign.hpp"
#include "ardop/core/demodulator.hpp"
#include "ardop/core/frame_decoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

double power(GoertzelBin b) noexcept { return b.real * b.real + b.imag * b.imag; }  // re ^ 2 + im ^ 2

// GetBytes: one byte per character.
std::vector<std::uint8_t> bytes(const std::string& text) { return {text.begin(), text.end()}; }

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(' ') - first + 1);
}

// DemodDecode4FSKID's grid formatting.
std::string formatGrid(const std::string& raw) {
    const std::string grid = trim(raw);
    if (grid.size() == 6) return "[" + upper(grid.substr(0, 4)) + lower(grid.substr(4, 2)) + "]";
    if (grid.size() == 8) return "[" + upper(grid.substr(0, 4)) + lower(grid.substr(4, 2)) + grid.substr(6, 2) + "]";
    return "[" + upper(grid) + "]";
}

// One block through CorrectRawDataWithRS.  Upstream throws where the port
// gets std::nullopt; that counts as a failed block.  `confirm`:
// ReceiveSettings::confirmCrcWithParity.
bool correctBlock(std::span<const std::uint8_t> raw, int dataLen, int rsLen, std::uint8_t frameType, bool confirm,
                  std::vector<std::uint8_t>& out) {
    const auto r = correctRawDataWithRs(raw, dataLen, rsLen, frameType, confirm);
    if (!r) return false;
    out = r->data;
    return r->ok;
}

}  // namespace

void compute4FskSn(std::span<const std::int32_t> toneMags, int& snDb) {
    if (toneMags.size() % 4 != 0) return;
    const std::size_t symbols = toneMags.size() / 4;
    if (symbols != 64) return;
    double avg = 0;
    for (std::size_t i = 0; i < symbols; ++i) {
        std::int64_t nonDominantSum = 10;  // avoids dividing by 0
        std::int32_t dominant = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            if (toneMags[4 * i + j] > dominant) dominant = toneMags[4 * i + j];
            nonDominantSum += toneMags[4 * i + j];
        }
        const std::int64_t avgNonDominant = (nonDominantSum - dominant) / 3;
        const double signal = static_cast<double>(dominant - avgNonDominant);
        double symbolSn = -50;
        if (avgNonDominant > 0 && signal > 0) {
            symbolSn = 10 * std::log10(signal / static_cast<double>(avgNonDominant));
            if (!std::isfinite(symbolSn)) symbolSn = -50;
        }
        avg += std::max(-50.0, std::min(50.0, symbolSn));
    }
    avg = avg / static_cast<double>(symbols) - 17.8;  // 50 Hz bin to 3 kHz
    snDb = std::isfinite(avg) ? vb::cint(std::max(-100.0, std::min(50.0, avg))) : -100;
}

// ---- Demodulation --------------------------------------------------------

// Track1Car4FSK / Track1Car4FSK600bd: compare the previous symbol's tone
// `step` samples early and late and move the pointer one sample toward the
// stronger.
void Demodulator::track1Car4Fsk(int& ptr, int sampPerSymbol, int searchFreq, int baud, std::uint8_t symbol,
                                int step) const {
    const double bin = static_cast<double>(searchFreq - baud * symbol) / baud;
    const double early = power(goertzel(filtered_, ptr - sampPerSymbol - step, sampPerSymbol, bin));
    const double mag = power(goertzel(filtered_, ptr - sampPerSymbol, sampPerSymbol, bin));
    const double late = power(goertzel(filtered_, ptr - sampPerSymbol + step, sampPerSymbol, bin));
    if (early > mag && early > late)
        --ptr;
    else if (late > mag && late > early)
        ++ptr;
}

// Demod1Car4FSK: 4 symbols per byte, tones from high to low (the mixer
// reverses the sideband).  Tracks timing when the last three symbols differ.
bool Demodulator::demod1Car4Fsk(int ptr, int baud, int centerFreq, int numSymbols, std::vector<std::uint8_t>& data,
                                std::vector<std::int32_t>& toneMags) {
    const int sps = vb::cint(12000.0 / baud);
    if (static_cast<std::int64_t>(filtered_.size()) - ptr < static_cast<std::int64_t>(sps) * numSymbols) return false;
    if (numSymbols % 4 != 0) return false;
    toneMags.assign(static_cast<std::size_t>(4 * numSymbols), 0);
    data.assign(static_cast<std::size_t>(numSymbols / 4), 0);
    for (std::size_t i = 0; i < data.size(); ++i) {
        const int searchFreq = vb::cint(centerFreq + 1.5 * baud);
        for (std::size_t j = 0; j < 4; ++j) {
            std::array<double, 4> mag{};
            for (std::size_t k = 0; k < 4; ++k)
                mag[k] = power(goertzel(filtered_, ptr, sps,
                                        static_cast<double>(searchFreq - static_cast<int>(k) * baud) / baud));
            std::uint8_t sym = 3;
            if (mag[0] > mag[1] && mag[0] > mag[2] && mag[0] > mag[3])
                sym = 0;
            else if (mag[1] > mag[0] && mag[1] > mag[2] && mag[1] > mag[3])
                sym = 1;
            else if (mag[2] > mag[0] && mag[2] > mag[1] && mag[2] > mag[3])
                sym = 2;
            data[i] = static_cast<std::uint8_t>((data[i] << 2) + sym);
            for (std::size_t k = 0; k < 4; ++k) toneMags[16 * i + 4 * j + k] = vb::cint(mag[k]);
            auto& h = symHistory4Fsk_;
            h = {h[1], h[2], sym};
            if (h[0] != h[1] && h[1] != h[2]) track1Car4Fsk(ptr, sps, searchFreq, baud, h[1], 2);
            ptr += sps;
        }
    }
    return true;
}

// Demod1Car4FSK600bd: as Demod1Car4FSK on rounded magnitudes, tracking by
// one sample.  The symbol keeps its previous value when every tone is 0.
bool Demodulator::demod1Car4Fsk600(int ptr, int baud, int centerFreq, int numSymbols,
                                   std::vector<std::uint8_t>& data, std::vector<std::int32_t>& toneMags) {
    const int sps = vb::cint(12000.0 / baud);
    if (static_cast<std::int64_t>(filtered_.size()) - ptr < static_cast<std::int64_t>(sps) * numSymbols) return false;
    if (numSymbols % 4 != 0) return false;
    toneMags.assign(static_cast<std::size_t>(4 * numSymbols), 0);
    data.assign(static_cast<std::size_t>(numSymbols / 4), 0);
    std::uint8_t sym = 0;
    for (std::size_t i = 0; i < data.size(); ++i) {
        const int searchFreq = vb::cint(centerFreq + 1.5 * baud);
        for (std::size_t j = 0; j < 4; ++j) {
            std::int32_t maxMag = 0;
            for (std::size_t k = 0; k < 4; ++k) {
                const std::int32_t m = vb::cint(power(goertzel(
                    filtered_, ptr, sps, static_cast<double>(searchFreq - static_cast<int>(k) * baud) / baud)));
                toneMags[i * 16 + 4 * j + k] = m;
                if (m > maxMag) {
                    maxMag = m;
                    sym = static_cast<std::uint8_t>(k);
                }
            }
            data[i] = static_cast<std::uint8_t>((data[i] << 2) + sym);
            auto& h = symHistory4Fsk600_;
            h = {h[1], h[2], sym};
            if (h[0] != h[1] && h[1] != h[2]) track1Car4Fsk(ptr, sps, searchFreq, baud, h[1], 1);
            ptr += sps;
        }
    }
    return true;
}

int refine600BaudTiming(std::span<const std::int32_t> samples, int pointer, int baud, int centreFrequency,
                        int symbolCount) {
    const int sps = 12000 / baud;
    const int searchFreq = vb::cint(centreFrequency + 1.5 * baud);
    const auto size = static_cast<int>(samples.size());
    const auto tonePower = [&](int start, int tone) {
        return power(goertzel(samples, start, sps, static_cast<double>(searchFreq - tone * baud) / baud));
    };
    const auto totalPower = [&](int symbol) {
        double total = 0;
        for (int tone = 0; tone < 4; ++tone) total += tonePower(pointer + symbol * sps, tone);
        return total;
    };
    // The first symbols that carry energy, so a faded or missing opening
    // block (a retransmission) does not blind the estimate.
    const int available = std::max(0, (size - pointer) / sps);
    double strongest = 0;
    for (int symbol = 0; symbol < available; symbol += 16) strongest = std::max(strongest, totalPower(symbol));
    int first = 0;
    while (first + symbolCount <= available && totalPower(first) < 0.1 * strongest) ++first;
    if (first + symbolCount > available) first = 0;

    const auto score = [&](int offset, double& out) {
        const int start = pointer + offset + first * sps;
        if (start < 0 || size - start < sps * symbolCount) return false;
        out = 0;
        for (int symbol = 0; symbol < symbolCount; ++symbol) {
            double maximum = 0, total = 0;
            for (int tone = 0; tone < 4; ++tone) {
                const double p = tonePower(start + symbol * sps, tone);
                maximum = std::max(maximum, p);
                total += p;
            }
            if (total > 0) out += maximum / total;
        }
        return true;
    };
    int bestOffset = 0;
    double bestScore = 0;
    if (!score(0, bestScore)) bestScore = 0;
    for (int offset = -sps / 2; offset < sps - sps / 2; ++offset) {
        double candidate = 0;
        if (offset != 0 && score(offset, candidate) && candidate > bestScore) {
            bestScore = candidate;
            bestOffset = offset;
        }
    }
    return bestOffset;
}

// ---- Data frames ----------------------------------------------------------

// DemodDecode4FSKData: each carrier demodulated and RS corrected on its own;
// all must pass.  Production ARDOP_Win resets its memory ARQ on every call
// (see PORTING.md), so nothing carries over between repeats.
bool Demodulator::demodDecode4FskData(std::uint8_t frameType, std::vector<std::uint8_t>& data, int& quality) {
    const auto info = frameParameters(frameType);
    if (!info) return false;
    const int numSymbolsPerCar = (1 + info->dataLength + 2 + info->rsLength) * 4;
    lastDataFrameType_ = frameType;
    std::vector<int> carriers;
    switch (info->numCarriers) {
        case 1: carriers = {1500}; break;
        case 2: carriers = {1750, 1250}; break;
        case 4: carriers = {2250, 1750, 1250, 750}; break;
        default: return false;
    }
    const auto magsPerCar = static_cast<std::size_t>(4 * numSymbolsPerCar);
    std::vector<std::int32_t> allMags(carriers.size() * magsPerCar, 0);
    std::vector<std::uint8_t> joined;
    bool allPass = true;
    for (std::size_t c = 0; c < carriers.size(); ++c) {
        std::vector<std::uint8_t> raw;
        std::vector<std::int32_t> mags;
        if (!demod1Car4Fsk(mfsReadPtr_, info->baud, carriers[c], numSymbolsPerCar, raw, mags)) return false;
        std::copy(mags.begin(), mags.end(), allMags.begin() + static_cast<std::ptrdiff_t>(c * magsPerCar));
        std::vector<std::uint8_t> carData;
        if (correctBlock(raw, info->dataLength, info->rsLength, frameType, settings_.confirmCrcWithParity, carData))
            joined.insert(joined.end(), carData.begin(), carData.end());
        else
            allPass = false;
    }
    if (const int q = plot4Fsk(allMags); q >= 0) quality = q;
    if (!allPass) return false;
    data = std::move(joined);
    return true;
}

// Decode4FSK600bdData: one RS block (up to 200 bytes) or three.  Blocks that
// passed are kept until the frame type changes (memory ARQ across repeats).
bool Demodulator::decode4Fsk600Data(std::uint8_t frameType, std::vector<std::uint8_t>& data, int& quality) {
    const auto info = frameParameters(frameType);
    if (!info) return false;
    const int dataLen = info->dataLength, rsLen = info->rsLength;
    const bool split = dataLen > 200;
    const int numSymbols = split ? (1 + dataLen / 3 + 2 + rsLen / 3) * 12 : (1 + dataLen + 2 + rsLen) * 4;
    if (lastDataFrameType_ != frameType) {
        mem600_ = {};
        lastDataFrameType_ = frameType;
    }
    std::vector<std::uint8_t> raw;
    std::vector<std::int32_t> mags;
    // Deviation (off by default): SwiftARDOP's timing refinement first.
    const int start =
        mfsReadPtr_ + (settings_.refine600BaudTiming ? refine600BaudTiming(filtered_, mfsReadPtr_, info->baud) : 0);
    if (!demod1Car4Fsk600(start, info->baud, 1500, numSymbols, raw, mags)) return false;
    auto& m = mem600_;
    if (!split) {
        if ((m.pass & 0x80) == 0 &&
            correctBlock(raw, dataLen, rsLen, frameType, settings_.confirmCrcWithParity, m.blocks[0]))
            m.pass = 0x80;
    } else {
        const std::size_t blockLen = raw.size() / 3;
        for (std::size_t b = 0; b < 3; ++b) {
            const auto mask = static_cast<std::uint8_t>(0x80 >> b);
            if ((m.pass & mask) != 0) continue;
            if (correctBlock(std::span(raw).subspan(b * blockLen, blockLen), dataLen / 3, rsLen / 3, frameType,
                             settings_.confirmCrcWithParity, m.blocks[b]))
                m.pass = static_cast<std::uint8_t>(m.pass | mask);
        }
    }
    if (const int q = plot4Fsk(mags); q >= 0) quality = q;
    if (m.pass == 0x80 && !split) {
        data = m.blocks[0];
        return true;
    }
    if (m.pass == 0xE0) {
        data.clear();
        for (const auto& block : m.blocks) data.insert(data.end(), block.begin(), block.end());
        return true;
    }
    return false;
}

// ---- Control frames -------------------------------------------------------

// DemodDecode4FSKConReq / Ping / ID: two packed 6-byte fields and 4 RS
// bytes.  Valid when RSDecode reports success and at least two re-encoded
// parity bytes match the received ones.
bool Demodulator::decodeCallsignFrame(std::uint8_t frameType, std::vector<std::int32_t>& toneMags, std::string& first,
                                      std::string& second, bool grid) {
    const auto info = frameParameters(frameType);
    if (!info) return false;
    std::vector<std::uint8_t> raw;
    if (!demod1Car4Fsk(mfsReadPtr_, info->baud, 1500, (info->dataLength + info->rsLength) * 4, raw, toneMags))
        return false;
    if (const int q = plot4Fsk(toneMags); q >= 0) lastRcvdFrameQuality_ = q;
    ReedSolomon8 rs;
    rs.setMaxCorrections(info->rsLength / 2);
    const auto decoded = rs.decode(raw);
    if (decoded.data.size() < 12 || raw.size() < 16) return false;  // upstream: Array.Copy throws
    Packed6 field{};
    std::copy_n(decoded.data.begin(), 6, field.begin());
    first = decompressCallsign(field);
    std::copy_n(decoded.data.begin() + 6, 6, field.begin());
    second = grid ? formatGrid(decompressGridSquare(field)) : decompressCallsign(field);
    const auto check = rs.encode(decoded.data);
    int match = 0;
    if (check && check->size() >= 16)
        for (std::size_t k = 12; k < 16; ++k)
            if ((*check)[k] == raw[k]) ++match;
    return decoded.corrected && match >= 2;
}

// DemodDecode4FSKConACK: the leader timing (10 ms units) sent three times;
// two that agree.
bool Demodulator::decodeConAck(std::uint8_t frameType, int& timingMs) {
    const auto info = frameParameters(frameType);
    timingMs = -1;
    if (!info) return false;
    std::vector<std::uint8_t> raw;
    std::vector<std::int32_t> mags;
    if (!demod1Car4Fsk(mfsReadPtr_, info->baud, 1500, (info->dataLength + info->rsLength) * 4, raw, mags))
        return false;
    if (const int q = plot4Fsk(mags); q >= 0) lastRcvdFrameQuality_ = q;
    if (raw.size() < 3) return false;
    if (raw[0] == raw[1] || raw[0] == raw[2])
        timingMs = 10 * raw[0];
    else if (raw[1] == raw[2])
        timingMs = 10 * raw[1];
    if (timingMs < 0) return false;
    lastDataFrameType_ = 0;  // no data frame type yet
    return true;
}

// DemodDecode4FSKPingACK: S:N and quality packed in one byte, sent three
// times; two that agree.
bool Demodulator::decodePingAck(std::uint8_t frameType, int& snDb, int& quality) {
    const auto info = frameParameters(frameType);
    if (!info) return false;
    std::vector<std::uint8_t> raw;
    std::vector<std::int32_t> mags;
    if (!demod1Car4Fsk(mfsReadPtr_, info->baud, 1500, (info->dataLength + info->rsLength) * 4, raw, mags))
        return false;
    if (const int q = plot4Fsk(mags); q >= 0) lastRcvdFrameQuality_ = q;
    if (raw.size() < 3) return false;
    std::uint8_t b = 0;
    if (raw[0] == raw[1] || raw[0] == raw[2])
        b = raw[0];
    else if (raw[1] == raw[2])
        b = raw[1];
    else
        return false;
    snDb = ((b & 0xF8) >> 3) - 10;  // -10 to +21 dB
    quality = (b & 0x7) * 10 + 30;  // 30 to 100
    return true;
}

// ---- DecodeFrame ------------------------------------------------------------

DecodedFrame Demodulator::decodeFrame(int frameType, const DecodeContext& context) {
    DecodedFrame out;
    int constellationQuality = 0;
    const auto type = static_cast<std::uint8_t>(frameType);

    if ((frameType >= 0 && frameType <= 0x1F) || frameType >= 0xE0) {  // DataACK / DataNAK
        out.ok = true;
        out.quality = 38 + 2 * (frameType & 0x1F);
    } else if (frameType >= 0 && isShortControlFrame(type)) {
        out.ok = true;
    }

    switch (frameType) {
        case 0x39: case 0x3A: case 0x3B: case 0x3C:  // ConAck with timing
            out.ok = decodeConAck(type, out.timingMs);
            if (out.ok) out.data = {vb::cbyte(out.timingMs / 10.0)};
            break;
        case 0x30: {  // ID: the text is returned even when the decode fails
            std::vector<std::int32_t> mags;
            out.ok = decodeCallsignFrame(type, mags, out.callId, out.gridSquare, true);
            out.data = bytes("ID:" + out.callId + " " + out.gridSquare + ": ");
            break;
        }
        case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37: case 0x38: {  // ConReq
            std::vector<std::int32_t> mags;
            out.ok = decodeCallsignFrame(type, mags, out.caller, out.target, false);
            // DemodDecode4FSKConReq's statistics, kept whatever AccumulateStats
            // says (and the 4FSK quality sum replaced by this frame's, as
            // upstream does).
            stats_.fsk4Quality = lastRcvdFrameQuality_;
            if (out.ok) {
                out.data = bytes(out.caller + " " + out.target);
                int snDb = 0;
                compute4FskSn(mags, snDb);
                stats_.conReqQuality = lastRcvdFrameQuality_;
                stats_.conReqSn = snDb;
            }
            break;
        }
        case 0x3D:  // PingAck, only in DISC
            out.ok = context.disc && decodePingAck(type, out.snDb, out.quality);
            break;
        case 0x3E:  // Ping, only in DISC with LISTEN on
            if (!context.disc || !context.listen) {
                out.ok = false;
                break;
            }
            {
                std::vector<std::int32_t> mags;
                out.ok = decodeCallsignFrame(type, mags, out.caller, out.target, false);
                out.quality = lastRcvdFrameQuality_;
                stats_.fsk4Quality = lastRcvdFrameQuality_;  // DemodDecode4FSKPing, as for ConReq
                if (out.ok) {
                    compute4FskSn(mags, out.snDb);
                    out.data = bytes(out.caller + " " + out.target + " " + std::to_string(out.snDb) + " " +
                                     std::to_string(out.quality));
                }
            }
            break;
        case 0x48: case 0x49: case 0x4A: case 0x4B: case 0x4C: case 0x4D:  // 4FSK 50/100 baud
        case 0x68: case 0x69: case 0x78: case 0x79:
            out.ok = demodDecode4FskData(type, out.data, constellationQuality);
            break;
        case 0x7A: case 0x7B: case 0x7C: case 0x7D:  // 4FSK 600 baud
            out.ok = decode4Fsk600Data(type, out.data, constellationQuality);
            break;
        case 0x46: case 0x47: case 0x54: case 0x55: case 0x64: case 0x65: case 0x74: case 0x75:  // 16QAM
        case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45:                         // 4PSK, 8PSK
        case 0x50: case 0x51: case 0x52: case 0x53:
        case 0x60: case 0x61: case 0x62: case 0x63: case 0x66: case 0x67:
        case 0x70: case 0x71: case 0x72: case 0x73: case 0x76: case 0x77: {
            const auto info = frameParameters(type);
            if (!info) break;
            // Upstream's Select lists 0x64/65 and 0x74/75 under 16QAM first.
            const bool qamCase = frameType == 0x46 || frameType == 0x47 || frameType == 0x54 || frameType == 0x55 ||
                                 frameType == 0x64 || frameType == 0x65 || frameType == 0x74 || frameType == 0x75;
            if (qamCase != (info->modulation == Modulation::QAM16)) break;  // Decode16QAMData's strMod check
            auto symbols = demodPhaseFrame(*info, constellationQuality);
            bool threw = false;
            out.ok = decodePhaseData(type, *info, symbols, out.data, threw);
            if (threw) {  // upstream: the exception leaves DecodeFrame before the quality update
                out.data.clear();
                return out;
            }
            break;
        }
        case 0xD0:  // experimental sounder: nothing to decode
            out.ok = true;
            break;
        default:
            break;
    }
    if (constellationQuality > 0) lastRcvdFrameQuality_ = constellationQuality;
    out.constellationQuality = constellationQuality;
    return out;
}

}  // namespace ardop::core
