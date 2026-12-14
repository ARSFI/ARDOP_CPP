// Reed-Solomon decoding and block correction (src/core/reed_solomon.cpp,
// frame_decoder.cpp) on received bytes the demodulators could produce: any
// byte values, for every frame type's block layout.
//
// A crash found by fuzzing goes into fuzz/corpus/reed_solomon/ with its fix
// (block-50-count-past-block and block-70-count-past-block: issue 34).
//
// Input: a frame type byte, then the raw block (count byte, data, CRC16,
// parity), zero-padded to the frame's length; then a t (1..127) and any
// further bytes for a bare RSDecode of up to 255 symbols.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "ardop/core/crc.hpp"
#include "ardop/core/frame_decoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "fuzz_input.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    ardop::fuzz::Input in(data, size);

    // CorrectRawDataWithRS with a frame's own lengths, as the demodulators
    // call it: as 1.0.2.9, then with the receive guard.
    const auto frameType = in.byte();
    if (const auto p = ardop::core::frameParameters(frameType); p && p->rsLength > 0) {
        const auto dataLen = static_cast<std::size_t>(p->dataLength);
        const auto noRsLen = dataLen + 3;
        std::vector<std::uint8_t> raw(noRsLen + static_cast<std::size_t>(p->rsLength), 0);
        const auto got = in.bytes(raw.size());
        std::copy(got.begin(), got.end(), raw.begin());

        // 1.0.2.9 trusts the count byte of any block whose CRC checks, as
        // received or after RSDecode.  ARDOP 1's CRC is weak, so a damaged
        // block can check with a count the block cannot hold: up to
        // dataLen + 2 it delivers CRC bytes as data, and past that upstream
        // throws (std::nullopt here; the demodulators fail the block).
        // Nothing else has no answer.
        std::vector<std::uint8_t> block(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(noRsLen));
        if (!ardop::core::checkCrc16FrameType(block, frameType)) {
            ardop::core::ReedSolomon8 blockRs;
            blockRs.setMaxCorrections(p->rsLength / 2);
            block = blockRs.decode(raw).data;
        }
        const bool crcChecks = block.size() == noRsLen && ardop::core::checkCrc16FrameType(block, frameType);
        const bool countPastBlock = crcChecks && block[0] > dataLen + 2;

        const auto r = ardop::core::correctRawDataWithRs(raw, p->dataLength, p->rsLength, frameType);
        if (r.has_value() == countPastBlock) std::abort();
        if (r && r->ok != crcChecks) std::abort();
        if (r && r->data.size() != (r->ok ? block[0] : dataLen)) std::abort();

        // The guard (confirmCrcWithParity) refuses a count larger than the
        // data, so it always has an answer and never delivers CRC bytes.
        const auto guarded = ardop::core::correctRawDataWithRs(raw, p->dataLength, p->rsLength, frameType, true);
        if (!guarded) std::abort();
        if (guarded->ok ? guarded->data.size() > dataLen : guarded->data.size() != dataLen) std::abort();
    }

    // RSDecode alone, any t and any length.
    ardop::core::ReedSolomon8 rs;
    rs.setMaxCorrections(1 + in.byte() % 127);
    const auto received = in.bytes(255);
    const auto decoded = rs.decode(received);
    if (decoded.data.size() > received.size()) std::abort();
    if (const auto parity = static_cast<std::size_t>(2 * rs.maxCorrections()); received.size() > parity &&
                                                                                !decoded.data.empty() &&
                                                                                decoded.data.size() != received.size() - parity)
        std::abort();
    return 0;
}
