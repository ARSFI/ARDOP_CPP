// Port of ReedSoloman8.vb generate_gf / gen_poly / encode_rs / RSEncode.

#include "ardop/core/reed_solomon.hpp"

namespace ardop::core {
namespace {

constexpr int kMm = 8;
constexpr int kNn = ReedSolomon8::kSymbols;

struct GaloisField {
    std::array<int, kNn + 1> alphaTo{};  // index -> polynomial form
    std::array<int, kNn + 1> indexOf{};  // polynomial -> index form; indexOf[0] = -1
};

// generate_gf() with pp8 = {1, 0, 1, 1, 1, 0, 0, 0, 1}.
constexpr GaloisField makeField() {
    constexpr std::array<int, kMm + 1> pp{1, 0, 1, 1, 1, 0, 0, 0, 1};
    GaloisField gf;
    int mask = 1;
    gf.alphaTo[kMm] = 0;
    for (int i = 0; i < kMm; ++i) {
        gf.alphaTo[static_cast<std::size_t>(i)] = mask;
        gf.indexOf[static_cast<std::size_t>(mask)] = i;
        if (pp[static_cast<std::size_t>(i)] != 0) gf.alphaTo[kMm] ^= mask;
        mask <<= 1;
    }
    gf.indexOf[static_cast<std::size_t>(gf.alphaTo[kMm])] = kMm;
    mask >>= 1;
    for (int i = kMm + 1; i < kNn; ++i) {
        const int prev = gf.alphaTo[static_cast<std::size_t>(i - 1)];
        gf.alphaTo[static_cast<std::size_t>(i)] = prev >= mask ? gf.alphaTo[kMm] ^ ((prev ^ mask) << 1) : prev << 1;
        gf.indexOf[static_cast<std::size_t>(gf.alphaTo[static_cast<std::size_t>(i)])] = i;
    }
    gf.indexOf[0] = -1;
    return gf;
}

constexpr GaloisField kGf = makeField();

constexpr int alphaTo(int i) noexcept { return kGf.alphaTo[static_cast<std::size_t>(i)]; }
constexpr int indexOf(int v) noexcept { return kGf.indexOf[static_cast<std::size_t>(v)]; }

}  // namespace

void ReedSolomon8::setMaxCorrections(int t) noexcept {
    if (t < 1 || t > (kNn - 1) / 2) return;
    tt_ = t;
    const int parity = 2 * t;  // nn - kk

    // gen_poly(): product of (X + alpha^i), i = 1 .. 2t.
    auto& gg = generator_;
    gg.fill(0);
    gg[0] = 2;
    gg[1] = 1;
    for (int i = 2; i <= parity; ++i) {
        gg[static_cast<std::size_t>(i)] = 1;
        for (int j = i - 1; j > 0; --j) {
            const auto uj = static_cast<std::size_t>(j);
            gg[uj] = gg[uj] != 0 ? gg[uj - 1] ^ alphaTo((indexOf(gg[uj]) + i) % kNn) : gg[uj - 1];
        }
        gg[0] = alphaTo((indexOf(gg[0]) + i) % kNn);
    }
    for (int i = 0; i <= parity; ++i) gg[static_cast<std::size_t>(i)] = indexOf(gg[static_cast<std::size_t>(i)]);
}

std::optional<std::vector<std::uint8_t>> ReedSolomon8::encode(std::span<const std::uint8_t> message) const {
    if (tt_ == 0) return std::nullopt;
    const int parity = 2 * tt_;
    const auto kk = static_cast<std::size_t>(kNn - parity);
    if (message.size() > kk) return std::nullopt;

    // RSEncode copies the message to the end of data[]; the leading
    // (shortened) symbols are zero.  encode_rs() then runs the feedback
    // register from data[kk-1] down to data[0].
    std::array<int, kNn> data{};
    const std::size_t start = kk - message.size();
    for (std::size_t i = 0; i < message.size(); ++i) data[start + i] = message[i];

    std::array<int, kNn> bb{};
    const auto np = static_cast<std::size_t>(parity);
    for (std::size_t i = kk; i-- > 0;) {
        const int feedback = indexOf(data[i] ^ bb[np - 1]);
        if (feedback != -1) {
            for (std::size_t j = np - 1; j > 0; --j) {
                bb[j] = generator_[j] != -1 ? bb[j - 1] ^ alphaTo((generator_[j] + feedback) % kNn) : bb[j - 1];
            }
            bb[0] = alphaTo((generator_[0] + feedback) % kNn);
        } else {
            for (std::size_t j = np - 1; j > 0; --j) bb[j] = bb[j - 1];
            bb[0] = 0;
        }
    }

    std::vector<std::uint8_t> out(message.begin(), message.end());
    out.reserve(message.size() + np);
    for (std::size_t i = 0; i < np; ++i) out.push_back(static_cast<std::uint8_t>(bb[i]));
    return out;
}

}  // namespace ardop::core
