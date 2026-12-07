// VB's Rnd (Microsoft.VisualBasic.VBMath.Rnd): a 24-bit LCG returning
// Single.  ARDOP_Win never calls Randomize, so every run starts from VB's
// initial seed; Rnd(negative) reseeds from the Single's bits.  Used by the
// protocol's randomised repeat intervals and by the test channel's noise.
#pragma once

#include <bit>
#include <cstdint>

namespace ardop::vb {

class Random {
public:
    /// Rnd(number): number > 0 (or omitted) gives the next value, 0 the
    /// last one again, a negative number reseeds from it first.
    float rnd(float number = 1.0f) noexcept {
        if (number != 0.0f) {
            if (number < 0.0f) {
                const auto bits = static_cast<std::int64_t>(std::bit_cast<std::uint32_t>(number));
                seed_ = static_cast<std::int32_t>((bits + (bits >> 24)) & 0xFFFFFF);
            }
            seed_ = static_cast<std::int32_t>((static_cast<std::int64_t>(seed_) * 16598013 + 12820163) & 0xFFFFFF);
        }
        return static_cast<float>(seed_) / 16777216.0f;
    }
    double uniform() noexcept { return static_cast<double>(rnd(1.0f)); }

private:
    std::int32_t seed_ = 0x50000;
};

}  // namespace ardop::vb
