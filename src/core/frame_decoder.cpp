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
                                                   std::uint8_t frameType, bool confirmWithParity) {
    if (dataLen < 0) return std::nullopt;
    const auto noRsLen = static_cast<std::size_t>(dataLen) + 3;
    if (raw.size() < noRsLen) return std::nullopt;  // Array.Copy past the end

    // Upstream's one ReedSoloman8 keeps its previous t if rsLen / 2 is out
    // of range; every caller passes a valid rsLen.
    ReedSolomon8 rs;
    rs.setMaxCorrections(rsLen / 2);
    const CorrectedBlock failed{false, {raw.begin() + 1, raw.begin() + 1 + dataLen}};
    // The guard also refuses a count larger than the data, as upstream's
    // 1.0.3.0 experiment does: no sender makes one.
    const auto deliver = [&](std::span<const std::uint8_t> block) -> std::optional<CorrectedBlock> {
        if (confirmWithParity && block[0] > dataLen) return failed;
        return payload(block);
    };

    const auto noRs = raw.first(noRsLen);
    if (checkCrc16FrameType(noRs, frameType)) {
        if (!confirmWithParity) return payload(noRs);
        const auto confirmed = confirmCrcWithParity(raw, noRsLen, rs, frameType);
        return confirmed ? deliver(*confirmed) : failed;
    }

    const auto decoded = rs.decode(raw);
    if (decoded.data.size() == noRsLen && checkCrc16FrameType(decoded.data, frameType)) return deliver(decoded.data);

    return failed;
}

std::optional<std::vector<std::uint8_t>> confirmCrcWithParity(std::span<const std::uint8_t> raw, std::size_t noRsLen,
                                                              const ReedSolomon8& rs, std::uint8_t frameType) {
    if (raw.size() < noRsLen) return std::nullopt;
    const auto message = raw.first(noRsLen);
    if (rs.isCodeword(raw)) return std::vector<std::uint8_t>(message.begin(), message.end());
    // Errors the CRC did not see.  RSDecode reports success for a codeword
    // as well as for a correction, but `raw` is not one, so success here is
    // a correction; the CRC must then check the corrected block too.
    const auto decoded = rs.decode(raw);
    if (!decoded.corrected || decoded.data.size() < noRsLen) return std::nullopt;
    const auto block = std::span<const std::uint8_t>(decoded.data).first(noRsLen);
    if (!checkCrc16FrameType(block, frameType)) return std::nullopt;
    return std::vector<std::uint8_t>(block.begin(), block.end());
}

}  // namespace ardop::core
