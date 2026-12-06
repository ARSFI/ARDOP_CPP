// Byte-level pieces of the receive path in DemodulateDecode12K.vb
// (ARDOP_Win 1.0.2.9): what happens to demodulated bytes before they reach
// the protocol.  The demodulators that produce the bytes come later.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ardop::core {

struct CorrectedBlock {
    bool ok = false;                 // CorrectRawDataWithRS's return value
    std::vector<std::uint8_t> data;  // bytCorrectedData
};

/// CorrectRawDataWithRS: one RS block (count byte, dataLen data bytes, CRC16
/// with the frame type, rsLen parity).  If the CRC already checks, the data
/// is returned as is; otherwise RSDecode with t = rsLen / 2, confirmed by the
/// CRC.  On failure `data` is the dataLen raw data bytes and ok is false.
/// std::nullopt where upstream throws to its caller: `raw` shorter than
/// dataLen + 3, or a count byte larger than dataLen + 2 with a valid CRC.
std::optional<CorrectedBlock> correctRawDataWithRs(std::span<const std::uint8_t> raw, int dataLen, int rsLen,
                                                   std::uint8_t frameType);

}  // namespace ardop::core
