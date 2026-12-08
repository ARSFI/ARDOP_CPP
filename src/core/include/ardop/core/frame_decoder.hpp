// Byte-level pieces of the receive path in DemodulateDecode12K.vb
// (ARDOP_Win 1.0.2.9): what happens to demodulated bytes before they reach
// the protocol.  The demodulators that produce the bytes come later.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ardop::core {

class ReedSolomon8;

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
/// `confirmWithParity`: the receive guard (confirmCrcWithParity, and no
/// count larger than dataLen), off as 1.0.2.9 by default.
std::optional<CorrectedBlock> correctRawDataWithRs(std::span<const std::uint8_t> raw, int dataLen, int rsLen,
                                                   std::uint8_t frameType, bool confirmWithParity = false);

/// The receive guard of plan 05 item 16, a deviation from 1.0.2.9.
///
/// 1.0.2.9 accepts a block as received whenever its CRC checks, before
/// Reed-Solomon.  ARDOP 1's CRC (intPoly &H8810) is x^4 (x^12 + x^11 + x^7
/// + 1): random symbol errors pass it about 1 time in 3,700, and two bit
/// errors 1,016 bits apart always do.  Upstream's 1.0.3.0 "lab experiment"
/// (8f6ebc5) and ardopcf since 1.0.4.1.3 (9b07267) decode with RS first;
/// this has the same outcomes.  It is called once the CRC of `raw`'s first
/// `noRsLen` bytes has checked (`raw` is those bytes and the 2t parity, t
/// set in `rs`), and it trusts that CRC only if the parity agrees too:
/// - `raw` is a codeword: its first noRsLen bytes, exactly as upstream;
/// - otherwise RSDecode must correct it and the corrected block's CRC check:
///   the corrected noRsLen bytes;
/// - otherwise std::nullopt: the block fails (an ARQ frame is NAKed).
[[nodiscard]] std::optional<std::vector<std::uint8_t>> confirmCrcWithParity(std::span<const std::uint8_t> raw,
                                                                            std::size_t noRsLen,
                                                                            const ReedSolomon8& rs,
                                                                            std::uint8_t frameType);

}  // namespace ardop::core
