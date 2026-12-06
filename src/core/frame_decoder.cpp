// Port of the byte-level receive helpers in DemodulateDecode12K.vb.

#include "ardop/core/frame_decoder.hpp"

#include "ardop/core/crc.hpp"
#include "ardop/core/reed_solomon.hpp"

namespace ardop::core {
namespace {

// ReDim bytCorrectedData(count - 1); Array.Copy(src, 1, ..., count).
std::optional<CorrectedBlock> payload(std::span<const std::uint8_t> noRs) {
    const std::size_t count = noRs[0];
    if (count > noRs.size() - 1) return std::nullopt;  // ArgumentException
    return CorrectedBlock{true, {noRs.begin() + 1, noRs.begin() + 1 + static_cast<std::ptrdiff_t>(count)}};
}

}  // namespace

std::optional<CorrectedBlock> correctRawDataWithRs(std::span<const std::uint8_t> raw, int dataLen, int rsLen,
                                                   std::uint8_t frameType) {
    if (dataLen < 0) return std::nullopt;
    const auto noRsLen = static_cast<std::size_t>(dataLen) + 3;
    if (raw.size() < noRsLen) return std::nullopt;  // Array.Copy past the end

    const auto noRs = raw.first(noRsLen);
    if (checkCrc16FrameType(noRs, frameType)) return payload(noRs);

    // Upstream's one ReedSoloman8 keeps its previous t if rsLen / 2 is out
    // of range; every caller passes a valid rsLen.
    ReedSolomon8 rs;
    rs.setMaxCorrections(rsLen / 2);
    const auto decoded = rs.decode(raw);
    if (decoded.data.size() == noRsLen && checkCrc16FrameType(decoded.data, frameType)) return payload(decoded.data);

    return CorrectedBlock{false, {raw.begin() + 1, raw.begin() + 1 + dataLen}};
}

}  // namespace ardop::core
