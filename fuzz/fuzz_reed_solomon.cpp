// Reed-Solomon decoding and block correction (src/core/reed_solomon.cpp,
// frame_decoder.cpp) on received bytes the demodulators could produce: any
// byte values, for every frame type's block layout.
//
// Input: a frame type byte, then the raw block (count byte, data, CRC16,
// parity), zero-padded to the frame's length; then a t (1..127) and any
// further bytes for a bare RSDecode of up to 255 symbols.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

#include "ardop/core/frame_decoder.hpp"
#include "ardop/core/frame_info.hpp"
#include "ardop/core/reed_solomon.hpp"
#include "fuzz_input.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    ardop::fuzz::Input in(data, size);

    // CorrectRawDataWithRS with a frame's own lengths, as the demodulators
    // call it.
    const auto frameType = in.byte();
    if (const auto p = ardop::core::frameParameters(frameType); p && p->rsLength > 0) {
        const auto length = static_cast<std::size_t>(p->dataLength + 3 + p->rsLength);
        std::vector<std::uint8_t> raw(length, 0);
        const auto got = in.bytes(length);
        std::copy(got.begin(), got.end(), raw.begin());
        const auto r = ardop::core::correctRawDataWithRs(raw, p->dataLength, p->rsLength, frameType);
        if (!r) std::abort();  // the block is long enough, so it always has an answer
        if (r->ok ? r->data.size() > static_cast<std::size_t>(p->dataLength)
                  : r->data.size() != static_cast<std::size_t>(p->dataLength))
            std::abort();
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
