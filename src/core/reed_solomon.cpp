// Port of ReedSoloman8.vb generate_gf / gen_poly / encode_rs / RSEncode /
// decode_rs / RSDecode.
//
// Reed-Solomon coder by Simon Rockliff, University of Adelaide (1989/1991),
// translated to VB by Rick Muething, KN6KB, for ARDOP.  Rockliff's notice,
// which ReedSoloman8.vb retains and so must this file:
//
//   This program may be freely modified and/or given to whoever wants it.
//   A condition of such distribution is that the author's contribution be
//   acknowledged by his name being left in the comments heading the program,
//   however no responsibility is accepted for any financial or other loss which
//   may result from some unforseen errors or malfunctioning of the program
//   during use.
//   Simon Rockliff, 26th June 1991

#include "ardop/core/reed_solomon.hpp"

#include <algorithm>
#include <stdexcept>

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

namespace {

// decode_rs(), with recd[] in index form on entry and polynomial form on
// exit.  Returns blnErrorsCorrected.  Arrays use checked access: upstream
// runs inside Try/Catch, and an out-of-range index (possible in the elp
// update with many errors) ends the decode with blnErrorsCorrected False.
bool decodeRs(std::vector<int>& recd, int tt) {
    const int nk = 2 * tt;  // nn - kk
    auto sz = [](int n) { return static_cast<std::size_t>(n); };
    std::vector<std::vector<int>> elp(sz(nk + 2), std::vector<int>(sz(nk), 0));
    std::vector<int> d(sz(nk + 2)), l(sz(nk + 2)), uLu(sz(nk + 2)), s(sz(nk + 2));
    std::vector<int> root(sz(tt)), loc(sz(tt)), z(sz(tt + 1)), err(sz(kNn)), reg(sz(tt + 1));
    auto at = [](auto& v, int i) -> auto& { return v.at(static_cast<std::size_t>(i)); };
    auto E = [&](int r, int c) -> int& { return elp.at(static_cast<std::size_t>(r)).at(static_cast<std::size_t>(c)); };
    auto toPolynomial = [&] {
        for (int i = 0; i < kNn; ++i) at(recd, i) = at(recd, i) != -1 ? alphaTo(at(recd, i)) : 0;
    };

    // Syndromes, index form.
    bool synError = false;
    for (int i = 1; i <= nk; ++i) {
        int si = 0;
        for (int j = 0; j < kNn; ++j)
            if (at(recd, j) != -1) si ^= alphaTo((at(recd, j) + i * j) % kNn);
        if (si != 0) synError = true;
        at(s, i) = indexOf(si);
    }
    if (!synError) {
        toPolynomial();
        return true;
    }

    // Berlekamp iteration.
    d[0] = 0;
    d[1] = s[1];
    E(0, 0) = 0;
    E(1, 0) = 1;
    for (int i = 1; i < nk; ++i) {
        E(0, i) = -1;
        E(1, i) = 0;
    }
    l[0] = 0;
    l[1] = 0;
    uLu[0] = -1;
    uLu[1] = 0;
    int u = 0;
    for (;;) {
        ++u;
        if (at(d, u) == -1) {
            at(l, u + 1) = at(l, u);
            for (int i = 0; i <= at(l, u); ++i) {
                E(u + 1, i) = E(u, i);
                E(u, i) = indexOf(E(u, i));
            }
        } else {
            int q = u - 1;
            while (at(d, q) == -1 && q > 0) --q;
            if (q > 0) {
                int j = q;
                do {
                    --j;
                    if (at(d, j) != -1 && at(uLu, q) < at(uLu, j)) q = j;
                } while (j > 0);
            }
            at(l, u + 1) = at(l, u) > at(l, q) + u - q ? at(l, u) : at(l, q) + u - q;
            for (int i = 0; i < nk; ++i) E(u + 1, i) = 0;
            for (int i = 0; i <= at(l, q); ++i)
                if (E(q, i) != -1) E(u + 1, i + u - q) = alphaTo((at(d, u) + kNn - at(d, q) + E(q, i)) % kNn);
            for (int i = 0; i <= at(l, u); ++i) {
                E(u + 1, i) ^= E(u, i);
                E(u, i) = indexOf(E(u, i));
            }
        }
        at(uLu, u + 1) = u - at(l, u + 1);
        if (u < nk) {
            int du = at(s, u + 1) != -1 ? alphaTo(at(s, u + 1)) : 0;
            for (int i = 1; i <= at(l, u + 1); ++i)
                if (at(s, u + 1 - i) != -1 && E(u + 1, i) != 0)
                    du ^= alphaTo((at(s, u + 1 - i) + indexOf(E(u + 1, i))) % kNn);
            at(d, u + 1) = indexOf(du);
        }
        if (!(u < nk && at(l, u + 1) <= tt)) break;
    }
    ++u;
    const int lu = at(l, u);
    if (lu > tt) {  // elp degree > t: cannot correct
        toPolynomial();
        return false;
    }

    for (int i = 0; i <= lu; ++i) E(u, i) = indexOf(E(u, i));
    // Chien search.
    for (int i = 1; i <= lu; ++i) at(reg, i) = E(u, i);
    int count = 0;
    for (int i = 1; i <= kNn; ++i) {
        int q = 1;
        for (int j = 1; j <= lu; ++j) {
            if (at(reg, j) != -1) {
                at(reg, j) = (at(reg, j) + j) % kNn;
                q ^= alphaTo(at(reg, j));
            }
        }
        if (q == 0) {
            at(root, count) = i;
            at(loc, count) = kNn - i;
            ++count;
        }
    }
    if (count != lu) {  // roots != degree: more than t errors
        toPolynomial();
        return false;
    }

    // Forney: z(x), then the error values.
    for (int i = 1; i <= lu; ++i) {
        const int si = at(s, i);
        const int ei = E(u, i);
        int zi;
        if (si != -1 && ei != -1) zi = alphaTo(si) ^ alphaTo(ei);
        else if (si != -1) zi = alphaTo(si);
        else if (ei != -1) zi = alphaTo(ei);
        else zi = 0;
        for (int j = 1; j < i; ++j)
            if (at(s, j) != -1 && E(u, i - j) != -1) zi ^= alphaTo((E(u, i - j) + at(s, j)) % kNn);
        at(z, i) = indexOf(zi);
    }
    for (int i = 0; i < kNn; ++i) at(err, i) = 0;
    toPolynomial();
    for (int i = 0; i < lu; ++i) {
        const int li = at(loc, i);
        at(err, li) = 1;
        for (int j = 1; j <= lu; ++j)
            if (at(z, j) != -1) at(err, li) ^= alphaTo((at(z, j) + j * at(root, i)) % kNn);
        if (at(err, li) != 0) {
            at(err, li) = indexOf(at(err, li));
            int q = 0;
            for (int j = 0; j < lu; ++j)
                if (j != i) q += indexOf(1 ^ alphaTo((at(loc, j) + at(root, i)) % kNn));
            q %= kNn;
            at(err, li) = alphaTo((at(err, li) - q + kNn) % kNn);
            at(recd, li) ^= at(err, li);
        }
    }
    return true;
}

}  // namespace

ReedSolomon8::Decoded ReedSolomon8::decode(std::span<const std::uint8_t> received) const {
    Decoded out;
    const auto len = static_cast<int>(received.size());
    if (tt_ == 0 || len > kNn || len < 1 + 2 * tt_) return out;  // upstream logs and returns an empty array
    const auto messageLen = received.size() - static_cast<std::size_t>(2 * tt_);
    const auto start = static_cast<std::size_t>(kNn - len);

    std::vector<int> recd(kNn);
    for (std::size_t j = 0; j < kNn; ++j) recd[j] = indexOf(j < start ? 0 : received[j - start]);

    bool corrected = false;
    try {
        corrected = decodeRs(recd, tt_);
    } catch (const std::out_of_range&) {
        corrected = false;  // decode_rs's Catch; blnErrorsCorrected is still False
    }
    out.corrected = corrected;
    if (corrected) {
        out.data.resize(messageLen);
        for (std::size_t i = 0; i < messageLen; ++i) out.data[i] = static_cast<std::uint8_t>(recd[i + start]);
    } else {
        out.data.assign(received.begin(), received.begin() + static_cast<std::ptrdiff_t>(messageLen));
    }
    return out;
}

bool ReedSolomon8::isCodeword(std::span<const std::uint8_t> block) const {
    const auto parity = static_cast<std::size_t>(2 * tt_);
    if (tt_ == 0 || block.size() <= parity) return false;
    const auto encoded = encode(block.first(block.size() - parity));
    return encoded && std::ranges::equal(*encoded, block);
}

}  // namespace ardop::core

