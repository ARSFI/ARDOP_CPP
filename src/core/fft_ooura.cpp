// Port of FFTOoura.vb (ARDOP_Win 1.9.0.595, 2835815).  See fft_ooura.hpp.
//
// The real FFT is upstream's VB port of rdft() and its helpers from Takuya
// Ooura's General Purpose FFT Package, fft4g.c:
//   Copyright(C) 1996-2001 Takuya OOURA
//   You may use, copy, modify this code for any purpose and without fee.
// (THIRD_PARTY_NOTICES.md.)

#include "ardop/core/fft_ooura.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <numbers>
#include <stdexcept>

namespace ardop::core {
namespace {

std::size_t at(int i) noexcept { return static_cast<std::size_t>(i); }

// ---- Translated line for line from fft4g.c, as upstream's VB ----

void bitrv2(int n, std::vector<int>& ip, std::span<double> a) {
    ip[0] = 0;
    int l = n;
    int m = 1;
    while ((m << 3) < l) {
        l >>= 1;
        for (int j = 0; j < m; ++j) ip[at(m + j)] = ip[at(j)] + l;
        m <<= 1;
    }
    const int m2 = 2 * m;
    const auto swap = [&a](int j1, int k1) {
        const double xr = a[at(j1)], xi = a[at(j1 + 1)];
        const double yr = a[at(k1)], yi = a[at(k1 + 1)];
        a[at(j1)] = yr;
        a[at(j1 + 1)] = yi;
        a[at(k1)] = xr;
        a[at(k1 + 1)] = xi;
    };
    if ((m << 3) == l) {
        for (int k = 0; k < m; ++k) {
            for (int j = 0; j < k; ++j) {
                int j1 = 2 * j + ip[at(k)];
                int k1 = 2 * k + ip[at(j)];
                swap(j1, k1);
                j1 += m2;
                k1 += 2 * m2;
                swap(j1, k1);
                j1 += m2;
                k1 -= m2;
                swap(j1, k1);
                j1 += m2;
                k1 += 2 * m2;
                swap(j1, k1);
            }
            const int j1 = 2 * k + m2 + ip[at(k)];
            const int k1 = j1 + m2;
            swap(j1, k1);
        }
    } else {
        for (int k = 1; k < m; ++k) {
            for (int j = 0; j < k; ++j) {
                int j1 = 2 * j + ip[at(k)];
                int k1 = 2 * k + ip[at(j)];
                swap(j1, k1);
                j1 += m2;
                k1 += m2;
                swap(j1, k1);
            }
        }
    }
}

void cft1st(int n, std::span<double> a, std::span<const double> w) {
    double x0r = a[0] + a[2];
    double x0i = a[1] + a[3];
    double x1r = a[0] - a[2];
    double x1i = a[1] - a[3];
    double x2r = a[4] + a[6];
    double x2i = a[5] + a[7];
    double x3r = a[4] - a[6];
    double x3i = a[5] - a[7];
    a[0] = x0r + x2r;
    a[1] = x0i + x2i;
    a[4] = x0r - x2r;
    a[5] = x0i - x2i;
    a[2] = x1r - x3i;
    a[3] = x1i + x3r;
    a[6] = x1r + x3i;
    a[7] = x1i - x3r;
    double wk1r = w[2];
    x0r = a[8] + a[10];
    x0i = a[9] + a[11];
    x1r = a[8] - a[10];
    x1i = a[9] - a[11];
    x2r = a[12] + a[14];
    x2i = a[13] + a[15];
    x3r = a[12] - a[14];
    x3i = a[13] - a[15];
    a[8] = x0r + x2r;
    a[9] = x0i + x2i;
    a[12] = x2i - x0i;
    a[13] = x0r - x2r;
    x0r = x1r - x3i;
    x0i = x1i + x3r;
    a[10] = wk1r * (x0r - x0i);
    a[11] = wk1r * (x0r + x0i);
    x0r = x3i + x1r;
    x0i = x3r - x1i;
    a[14] = wk1r * (x0i - x0r);
    a[15] = wk1r * (x0i + x0r);
    int k1 = 0;
    for (int j = 16; j < n; j += 16) {
        k1 += 2;
        const int k2 = 2 * k1;
        const double wk2r = w[at(k1)];
        const double wk2i = w[at(k1 + 1)];
        wk1r = w[at(k2)];
        double wk1i = w[at(k2 + 1)];
        double wk3r = wk1r - 2 * wk2i * wk1i;
        double wk3i = 2 * wk2i * wk1r - wk1i;
        x0r = a[at(j)] + a[at(j + 2)];
        x0i = a[at(j + 1)] + a[at(j + 3)];
        x1r = a[at(j)] - a[at(j + 2)];
        x1i = a[at(j + 1)] - a[at(j + 3)];
        x2r = a[at(j + 4)] + a[at(j + 6)];
        x2i = a[at(j + 5)] + a[at(j + 7)];
        x3r = a[at(j + 4)] - a[at(j + 6)];
        x3i = a[at(j + 5)] - a[at(j + 7)];
        a[at(j)] = x0r + x2r;
        a[at(j + 1)] = x0i + x2i;
        x0r -= x2r;
        x0i -= x2i;
        a[at(j + 4)] = wk2r * x0r - wk2i * x0i;
        a[at(j + 5)] = wk2r * x0i + wk2i * x0r;
        x0r = x1r - x3i;
        x0i = x1i + x3r;
        a[at(j + 2)] = wk1r * x0r - wk1i * x0i;
        a[at(j + 3)] = wk1r * x0i + wk1i * x0r;
        x0r = x1r + x3i;
        x0i = x1i - x3r;
        a[at(j + 6)] = wk3r * x0r - wk3i * x0i;
        a[at(j + 7)] = wk3r * x0i + wk3i * x0r;
        wk1r = w[at(k2 + 2)];
        wk1i = w[at(k2 + 3)];
        wk3r = wk1r - 2 * wk2r * wk1i;
        wk3i = 2 * wk2r * wk1r - wk1i;
        x0r = a[at(j + 8)] + a[at(j + 10)];
        x0i = a[at(j + 9)] + a[at(j + 11)];
        x1r = a[at(j + 8)] - a[at(j + 10)];
        x1i = a[at(j + 9)] - a[at(j + 11)];
        x2r = a[at(j + 12)] + a[at(j + 14)];
        x2i = a[at(j + 13)] + a[at(j + 15)];
        x3r = a[at(j + 12)] - a[at(j + 14)];
        x3i = a[at(j + 13)] - a[at(j + 15)];
        a[at(j + 8)] = x0r + x2r;
        a[at(j + 9)] = x0i + x2i;
        x0r -= x2r;
        x0i -= x2i;
        a[at(j + 12)] = -wk2i * x0r - wk2r * x0i;
        a[at(j + 13)] = -wk2i * x0i + wk2r * x0r;
        x0r = x1r - x3i;
        x0i = x1i + x3r;
        a[at(j + 10)] = wk1r * x0r - wk1i * x0i;
        a[at(j + 11)] = wk1r * x0i + wk1i * x0r;
        x0r = x1r + x3i;
        x0i = x1i - x3r;
        a[at(j + 14)] = wk3r * x0r - wk3i * x0i;
        a[at(j + 15)] = wk3r * x0i + wk3i * x0r;
    }
}

// The radix-4 butterfly cftmdl and cftfsub share.
void butterfly(std::span<double> a, int j, int l) {
    const int j1 = j + l, j2 = j1 + l, j3 = j2 + l;
    const double x0r = a[at(j)] + a[at(j1)];
    const double x0i = a[at(j + 1)] + a[at(j1 + 1)];
    const double x1r = a[at(j)] - a[at(j1)];
    const double x1i = a[at(j + 1)] - a[at(j1 + 1)];
    const double x2r = a[at(j2)] + a[at(j3)];
    const double x2i = a[at(j2 + 1)] + a[at(j3 + 1)];
    const double x3r = a[at(j2)] - a[at(j3)];
    const double x3i = a[at(j2 + 1)] - a[at(j3 + 1)];
    a[at(j)] = x0r + x2r;
    a[at(j + 1)] = x0i + x2i;
    a[at(j2)] = x0r - x2r;
    a[at(j2 + 1)] = x0i - x2i;
    a[at(j1)] = x1r - x3i;
    a[at(j1 + 1)] = x1i + x3r;
    a[at(j3)] = x1r + x3i;
    a[at(j3 + 1)] = x1i - x3r;
}

void cftmdl(int n, int l, std::span<double> a, std::span<const double> w) {
    const int m = l << 2;
    for (int j = 0; j < l; j += 2) butterfly(a, j, l);
    double wk1r = w[2];
    for (int j = m; j < l + m; j += 2) {
        const int j1 = j + l, j2 = j1 + l, j3 = j2 + l;
        double x0r = a[at(j)] + a[at(j1)];
        double x0i = a[at(j + 1)] + a[at(j1 + 1)];
        const double x1r = a[at(j)] - a[at(j1)];
        const double x1i = a[at(j + 1)] - a[at(j1 + 1)];
        const double x2r = a[at(j2)] + a[at(j3)];
        const double x2i = a[at(j2 + 1)] + a[at(j3 + 1)];
        const double x3r = a[at(j2)] - a[at(j3)];
        const double x3i = a[at(j2 + 1)] - a[at(j3 + 1)];
        a[at(j)] = x0r + x2r;
        a[at(j + 1)] = x0i + x2i;
        a[at(j2)] = x2i - x0i;
        a[at(j2 + 1)] = x0r - x2r;
        x0r = x1r - x3i;
        x0i = x1i + x3r;
        a[at(j1)] = wk1r * (x0r - x0i);
        a[at(j1 + 1)] = wk1r * (x0r + x0i);
        x0r = x3i + x1r;
        x0i = x3r - x1i;
        a[at(j3)] = wk1r * (x0i - x0r);
        a[at(j3 + 1)] = wk1r * (x0i + x0r);
    }
    int k1 = 0;
    const int m2 = 2 * m;
    for (int k = m2; k < n; k += m2) {
        k1 += 2;
        const int k2 = 2 * k1;
        const double wk2r = w[at(k1)];
        const double wk2i = w[at(k1 + 1)];
        wk1r = w[at(k2)];
        double wk1i = w[at(k2 + 1)];
        double wk3r = wk1r - 2 * wk2i * wk1i;
        double wk3i = 2 * wk2i * wk1r - wk1i;
        for (int j = k; j < l + k; j += 2) {
            const int j1 = j + l, j2 = j1 + l, j3 = j2 + l;
            double x0r = a[at(j)] + a[at(j1)];
            double x0i = a[at(j + 1)] + a[at(j1 + 1)];
            const double x1r = a[at(j)] - a[at(j1)];
            const double x1i = a[at(j + 1)] - a[at(j1 + 1)];
            const double x2r = a[at(j2)] + a[at(j3)];
            const double x2i = a[at(j2 + 1)] + a[at(j3 + 1)];
            const double x3r = a[at(j2)] - a[at(j3)];
            const double x3i = a[at(j2 + 1)] - a[at(j3 + 1)];
            a[at(j)] = x0r + x2r;
            a[at(j + 1)] = x0i + x2i;
            x0r -= x2r;
            x0i -= x2i;
            a[at(j2)] = wk2r * x0r - wk2i * x0i;
            a[at(j2 + 1)] = wk2r * x0i + wk2i * x0r;
            x0r = x1r - x3i;
            x0i = x1i + x3r;
            a[at(j1)] = wk1r * x0r - wk1i * x0i;
            a[at(j1 + 1)] = wk1r * x0i + wk1i * x0r;
            x0r = x1r + x3i;
            x0i = x1i - x3r;
            a[at(j3)] = wk3r * x0r - wk3i * x0i;
            a[at(j3 + 1)] = wk3r * x0i + wk3i * x0r;
        }
        wk1r = w[at(k2 + 2)];
        wk1i = w[at(k2 + 3)];
        wk3r = wk1r - 2 * wk2r * wk1i;
        wk3i = 2 * wk2r * wk1r - wk1i;
        for (int j = k + m; j < l + (k + m); j += 2) {
            const int j1 = j + l, j2 = j1 + l, j3 = j2 + l;
            double x0r = a[at(j)] + a[at(j1)];
            double x0i = a[at(j + 1)] + a[at(j1 + 1)];
            const double x1r = a[at(j)] - a[at(j1)];
            const double x1i = a[at(j + 1)] - a[at(j1 + 1)];
            const double x2r = a[at(j2)] + a[at(j3)];
            const double x2i = a[at(j2 + 1)] + a[at(j3 + 1)];
            const double x3r = a[at(j2)] - a[at(j3)];
            const double x3i = a[at(j2 + 1)] - a[at(j3 + 1)];
            a[at(j)] = x0r + x2r;
            a[at(j + 1)] = x0i + x2i;
            x0r -= x2r;
            x0i -= x2i;
            a[at(j2)] = -wk2i * x0r - wk2r * x0i;
            a[at(j2 + 1)] = -wk2i * x0i + wk2r * x0r;
            x0r = x1r - x3i;
            x0i = x1i + x3r;
            a[at(j1)] = wk1r * x0r - wk1i * x0i;
            a[at(j1 + 1)] = wk1r * x0i + wk1i * x0r;
            x0r = x1r + x3i;
            x0i = x1i - x3r;
            a[at(j3)] = wk3r * x0r - wk3i * x0i;
            a[at(j3 + 1)] = wk3r * x0i + wk3i * x0r;
        }
    }
}

void cftfsub(int n, std::span<double> a, std::span<const double> w) {
    int l = 2;
    if (n > 8) {
        cft1st(n, a, w);
        l = 8;
        while ((l << 2) < n) {
            cftmdl(n, l, a, w);
            l <<= 2;
        }
    }
    if ((l << 2) == n) {
        for (int j = 0; j < l; j += 2) butterfly(a, j, l);
    } else {
        for (int j = 0; j < l; j += 2) {
            const int j1 = j + l;
            const double x0r = a[at(j)] - a[at(j1)];
            const double x0i = a[at(j + 1)] - a[at(j1 + 1)];
            a[at(j)] += a[at(j1)];
            a[at(j + 1)] += a[at(j1 + 1)];
            a[at(j1)] = x0r;
            a[at(j1 + 1)] = x0i;
        }
    }
}

void rftfsub(int n, std::span<double> a, int nc, std::span<const double> c) {
    const int m = n >> 1;
    const int ks = 2 * nc / m;
    int kk = 0;
    for (int j = 2; j < m; j += 2) {
        const int k = n - j;
        kk += ks;
        const double wkr = 0.5 - c[at(nc - kk)];
        const double wki = c[at(kk)];
        const double xr = a[at(j)] - a[at(k)];
        const double xi = a[at(j + 1)] + a[at(k + 1)];
        const double yr = wkr * xr - wki * xi;
        const double yi = wkr * xi + wki * xr;
        a[at(j)] -= yr;
        a[at(j + 1)] -= yi;
        a[at(k)] += yr;
        a[at(k + 1)] -= yi;
    }
}

// SmallDft: a direct DFT for n = 2 or 4, FFT.vb's convention.
void smallDft(int n, std::span<const double> xr, std::span<const double> xi, std::span<double> yr,
              std::span<double> yi, bool inverse) {
    std::vector<double> tr(at(n)), ti(at(n));
    const double sgn = inverse ? -1.0 : 1.0;
    for (int k = 0; k < n; ++k) {
        double sr = 0, si = 0;
        for (int j = 0; j < n; ++j) {
            const double th = sgn * 2.0 * std::numbers::pi * ((j * k) % n) / n;
            const double c = std::cos(th), s = std::sin(th);
            const double im = xi.empty() ? 0.0 : xi[at(j)];
            sr += xr[at(j)] * c - im * s;
            si += xr[at(j)] * s + im * c;
        }
        tr[at(k)] = sr;
        ti[at(k)] = si;
    }
    for (int k = 0; k < n; ++k) {
        yr[at(k)] = inverse ? tr[at(k)] / n : tr[at(k)];
        yi[at(k)] = inverse ? ti[at(k)] / n : ti[at(k)];
    }
}

bool allZero(std::span<const double> a, int n) {
    if (a.empty()) return true;
    for (int i = 0; i < n; ++i)
        if (a[at(i)] != 0.0) return false;
    return true;
}

// FFTOoura's per-thread, per-size state.
struct SizeState {
    explicit SizeState(int n) : engine(n) {}
    OouraRealFft engine;
    std::vector<double> ar, ai, br, bi;  // the complex/inverse path's scratch, made on first use
};

SizeState& stateFor(int n) {
    thread_local std::map<int, std::unique_ptr<SizeState>> states;
    auto& s = states[n];
    if (!s) s = std::make_unique<SizeState>(n);
    return *s;
}

}  // namespace

OouraRealFft::OouraRealFft(int n)
    : n_(n), nw_(n >> 2), nc_(n >> 2), ip_(at(static_cast<int>(std::sqrt(static_cast<double>(n))) + 5)),
      w_(at(n >> 2)), c_(at(n >> 2)), work_(at(n)) {
    if (n < 8 || (n & (n - 1)) != 0) throw std::invalid_argument("OouraRealFft: n must be a power of two and at least 8");
    // makewt
    if (nw_ > 2) {
        const int nwh = nw_ >> 1;
        const double delta = std::atan(1.0) / nwh;
        w_[0] = 1;
        w_[1] = 0;
        w_[at(nwh)] = std::cos(delta * nwh);
        w_[at(nwh + 1)] = w_[at(nwh)];
        if (nwh > 2) {
            for (int j = 2; j < nwh; j += 2) {
                const double x = std::cos(delta * j);
                const double y = std::sin(delta * j);
                w_[at(j)] = x;
                w_[at(j + 1)] = y;
                w_[at(nw_ - j)] = y;
                w_[at(nw_ - j + 1)] = x;
            }
            bitrv2(nw_, ip_, w_);
        }
    }
    // makect
    if (nc_ > 1) {
        const int nch = nc_ >> 1;
        const double delta = std::atan(1.0) / nch;
        c_[0] = std::cos(delta * nch);
        c_[at(nch)] = 0.5 * c_[0];
        for (int j = 1; j < nch; ++j) {
            c_[at(j)] = 0.5 * std::cos(delta * j);
            c_[at(nc_ - j)] = 0.5 * std::sin(delta * j);
        }
    }
}

void OouraRealFft::forward(std::span<double> a) {
    bitrv2(n_, ip_, a);
    cftfsub(n_, a, w_);
    rftfsub(n_, a, nc_, c_);
    const double xi = a[0] - a[1];
    a[0] += a[1];
    a[1] = xi;
}

void OouraRealFft::realTransform(std::span<const double> in, std::span<double> re, std::span<double> im) {
    const int half = n_ >> 1;
    std::copy_n(in.begin(), n_, work_.begin());
    forward(work_);
    re[0] = work_[0];
    im[0] = 0;
    re[at(half)] = work_[1];
    im[at(half)] = 0;
    for (int k = 1; k < half; ++k) {
        re[at(k)] = work_[at(2 * k)];
        im[at(k)] = work_[at(2 * k + 1)];
        re[at(n_ - k)] = work_[at(2 * k)];
        im[at(n_ - k)] = -work_[at(2 * k + 1)];
    }
}

void fourierTransform(int n, std::span<const double> realIn, std::span<const double> imagIn,
                      std::span<double> realOut, std::span<double> imagOut, bool inverse) {
    if (n < 2 || n > 65536 || (n & (n - 1)) != 0) return;  // upstream logs "not a positive integer power of two"
    const auto size = at(n);
    if (realIn.size() < size || (!imagIn.empty() && imagIn.size() < size) || realOut.size() < size ||
        imagOut.size() < size)
        return;
    if (n < 8) {
        smallDft(n, realIn, imagIn, realOut, imagOut, inverse);
        return;
    }
    auto& st = stateFor(n);
    if (!inverse && allZero(imagIn, n)) {  // real input, forward: every current caller
        st.engine.realTransform(realIn, realOut, imagOut);
        return;
    }
    if (st.ar.empty()) {
        st.ar.resize(size);
        st.ai.resize(size);
        st.br.resize(size);
        st.bi.resize(size);
    }
    st.engine.realTransform(realIn, st.ar, st.ai);  // F(real part)
    if (imagIn.empty()) {
        std::fill(st.br.begin(), st.br.end(), 0.0);
        std::fill(st.bi.begin(), st.bi.end(), 0.0);
    } else {
        st.engine.realTransform(imagIn, st.br, st.bi);  // F(imaginary part)
    }
    if (inverse) {  // x = conj(F(conj(X))) / n
        const double scale = 1.0 / n;
        for (std::size_t k = 0; k < size; ++k) {
            realOut[k] = (st.ar[k] + st.bi[k]) * scale;
            imagOut[k] = (st.br[k] - st.ai[k]) * scale;
        }
    } else {  // F(Re + i Im) = F(Re) + i F(Im)
        for (std::size_t k = 0; k < size; ++k) {
            realOut[k] = st.ar[k] - st.bi[k];
            imagOut[k] = st.ai[k] + st.br[k];
        }
    }
}

}  // namespace ardop::core
