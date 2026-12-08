// Reed-Solomon over GF(2^8): port of ReedSoloman8.vb (ARDOP_Win 1.0.2.9),
// itself Rick Muething's VB translation of Simon Rockliff's 1991 C code.
//
// Field polynomial x^8 + x^4 + x^3 + x^2 + 1, alpha = 2, generator roots
// alpha^1 .. alpha^(2t).  Codes are shortened: a message shorter than
// 255 - 2t is treated as having leading zeros, which are not sent.  The
// codeword is the message followed by the parity symbols bb[0] .. bb[2t-1].
//
// The decoder is Rockliff's Berlekamp iteration, kept literally: upstream
// lays the received bytes out differently from the encoder's polynomial, and
// the RS vectors (data-rs-correctable / data-rs-excess) pin the result.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace ardop::core {

class ReedSolomon8 {
public:
    static constexpr int kSymbols = 255;  // nn

    /// MaxCorrections setter: t in 1 .. 127; other values are ignored, as
    /// upstream ignores them.
    void setMaxCorrections(int t) noexcept;
    [[nodiscard]] int maxCorrections() const noexcept { return tt_; }

    /// RSEncode: message followed by 2t parity bytes.  std::nullopt if t is
    /// not set yet (upstream would throw) or the message is longer than
    /// 255 - 2t (upstream returns Nothing).
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> encode(std::span<const std::uint8_t> message) const;

    struct Decoded {
        std::vector<std::uint8_t> data;  // message without parity (empty on a length error)
        bool corrected = false;          // blnCorrected
    };
    /// RSDecode: the message part of `received` (message + 2t parity),
    /// corrected if decode_rs could; otherwise the received message bytes
    /// unchanged and corrected = false.  As upstream, "corrected" can be
    /// wrong, so callers confirm with the CRC.  Lengths outside 2t+1 .. 255
    /// give an empty message.
    [[nodiscard]] Decoded decode(std::span<const std::uint8_t> received) const;

    /// True if `block` (message + 2t parity) is a codeword: its parity is
    /// what encode() gives for its message.  Not in upstream; the receive
    /// guard of plan 05 item 16 (confirmCrcWithParity) uses it.
    [[nodiscard]] bool isCodeword(std::span<const std::uint8_t> block) const;

private:
    int tt_ = 0;
    std::array<int, kSymbols + 1> generator_{};  // gg, index form, 2t + 1 terms
};

}  // namespace ardop::core
