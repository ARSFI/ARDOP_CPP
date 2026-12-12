// FFTOoura.vb (ARDOP_Win 1.9.0.595): upstream's replacement for
// FFT.FourierTransform since 2026-11-30.  Used here in place of 1.0.2.9's
// FFT.vb, whose code states no licence (docs/PORTING.md), by the busy
// detector and the waterfall.  A real-input forward transform is one Ooura
// real FFT (rdft from Takuya Ooura's fft4g.c, via upstream's VB port); a
// complex or inverse transform combines two by linearity; n = 2 or 4 is a
// direct DFT.  Same sign convention as FFT.vb: forward
// X(k) = sum x(j) exp(+2 pi i jk/n), inverse divided by n.
//
// Bit-exact with FFTOoura.vb: the same tables (built with the platform's
// sin/cos/atan) and the same operation order.
#pragma once

#include <span>
#include <vector>

namespace ardop::core {

/// FFTOoura.RealFft: one transform size n (a power of two, at least 8).
class OouraRealFft {
public:
    /// Builds the tables (makewt, makect).  n must be a power of two >= 8.
    explicit OouraRealFft(int n);

    [[nodiscard]] int size() const noexcept { return n_; }

    /// Forward: in place, Ooura's packed layout (a[0] = R(0), a[1] = R(n/2),
    /// a[2k] = R(k), a[2k+1] = I(k)).
    void forward(std::span<double> a);

    /// RealTransform: re and im (n each) as FFT.FourierTransform gives them
    /// for real input; the upper half is the conjugate of the lower.  `in`
    /// may alias the outputs.
    void realTransform(std::span<const double> in, std::span<double> re, std::span<double> im);

private:
    int n_, nw_, nc_;
    std::vector<int> ip_;
    std::vector<double> w_, c_, work_;
};

/// FFTOoura.FourierTransform.  `n` must be a power of two from 2 to 65536
/// and every span at least n long (an empty `imagIn` is Nothing: all
/// zeros); otherwise the outputs are untouched, as upstream logs and
/// returns.  The outputs may alias the inputs.
void fourierTransform(int n, std::span<const double> realIn, std::span<const double> imagIn,
                      std::span<double> realOut, std::span<double> imagOut, bool inverse = false);

}  // namespace ardop::core
