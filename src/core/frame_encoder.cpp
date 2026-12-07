// Port of the frame encoders in EncodeModulate.vb.  See frame_encoder.hpp.

#include "ardop/core/frame_encoder.hpp"

#include <algorithm>
#include <string>

#include "ardop/core/callsign.hpp"
#include "ardop/core/crc.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "ardop/core/vb.hpp"

namespace ardop::core {
namespace {

// One RS block: count byte, `blockData` bytes of data (zero padded), CRC16
// with the frame type, then the parity from `rs`.  Takes up to blockData
// bytes from `data` starting at `pos` and advances `pos`.
bool appendBlock(EncodedFrame& out, const ReedSolomon8& rs, std::uint8_t frameType,
                 std::span<const std::uint8_t> data, std::size_t& pos, std::size_t blockData) {
    std::vector<std::uint8_t> block(blockData + 3, 0);
    const std::size_t count = std::min(blockData, data.size() - pos);
    block[0] = static_cast<std::uint8_t>(count);
    std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(pos), count, block.begin() + 1);
    pos += count;
    genCrc16FrameType(block, 0, blockData, frameType);
    const auto coded = rs.encode(block);
    if (!coded) return false;
    out.insert(out.end(), coded->begin(), coded->end());
    return true;
}

EncodedFrame header(std::uint8_t frameType, std::uint8_t sessionId) {
    return {frameType, static_cast<std::uint8_t>(frameType ^ sessionId)};
}

std::string upperTrimmed(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || (s.front() >= '\t' && s.front() <= '\r'))) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || (s.back() >= '\t' && s.back() <= '\r'))) s.remove_suffix(1);
    std::string out(s);
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return out;
}

// Two compressed callsigns (or callsign + grid) with 4 RS parity bytes, as
// the ConReq, Ping and ID frames carry them.
std::optional<EncodedFrame> twoFieldFrame(std::uint8_t frameType, const Packed6& first,
                                          const std::optional<Packed6>& second) {
    std::array<std::uint8_t, 12> body{};
    std::copy(first.begin(), first.end(), body.begin());
    if (second) std::copy(second->begin(), second->end(), body.begin() + 6);
    ReedSolomon8 rs;
    rs.setMaxCorrections(2);
    const auto coded = rs.encode(body);
    if (!coded) return std::nullopt;
    EncodedFrame out = header(frameType, kUnconnectedSessionId);
    out.insert(out.end(), coded->begin(), coded->end());
    return out;
}

// bytReturn(0) = base + Max(0, CInt(intQuality / 2) - 19): an Integer stored
// in a Byte, which throws above 255.
std::optional<EncodedFrame> ackNak(int base, int quality, std::uint8_t sessionId) {
    const int type = base + std::max(0, vb::cint(quality / 2.0) - 19);
    if (type > 255) return std::nullopt;
    return header(static_cast<std::uint8_t>(type), sessionId);
}

}  // namespace

std::optional<EncodedFrame> encodePskQam(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                         std::uint8_t sessionId) {
    const auto info = frameParameters(frameType);
    if (!info || info->dataLength == 0 || data.empty()) return std::nullopt;
    const auto dataLen = static_cast<std::size_t>(info->dataLength);
    const auto carriers = static_cast<std::size_t>(info->numCarriers);
    if (data.size() > carriers * dataLen) return std::nullopt;

    ReedSolomon8 rs;
    rs.setMaxCorrections(info->rsLength / 2);
    EncodedFrame out = header(frameType, sessionId);
    out.reserve(2 + carriers * (dataLen + static_cast<std::size_t>(info->rsLength) + 3));
    std::size_t pos = 0;
    for (std::size_t car = 0; car < carriers; ++car)
        if (!appendBlock(out, rs, frameType, data, pos, dataLen)) return std::nullopt;
    return out;
}

std::optional<EncodedFrame> encodeFskData(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                          std::uint8_t sessionId) {
    const auto info = frameParameters(frameType);
    if (!info || info->dataLength == 0 || data.empty()) return std::nullopt;
    const auto dataLen = static_cast<std::size_t>(info->dataLength);
    const auto carriers = static_cast<std::size_t>(info->numCarriers);
    data = data.first(std::min(data.size(), carriers * dataLen));  // upstream ignores the excess

    ReedSolomon8 rs;
    EncodedFrame out = header(frameType, sessionId);
    std::size_t pos = 0;
    if (info->baud < 600 || info->dataLength < 600) {
        rs.setMaxCorrections(info->rsLength / 2);
        for (std::size_t car = 0; car < carriers; ++car)
            if (!appendBlock(out, rs, frameType, data, pos, dataLen)) return std::nullopt;
    } else {
        // 4FSK.2000.600: three blocks of 200 data + 50 parity bytes.
        rs.setMaxCorrections(info->rsLength / 6);
        for (int block = 0; block < 3; ++block)
            if (!appendBlock(out, rs, frameType, data, pos, dataLen / 3)) return std::nullopt;
    }
    return out;
}

std::optional<EncodedFrame> encodeDataFrame(std::uint8_t frameType, std::span<const std::uint8_t> data,
                                            std::uint8_t sessionId) {
    const auto info = frameParameters(frameType);
    if (!info) return std::nullopt;
    return info->modulation == Modulation::FSK4 ? encodeFskData(frameType, data, sessionId)
                                                : encodePskQam(frameType, data, sessionId);
}

std::optional<EncodedFrame> encodeControl(std::uint8_t frameType, std::uint8_t sessionId) {
    if (!isShortControlFrame(frameType)) return std::nullopt;
    return header(frameType, sessionId);
}

std::optional<EncodedFrame> encodeDataAck(int quality, std::uint8_t sessionId) { return ackNak(0xE0, quality, sessionId); }

std::optional<EncodedFrame> encodeDataNak(int quality, std::uint8_t sessionId) { return ackNak(0x00, quality, sessionId); }

std::optional<EncodedFrame> encodeConAckWithTiming(std::uint8_t frameType, int receivedLeaderMs,
                                                   std::uint8_t sessionId) {
    if (frameType < 0x39 || frameType > 0x3C) return std::nullopt;
    // CByte(Min(255, Round(ms / 10))), forced to 0 outside 0..2550 ms.
    // (Upstream converts before the range check and throws below -5 ms.)
    std::uint8_t timing = 0;
    if (receivedLeaderMs >= 0 && receivedLeaderMs <= 2550)
        timing = vb::cbyte(std::min(255.0, vb::round(receivedLeaderMs / 10.0)));
    EncodedFrame out = header(frameType, sessionId);
    out.insert(out.end(), 3, timing);
    return out;
}

std::optional<EncodedFrame> encodePingAck(std::uint8_t frameType, int snDb, int quality) {
    if (frameType != 0x3D) return std::nullopt;
    int value = snDb >= 21 ? 0xF8 : ((snDb + 10) & 0x1F) << 3;
    // + (Max(0, Round((Q - 30) / 10)) And 7): Double And Integer goes through CLng.
    value += static_cast<int>(vb::clng(std::max(0.0, vb::round((quality - 30) / 10.0))) & 0x7);
    EncodedFrame out = header(frameType, kUnconnectedSessionId);
    out.insert(out.end(), 3, static_cast<std::uint8_t>(value));
    return out;
}

std::optional<EncodedFrame> encodeConRequest(std::string_view myCallsign, std::string_view targetCallsign,
                                             std::string_view bandwidth) {
    if (upperTrimmed(targetCallsign) == "CQ") {
        if (!isValidCallsignSyntax(myCallsign)) return std::nullopt;
    } else if (!(isValidCallsignSyntax(targetCallsign) || isValidCallsignSyntax(myCallsign))) {
        return std::nullopt;  // upstream needs only one of the two to be valid
    }
    std::string bwUpper(bandwidth);
    for (char& c : bwUpper)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    std::uint8_t type = 0;
    if (std::string_view(bwUpper).starts_with("200M")) type = 0x31;
    else if (std::string_view(bwUpper).starts_with("500M")) type = 0x32;
    else if (bandwidth.starts_with("1000M")) type = 0x33;
    else if (bandwidth.starts_with("2000M")) type = 0x34;
    else if (bandwidth.starts_with("200F")) type = 0x35;
    else if (bandwidth.starts_with("500F")) type = 0x36;
    else if (bandwidth.starts_with("1000F")) type = 0x37;
    else if (bandwidth.starts_with("2000F")) type = 0x38;
    else return std::nullopt;

    const auto me = compressCallsign(myCallsign);
    const auto target = compressCallsign(targetCallsign);
    if (!me || !target) return std::nullopt;
    return twoFieldFrame(type, *me, target);
}

std::optional<EncodedFrame> encodePing(std::string_view myCallsign, std::string_view targetCallsign) {
    if (!(isValidCallsignSyntax(targetCallsign) || isValidCallsignSyntax(myCallsign))) return std::nullopt;
    const auto me = compressCallsign(myCallsign);
    const auto target = compressCallsign(targetCallsign);
    if (!me || !target) return std::nullopt;
    return twoFieldFrame(0x3E, *me, target);
}

std::optional<EncodedFrame> encodeIdFrame(std::string_view myCallsign, std::string_view gridSquare) {
    if (!isValidCallsignSyntax(myCallsign)) return std::nullopt;
    const auto me = compressCallsign(myCallsign);
    if (!me) return std::nullopt;
    std::string padded(gridSquare);
    if (padded.size() < 8) padded.append(8 - padded.size(), ' ');
    const auto grid = compressGridSquare(padded);
    if (!grid) return std::nullopt;  // over 8 characters: upstream's Array.Copy(Nothing) throws, caught
    return twoFieldFrame(0x30, *me, grid);
}

}  // namespace ardop::core
