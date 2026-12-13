// FCP RESTAURO - (dal motore di FCP PRECISION) separazione della voce con HTDemucs v4 (Meta, licenza MIT).
// Riscrittura in C++ del passaggio in avanti di demucs/htdemucs.py (con hdemucs.py, demucs.py, transformer.py,
// spec.py, apply.py) per il modello "vocals" di htdemucs_ft: profondita' 4, canali 48 x 2^i, nfft 4096 con
// "complex as channels", embedding di frequenza, DConv in codificatori e decodificatori, transformer incrociato
// a 5 strati (512 canali, 8 teste) fra ramo spettrale e ramo temporale. Solo l'uscita "vocals" viene calcolata
// nell'ultimo strato. Calcolo in float32; prodotti fra matrici con Accelerate (cblas_sgemm) sul Mac.
#include "restauro/Separate.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <cstdio>
#include <mutex>
#include <numeric>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <Accelerate/Accelerate.h>
#elif defined(RESTAURO_EIGEN)
// Windows e Linux: prodotto fra matrici con Eigen (MPL-2.0, solo la parte MPL)
#define EIGEN_MPL2_ONLY
#define EIGEN_DONT_PARALLELIZE  // i segmenti sono gia' in parallelo
#include <Eigen/Core>
#endif

#include "restauro/Platform.h"

#include "restauro/Fft.h"

namespace restauro {

namespace {

using Vec = std::vector<float>;
constexpr double kPiD = 3.14159265358979323846;

// ---------------------------------------------------------------------------------------------------------------
// Prodotto fra matrici row-major: C = alpha * op(A) * op(B) + beta * C
void gemm(bool ta, bool tb, int M, int N, int K, float alpha, const float* A, int lda, const float* B, int ldb,
          float beta, float* C, int ldc) {
#ifdef __APPLE__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"  // nuova interfaccia solo da macOS 13.3: si resta compatibili con 11
    cblas_sgemm(CblasRowMajor, ta ? CblasTrans : CblasNoTrans, tb ? CblasTrans : CblasNoTrans, M, N, K, alpha, A, lda,
                B, ldb, beta, C, ldc);
#pragma clang diagnostic pop
#elif defined(RESTAURO_EIGEN)
    using Mat = Eigen::Matrix<float, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
    using Str = Eigen::OuterStride<>;
    // op(A): M x K, op(B): K x N, C: M x N (tutte row-major con il proprio passo di riga)
    Eigen::Map<const Mat, 0, Str> a(A, ta ? K : M, ta ? M : K, Str(lda));
    Eigen::Map<const Mat, 0, Str> b(B, tb ? N : K, tb ? K : N, Str(ldb));
    Eigen::Map<Mat, 0, Str> c(C, M, N, Str(ldc));
    if (beta == 0) c.setZero();
    else if (beta != 1) c *= beta;
    if (ta && tb) c.noalias() += alpha * (a.transpose() * b.transpose());
    else if (ta) c.noalias() += alpha * (a.transpose() * b);
    else if (tb) c.noalias() += alpha * (a * b.transpose());
    else c.noalias() += alpha * (a * b);
#else
    // Versione portabile: B trasposta in una copia contigua, ciclo i-k-j vettorizzabile.
    Vec bt;
    if (tb) {
        bt.resize(size_t(K) * size_t(N));
        for (int j = 0; j < N; ++j)
            for (int k = 0; k < K; ++k) bt[size_t(k) * size_t(N) + size_t(j)] = B[size_t(j) * size_t(ldb) + size_t(k)];
        B = bt.data();
        ldb = N;
    }
    for (int i = 0; i < M; ++i) {
        float* c = C + size_t(i) * size_t(ldc);
        if (beta == 0) std::fill(c, c + N, 0.0f);
        else if (beta != 1) for (int j = 0; j < N; ++j) c[j] *= beta;
        for (int k = 0; k < K; ++k) {
            float a = alpha * (ta ? A[size_t(k) * size_t(lda) + size_t(i)] : A[size_t(i) * size_t(lda) + size_t(k)]);
            if (a == 0) continue;
            const float* b = B + size_t(k) * size_t(ldb);
            for (int j = 0; j < N; ++j) c[j] += a * b[j];
        }
    }
#endif
}

inline float gelu(float v) { return 0.5f * v * (1.0f + std::erf(v * 0.70710678118654752f)); }
inline float sigm(float v) { return 1.0f / (1.0f + std::exp(-v)); }

void geluAll(Vec& x) {
    for (float& v : x) v = gelu(v);
}

// ---------------------------------------------------------------------------------------------------------------
// Strati

// Ricampionatore polifase (da PRECISION/engine/src/Resample.cpp): banda piatta fino a 0,4535 x fs, fase lineare
static double besselI0(double x) {  // serie di potenze, converge in fretta per gli x della finestra
    double s = 1, t = 1, y = x * x / 4;
    for (int k = 1; k < 200; ++k) { t *= y / (double(k) * double(k)); s += t; if (t < 1e-21 * s) break; }
    return s;
}

static bool resample(const AudioBuffer& in, double outRate, AudioBuffer& out, std::string& err) {
    const long fi = std::lround(in.sampleRate), fo = std::lround(outRate);
    if (fi <= 0 || fo <= 0) { err = "invalid sample rate"; return false; }
    if (fi == fo) { out = in; return true; }
    const long g = std::gcd(fi, fo), L = fo / g, M = fi / g;
    if (L > 2000 || M > 4000) { err = "unsupported sample-rate ratio"; return false; }

    // filtro prototipo alla frequenza L*fi: passa fino a 0,4535*min, ferma da 0,5*min
    const double fmin = double(std::min(fi, fo)), F = double(L) * double(fi);
    const double pass = 0.4535 * fmin, stop = 0.5 * fmin, A = 150.0;
    const double beta = 0.1102 * (A - 8.7);
    const double fc = 0.5 * (pass + stop) / F;              // taglio normalizzato (cicli/campione a F)
    const double dw = 2.0 * kPiD * (stop - pass) / F;
    int taps = int(std::ceil((A - 7.95) / (2.285 * dw))) + 1;
    int perPhase = (taps + int(L) - 1) / int(L);
    taps = perPhase * int(L);
    const int tl = (taps % 2) ? taps : taps - 1;          // lunghezza dispari: centro su un campione intero
    const double centre = 0.5 * double(tl - 1);
    // h[k], k = 0..taps-1, raggruppato per fase: ph[p][j] = h[p + j*L]
    std::vector<double> h(static_cast<size_t>(taps));
    for (int k = 0; k < tl; ++k) {
        double t = double(k) - centre, s = t == 0 ? 2 * fc : std::sin(2 * kPiD * fc * t) / (kPiD * t);
        double r = t / (centre + 1e-12), w = std::fabs(r) <= 1 ? besselI0(beta * std::sqrt(1 - r * r)) / besselI0(beta) : 0;
        h[size_t(k)] = s * w * double(L);  // guadagno L: compensa l'inserimento di zeri
    }
    std::vector<double> ph(static_cast<size_t>(taps));
    for (int p = 0; p < L; ++p)
        for (int j = 0; j < perPhase; ++j) ph[size_t(p * perPhase + j)] = h[size_t(p + j * L)];

    const size_t n = in.frames();
    const size_t nOut = size_t(std::floor(double(n) * double(L) / double(M)));
    out.sampleRate = double(fo);
    out.l.assign(nOut, 0.0f);
    out.r.assign(nOut, 0.0f);
    // uscita m: posizione nel segnale a F = m*M + centre (filtro centrato, nessun ritardo)
    const long long D = (long long)std::llround(centre);
    for (size_t m = 0; m < nOut; ++m) {
        const long long t = (long long)m * M + D;        // indice a F dell'uscita (piu' il centro)
        const int p = int(t % L);                         // fase
        const long long base = t / L;                     // campione d'ingresso piu' recente
        const double* c = &ph[size_t(p * perPhase)];
        double sl = 0, sr = 0;
        for (int j = 0; j < perPhase; ++j) {
            const long long k = base - j;
            if (k < 0) break;
            if (k >= (long long)n) continue;
            sl += c[j] * double(in.l[size_t(k)]);
            sr += c[j] * double(in.r[size_t(k)]);
        }
        out.l[m] = float(sl);
        out.r[m] = float(sr);
    }
    return true;
}


struct Conv {  // convoluzione 2D (anche 1D con kh = 1): pesi cout x (cin * kh * kw)
    int cout = 0, cin = 0, kh = 1, kw = 1;
    Vec w, b;
};
struct ConvTr {  // convoluzione trasposta lungo un asse: pesi (cout * k) x cin
    int cin = 0, cout = 0, k = 0;
    Vec w, b;
};
struct Affine {
    Vec w, b;
};
struct DLayer {  // un ramo residuo di DConv
    Conv c1, c2;
    Affine n1, n2;
    Vec scale;
    int dil = 1;
};
struct Enc {
    Conv conv, rw;
    DLayer d[2];
};
struct Dec {
    ConvTr tr;
    Conv rw;
    DLayer d[2];
};
struct Lin {
    int out = 0, in = 0;
    Vec w, b;
};
struct TLayer {
    bool cross = false;
    Lin inp, outp, l1, l2;
    Affine n1, n2, n3, nout;
    Vec g1, g2;
};

}  // namespace

struct DemucsVocals::Net {
    Enc enc[4], tenc[4];
    Dec dec[4], tdec[4];
    Vec freqEmb;  // 512 x 48
    Conv up, down, upT, downT;
    Affine normIn, normInT;
    TLayer L[5], LT[5];
    Vec window;  // Hann periodica 4096
};

namespace {

using Net = DemucsVocals::Net;

// x: (cin, H, W) -> y: (cout, Ho, Wo). Passo (sh, sw), bordo (ph, pw), dilatazione (1, dw) lungo W.
void conv2d(const Conv& c, const float* x, int H, int W, int sh, int sw, int ph, int pw, int dw, Vec& y, int& Ho,
            int& Wo) {
    Ho = (H + 2 * ph - c.kh) / sh + 1;
    Wo = (W + 2 * pw - dw * (c.kw - 1) - 1) / sw + 1;
    const size_t N = size_t(Ho) * size_t(Wo);
    y.resize(size_t(c.cout) * N);
    const int R = c.cin * c.kh * c.kw;
    if (c.kh == 1 && c.kw == 1 && sh == 1 && sw == 1 && ph == 0 && pw == 0) {
        gemm(false, false, c.cout, int(N), c.cin, 1, c.w.data(), c.cin, x, int(N), 0, y.data(), int(N));
    } else {
        const size_t nb = std::min(N, std::max<size_t>(2048, (size_t(1) << 22) / size_t(R)));
        Vec col(size_t(R) * nb);
        for (size_t c0 = 0; c0 < N; c0 += nb) {
            const size_t c1 = std::min(N, c0 + nb), n = c1 - c0;
            for (int ci = 0; ci < c.cin; ++ci)
                for (int ki = 0; ki < c.kh; ++ki)
                    for (int kj = 0; kj < c.kw; ++kj) {
                        float* d = col.data() + size_t((ci * c.kh + ki) * c.kw + kj) * n;
                        size_t p = c0;
                        while (p < c1) {
                            const int ho = int(p / size_t(Wo)), wo0 = int(p % size_t(Wo));
                            const int wo1 = int(std::min<size_t>(size_t(Wo), size_t(wo0) + (c1 - p)));
                            const int hi = ho * sh - ph + ki;
                            float* o = d + (p - c0);
                            if (hi < 0 || hi >= H) {
                                std::fill(o, o + (wo1 - wo0), 0.0f);
                            } else {
                                const float* s = x + (size_t(ci) * size_t(H) + size_t(hi)) * size_t(W);
                                const int off = kj * dw - pw;
                                if (sw == 1) {  // bordi a zero, centro copiato
                                    const int a = std::min(wo1, std::max(wo0, -off));
                                    const int e = std::max(a, std::min(wo1, W - off));
                                    for (int wo = wo0; wo < a; ++wo) o[wo - wo0] = 0;
                                    if (e > a) std::memcpy(o + (a - wo0), s + (a + off), size_t(e - a) * sizeof(float));
                                    for (int wo = e; wo < wo1; ++wo) o[wo - wo0] = 0;
                                } else {
                                    for (int wo = wo0; wo < wo1; ++wo) {
                                        const int wi = wo * sw + off;
                                        o[wo - wo0] = (wi >= 0 && wi < W) ? s[wi] : 0.0f;
                                    }
                                }
                            }
                            p += size_t(wo1 - wo0);
                        }
                    }
            gemm(false, false, c.cout, int(n), R, 1, c.w.data(), R, col.data(), int(n), 0, y.data() + c0, int(N));
        }
    }
    for (int co = 0; co < c.cout; ++co) {
        float* p = y.data() + size_t(co) * N;
        const float b = c.b[size_t(co)];
        for (size_t i = 0; i < N; ++i) p[i] += b;
    }
}

// Convoluzione trasposta lungo H (passo S): x (cin, H, W) -> y (cout, Hout, W); uscita o = h*S + k - P, tenuta se
// 0 <= o < Hout (equivale al ritaglio di HDecLayer).
void convTr(const ConvTr& c, const float* x, int H, int W, int S, int P, int Hout, Vec& y) {
    const size_t plane = size_t(Hout) * size_t(W);
    y.resize(size_t(c.cout) * plane);
    for (int co = 0; co < c.cout; ++co) std::fill(y.begin() + long(size_t(co) * plane), y.begin() + long(size_t(co + 1) * plane), c.b[size_t(co)]);
    const int rows = c.cout * c.k;
    const int hb = std::max(1, int((size_t(1) << 22) / (size_t(rows) * size_t(W))));
    Vec tmp;
    for (int h0 = 0; h0 < H; h0 += hb) {
        const int nh = std::min(hb, H - h0);
        const int n = nh * W;
        tmp.resize(size_t(rows) * size_t(n));
        gemm(false, false, rows, n, c.cin, 1, c.w.data(), c.cin, x + size_t(h0) * size_t(W), H * W, 0, tmp.data(), n);
        for (int co = 0; co < c.cout; ++co)
            for (int k = 0; k < c.k; ++k) {
                const float* t = tmp.data() + size_t(co * c.k + k) * size_t(n);
                for (int h = 0; h < nh; ++h) {
                    const int o = (h0 + h) * S + k - P;
                    if (o < 0 || o >= Hout) continue;
                    float* d = y.data() + size_t(co) * plane + size_t(o) * size_t(W);
                    const float* s = t + size_t(h) * size_t(W);
                    for (int i = 0; i < W; ++i) d[i] += s[i];
                }
            }
    }
}

// GroupNorm(1, C) applicata separatamente a ogni riga r di un tensore (C, R, L): media e varianza su C x L.
void groupNormRows(float* x, int C, int R, int L, const Affine& a) {
    for (int r = 0; r < R; ++r) {
        double s = 0;
        for (int c = 0; c < C; ++c) {
            const float* p = x + (size_t(c) * size_t(R) + size_t(r)) * size_t(L);
            for (int i = 0; i < L; ++i) s += p[i];
        }
        const double n = double(C) * double(L), mean = s / n;
        double v = 0;
        for (int c = 0; c < C; ++c) {
            const float* p = x + (size_t(c) * size_t(R) + size_t(r)) * size_t(L);
            for (int i = 0; i < L; ++i) { const double d = p[i] - mean; v += d * d; }
        }
        const float inv = float(1.0 / std::sqrt(v / n + 1e-5)), m = float(mean);
        for (int c = 0; c < C; ++c) {
            float* p = x + (size_t(c) * size_t(R) + size_t(r)) * size_t(L);
            const float g = a.w[size_t(c)] * inv, b = a.b[size_t(c)];
            for (int i = 0; i < L; ++i) p[i] = (p[i] - m) * g + b;
        }
    }
}

// GLU sui canali: (2C, N) -> (C, N)
void glu(const Vec& z, int C, size_t N, Vec& out) {
    out.resize(size_t(C) * N);
    for (int c = 0; c < C; ++c) {
        const float* a = z.data() + size_t(c) * N;
        const float* g = z.data() + size_t(C + c) * N;
        float* o = out.data() + size_t(c) * N;
        for (size_t i = 0; i < N; ++i) o[i] = a[i] * sigm(g[i]);
    }
}

// DConv (demucs.py) su (C, R, L): ogni riga R e' una sequenza indipendente (per il ramo spettrale R = frequenze).
void dconv(const DLayer (&d)[2], Vec& x, int C, int R, int L) {
    Vec h, g;
    int Ho, Wo;
    const size_t N = size_t(R) * size_t(L);
    for (const DLayer& l : d) {
        conv2d(l.c1, x.data(), R, L, 1, 1, 0, l.dil, l.dil, h, Ho, Wo);
        groupNormRows(h.data(), l.c1.cout, R, L, l.n1);
        geluAll(h);
        conv2d(l.c2, h.data(), R, L, 1, 1, 0, 0, 1, g, Ho, Wo);
        groupNormRows(g.data(), 2 * C, R, L, l.n2);
        for (int c = 0; c < C; ++c) {
            const float* a = g.data() + size_t(c) * N;
            const float* b = g.data() + size_t(C + c) * N;
            float* o = x.data() + size_t(c) * N;
            const float s = l.scale[size_t(c)];
            for (size_t i = 0; i < N; ++i) o[i] += s * a[i] * sigm(b[i]);
        }
    }
}

// HEncLayer del ramo spettrale: x (cin, F, T) -> (cout, F/4, T)
void encodeFreq(const Enc& e, Vec& x, int& F, int T) {
    Vec y, z;
    int Fo, To;
    conv2d(e.conv, x.data(), F, T, 4, 1, 2, 0, 1, y, Fo, To);
    geluAll(y);
    dconv(e.d, y, e.conv.cout, Fo, T);
    conv2d(e.rw, y.data(), Fo, T, 1, 1, 0, 0, 1, z, Fo, To);
    glu(z, e.conv.cout, size_t(Fo) * size_t(T), x);
    F = Fo;
}

// HEncLayer del ramo temporale: x (cin, L) -> (cout, ceil(L/4))
void encodeTime(const Enc& e, Vec& x, int& L) {
    int cin = e.conv.cin;
    if (L % 4) {  // F.pad a destra fino a un multiplo del passo
        const int Lp = L + 4 - L % 4;
        Vec p(size_t(cin) * size_t(Lp), 0.0f);
        for (int c = 0; c < cin; ++c) std::memcpy(p.data() + size_t(c) * size_t(Lp), x.data() + size_t(c) * size_t(L), size_t(L) * sizeof(float));
        x.swap(p);
        L = Lp;
    }
    Vec y, z;
    int Ho, Lo;
    conv2d(e.conv, x.data(), 1, L, 1, 4, 0, 2, 1, y, Ho, Lo);
    geluAll(y);
    dconv(e.d, y, e.conv.cout, 1, Lo);
    conv2d(e.rw, y.data(), 1, Lo, 1, 1, 0, 0, 1, z, Ho, Lo);
    glu(z, e.conv.cout, size_t(Lo), x);
    L = Lo;
}

// HDecLayer del ramo spettrale: x (cin, F, T) + skip -> (cout, 4F, T)
void decodeFreq(const Dec& d, Vec& x, const Vec& skip, int& F, int T, bool last) {
    for (size_t i = 0; i < x.size(); ++i) x[i] += skip[i];
    const int C = d.tr.cin;
    Vec z, y;
    int Fo, To;
    conv2d(d.rw, x.data(), F, T, 1, 1, 1, 1, 1, z, Fo, To);
    glu(z, C, size_t(F) * size_t(T), y);
    dconv(d.d, y, C, F, T);
    convTr(d.tr, y.data(), F, T, 4, 2, 4 * F, x);
    F *= 4;
    if (!last) geluAll(x);
}

// HDecLayer del ramo temporale: x (cin, L) + skip -> (cout, length)
void decodeTime(const Dec& d, Vec& x, const Vec& skip, int L, int length, bool last) {
    for (size_t i = 0; i < x.size(); ++i) x[i] += skip[i];
    const int C = d.tr.cin;
    Vec z, y;
    int Ho, Lo;
    conv2d(d.rw, x.data(), 1, L, 1, 1, 0, 1, 1, z, Ho, Lo);
    glu(z, C, size_t(L), y);
    dconv(d.d, y, C, 1, L);
    convTr(d.tr, y.data(), L, 1, 4, 2, length, x);
    if (!last) geluAll(x);
}

// ---------------------------------------------------------------------------------------------------------------
// Transformer (token in righe: N x 512)

constexpr int kDim = 512, kHeads = 8, kHeadDim = 64, kHidden = 2048;

void layerNorm(const float* x, float* y, int N, const Affine& a) {
    for (int n = 0; n < N; ++n) {
        const float* p = x + size_t(n) * kDim;
        float* o = y + size_t(n) * kDim;
        double s = 0, v = 0;
        for (int c = 0; c < kDim; ++c) s += p[c];
        const double m = s / kDim;
        for (int c = 0; c < kDim; ++c) { const double d = p[c] - m; v += d * d; }
        const float inv = float(1.0 / std::sqrt(v / kDim + 1e-5)), mf = float(m);
        for (int c = 0; c < kDim; ++c) o[c] = (p[c] - mf) * inv * a.w[size_t(c)] + a.b[size_t(c)];
    }
}

// MyGroupNorm(1, 512): media e varianza su tutti i token e canali insieme, poi scala per canale.
void groupNormAll(float* x, int N, const Affine& a) {
    const size_t n = size_t(N) * kDim;
    double s = 0, v = 0;
    for (size_t i = 0; i < n; ++i) s += x[i];
    const double m = s / double(n);
    for (size_t i = 0; i < n; ++i) { const double d = x[i] - m; v += d * d; }
    const float inv = float(1.0 / std::sqrt(v / double(n) + 1e-5)), mf = float(m);
    for (int t = 0; t < N; ++t) {
        float* p = x + size_t(t) * kDim;
        for (int c = 0; c < kDim; ++c) p[c] = (p[c] - mf) * inv * a.w[size_t(c)] + a.b[size_t(c)];
    }
}

// y (N x out) = x (N x in) W^T + b; W e' una fetta di righe [r0, r0 + out) di una matrice (.. x in)
void linear(const float* W, const float* b, int out, int in, const float* x, int N, float* y) {
    gemm(false, true, N, out, in, 1, x, in, W, in, 0, y, out);
    for (int n = 0; n < N; ++n) {
        float* p = y + size_t(n) * size_t(out);
        for (int c = 0; c < out; ++c) p[c] += b[c];
    }
}

// nn.MultiheadAttention (8 teste, nessuna maschera): q (N x 512), kv (M x 512) -> out (N x 512)
void attention(const TLayer& l, const float* q, int N, const float* kv, int M, float* out) {
    Vec Q(size_t(N) * kDim), K(size_t(M) * kDim), V(size_t(M) * kDim), O(size_t(N) * kDim);
    const float* W = l.inp.w.data();
    const float* B = l.inp.b.data();
    linear(W, B, kDim, kDim, q, N, Q.data());
    linear(W + size_t(kDim) * kDim, B + kDim, kDim, kDim, kv, M, K.data());
    linear(W + size_t(2 * kDim) * kDim, B + 2 * kDim, kDim, kDim, kv, M, V.data());
    const int qb = 256;
    Vec S(size_t(qb) * size_t(M));
    const float scale = 1.0f / std::sqrt(float(kHeadDim));
    for (int h = 0; h < kHeads; ++h)
        for (int q0 = 0; q0 < N; q0 += qb) {
            const int nq = std::min(qb, N - q0);
            gemm(false, true, nq, M, kHeadDim, scale, Q.data() + size_t(q0) * kDim + h * kHeadDim, kDim,
                 K.data() + h * kHeadDim, kDim, 0, S.data(), M);
            for (int i = 0; i < nq; ++i) {
                float* r = S.data() + size_t(i) * size_t(M);
                float mx = r[0];
                for (int j = 1; j < M; ++j) mx = std::max(mx, r[j]);
                float s = 0;
                for (int j = 0; j < M; ++j) { r[j] = std::exp(r[j] - mx); s += r[j]; }
                const float inv = 1.0f / s;
                for (int j = 0; j < M; ++j) r[j] *= inv;
            }
            gemm(false, false, nq, kHeadDim, M, 1, S.data(), M, V.data() + h * kHeadDim, kDim, 0,
                 O.data() + size_t(q0) * kDim + h * kHeadDim, kDim);
        }
    linear(l.outp.w.data(), l.outp.b.data(), kDim, kDim, O.data(), N, out);
}

// Strato con norm_first, layer scale, GELU e norm_out (MyTransformerEncoderLayer / CrossTransformerEncoderLayer)
void tlayer(const TLayer& l, Vec& x, int N, const Vec* other, int M) {
    Vec t(size_t(N) * kDim), a(size_t(N) * kDim);
    layerNorm(x.data(), t.data(), N, l.n1);
    if (!l.cross) {
        attention(l, t.data(), N, t.data(), N, a.data());
    } else {
        Vec k(size_t(M) * kDim);
        layerNorm(other->data(), k.data(), M, l.n2);
        attention(l, t.data(), N, k.data(), M, a.data());
    }
    for (int n = 0; n < N; ++n)
        for (int c = 0; c < kDim; ++c) x[size_t(n) * kDim + size_t(c)] += l.g1[size_t(c)] * a[size_t(n) * kDim + size_t(c)];
    layerNorm(x.data(), t.data(), N, l.cross ? l.n3 : l.n2);
    Vec h(size_t(N) * kHidden);
    linear(l.l1.w.data(), l.l1.b.data(), kHidden, kDim, t.data(), N, h.data());
    geluAll(h);
    linear(l.l2.w.data(), l.l2.b.data(), kDim, kHidden, h.data(), N, a.data());
    for (int n = 0; n < N; ++n)
        for (int c = 0; c < kDim; ++c) x[size_t(n) * kDim + size_t(c)] += l.g2[size_t(c)] * a[size_t(n) * kDim + size_t(c)];
    groupNormAll(x.data(), N, l.nout);
}

// ---------------------------------------------------------------------------------------------------------------
// STFT come spec.py + HTDemucs._spec / _ispec (nfft 4096, hop 1024, Hann, normalized=True, center=True, reflect)

constexpr int kNfft = 4096, kHop = 1024, kBins = 2048;

void reflectPad(const float* x, int n, int left, int right, Vec& out) {
    out.resize(size_t(n + left + right));
    for (int i = 0; i < n + left + right; ++i) {
        int j = i - left;
        while (j < 0 || j >= n) {  // riflessione senza ripetere il bordo
            if (j < 0) j = -j;
            if (j >= n) j = 2 * (n - 1) - j;
        }
        out[size_t(i)] = x[j];
    }
}

// z: (2 x frames) re/im in "complex as channels": canale c*2 + (0 re, 1 im), piano kBins x T
void spec(const Net& net, const float* x, int L, int T, float* mag, int ch, const Fft& fft) {
    const int pad = kHop / 2 * 3;
    Vec a, b;
    reflectPad(x, L, pad, pad + T * kHop - L, a);
    reflectPad(a.data(), int(a.size()), kNfft / 2, kNfft / 2, b);
    std::vector<std::complex<double>> buf(kNfft);
    const double norm = 1.0 / std::sqrt(double(kNfft));
    float* re = mag + size_t(ch * 2) * size_t(kBins) * size_t(T);
    float* im = mag + size_t(ch * 2 + 1) * size_t(kBins) * size_t(T);
    for (int t = 0; t < T; ++t) {
        const size_t start = size_t(t + 2) * kHop;  // fotogrammi 2 .. 2+T di torch.stft
        for (int n = 0; n < kNfft; ++n) buf[size_t(n)] = double(net.window[size_t(n)]) * double(b[start + size_t(n)]);
        fft.transform(buf.data());
        for (int k = 0; k < kBins; ++k) {
            re[size_t(k) * size_t(T) + size_t(t)] = float(buf[size_t(k)].real() * norm);
            im[size_t(k) * size_t(T) + size_t(t)] = float(buf[size_t(k)].imag() * norm);
        }
    }
}

// Inversa: re/im (kBins x T) -> L campioni (somma su out)
void ispec(const Net& net, const float* re, const float* im, int T, int L, float* out, const Fft& fft) {
    const int frames = T + 4;
    const size_t total = size_t(kNfft) + size_t(kHop) * size_t(frames - 1);
    std::vector<double> acc(total, 0.0), env(total, 0.0);
    std::vector<std::complex<double>> buf(kNfft);
    const double scale = std::sqrt(double(kNfft)) / kNfft;  // normalized=True e 1/N della trasformata inversa
    for (int m = 0; m < frames; ++m) {
        const size_t s0 = size_t(m) * kHop;
        for (int n = 0; n < kNfft; ++n) { const double w = net.window[size_t(n)]; env[s0 + size_t(n)] += w * w; }
        if (m < 2 || m >= T + 2) continue;  // fotogrammi aggiunti a zero
        const int t = m - 2;
        // spettro coniugato completo (simmetria hermitiana): ifft(X) = conj(fft(conj(X))) / N
        buf[0] = std::complex<double>(re[size_t(t)], -im[size_t(t)]);
        buf[kNfft / 2] = 0;  // ultimo bin rimosso dal modello
        for (int k = 1; k < kBins; ++k) {
            const double r = re[size_t(k) * size_t(T) + size_t(t)], i = im[size_t(k) * size_t(T) + size_t(t)];
            buf[size_t(k)] = std::complex<double>(r, -i);
            buf[size_t(kNfft - k)] = std::complex<double>(r, i);
        }
        fft.transform(buf.data());
        for (int n = 0; n < kNfft; ++n) acc[s0 + size_t(n)] += net.window[size_t(n)] * buf[size_t(n)].real() * scale;
    }
    const size_t off = size_t(kNfft / 2) + size_t(kHop / 2 * 3);  // center=True, poi il bordo di _ispec
    for (int j = 0; j < L; ++j) {
        const size_t p = off + size_t(j);
        out[j] += float(env[p] > 1e-11 ? acc[p] / env[p] : 0.0);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Caricamento del modello

float halfToFloat(uint16_t h) {
    const uint32_t s = uint32_t(h >> 15) << 31;
    uint32_t e = (h >> 10) & 0x1f, m = h & 0x3ff, f;
    if (e == 0) {
        if (m == 0) f = s;
        else {
            int k = 0;
            while (!(m & 0x400)) { m <<= 1; ++k; }
            f = s | (uint32_t(113 - k) << 23) | ((m & 0x3ff) << 13);
        }
    } else if (e == 31) {
        f = s | 0x7f800000u | (m << 13);
    } else {
        f = s | ((e + 112) << 23) | (m << 13);
    }
    float out;
    std::memcpy(&out, &f, 4);
    return out;
}

struct Tensors {
    std::map<std::string, std::pair<std::vector<int>, Vec>> t;
    std::string err;
    bool take(const std::string& k, const std::vector<int>& shape, Vec& dst) {
        auto it = t.find(k);
        if (it == t.end()) { if (err.empty()) err = "missing tensor: " + k; return false; }
        if (!shape.empty() && it->second.first != shape) { if (err.empty()) err = "wrong-size tensor: " + k; return false; }
        dst = std::move(it->second.second);
        return true;
    }
    const std::vector<int>* shape(const std::string& k) const {
        auto it = t.find(k);
        return it == t.end() ? nullptr : &it->second.first;
    }
};

bool loadConv(Tensors& T, const std::string& p, Conv& c) {
    const std::vector<int>* s = T.shape(p + ".weight");
    if (!s || s->size() < 3) { if (T.err.empty()) T.err = "missing tensor: " + p; return false; }
    c.cout = (*s)[0];
    c.cin = (*s)[1];
    c.kh = s->size() == 4 ? (*s)[2] : 1;
    c.kw = s->size() == 4 ? (*s)[3] : (*s)[2];
    return T.take(p + ".weight", {}, c.w) && T.take(p + ".bias", {c.cout}, c.b);
}

bool loadConvTr(Tensors& T, const std::string& p, ConvTr& c, int keep0 = 0, int keepN = -1) {
    const std::vector<int>* s = T.shape(p + ".weight");
    if (!s || s->size() < 3) { if (T.err.empty()) T.err = "missing tensor: " + p; return false; }
    const int cin = (*s)[0], coutAll = (*s)[1], k = (*s)[2];
    Vec w, b;
    if (!T.take(p + ".weight", {}, w) || !T.take(p + ".bias", {coutAll}, b)) return false;
    if (keepN < 0) keepN = coutAll;
    c.cin = cin;
    c.cout = keepN;
    c.k = k;
    c.w.assign(size_t(keepN) * size_t(k) * size_t(cin), 0.0f);
    for (int ci = 0; ci < cin; ++ci)
        for (int co = 0; co < keepN; ++co)
            for (int kk = 0; kk < k; ++kk)
                c.w[(size_t(co) * size_t(k) + size_t(kk)) * size_t(cin) + size_t(ci)] =
                    w[(size_t(ci) * size_t(coutAll) + size_t(co + keep0)) * size_t(k) + size_t(kk)];
    c.b.assign(b.begin() + keep0, b.begin() + keep0 + keepN);
    return true;
}

bool loadAffine(Tensors& T, const std::string& p, int n, Affine& a) {
    return T.take(p + ".weight", {n}, a.w) && T.take(p + ".bias", {n}, a.b);
}

bool loadDConv(Tensors& T, const std::string& p, int C, DLayer (&d)[2]) {
    for (int j = 0; j < 2; ++j) {
        const std::string q = p + ".dconv.layers." + std::to_string(j) + ".";
        DLayer& l = d[j];
        l.dil = 1 << j;
        if (!loadConv(T, q + "0", l.c1) || !loadAffine(T, q + "1", l.c1.cout, l.n1) || !loadConv(T, q + "3", l.c2) ||
            !loadAffine(T, q + "4", 2 * C, l.n2) || !T.take(q + "6.scale", {C}, l.scale))
            return false;
        if (l.c1.cin != C || l.c2.cout != 2 * C) { T.err = "unexpected dconv shape: " + q; return false; }
    }
    return true;
}

bool loadLin(Tensors& T, const std::string& p, int out, int in, Lin& l) {
    l.out = out;
    l.in = in;
    return T.take(p + ".weight", {out, in}, l.w) && T.take(p + ".bias", {out}, l.b);
}

bool loadTLayer(Tensors& T, const std::string& p, bool cross, TLayer& l) {
    l.cross = cross;
    const std::string a = p + (cross ? ".cross_attn" : ".self_attn");
    l.inp.out = 3 * kDim;
    l.inp.in = kDim;
    bool ok = T.take(a + ".in_proj_weight", {3 * kDim, kDim}, l.inp.w) && T.take(a + ".in_proj_bias", {3 * kDim}, l.inp.b) &&
              loadLin(T, a + ".out_proj", kDim, kDim, l.outp) && loadLin(T, p + ".linear1", kHidden, kDim, l.l1) &&
              loadLin(T, p + ".linear2", kDim, kHidden, l.l2) && loadAffine(T, p + ".norm1", kDim, l.n1) &&
              loadAffine(T, p + ".norm2", kDim, l.n2) && loadAffine(T, p + ".norm_out", kDim, l.nout) &&
              T.take(p + ".gamma_1.scale", {kDim}, l.g1) && T.take(p + ".gamma_2.scale", {kDim}, l.g2);
    if (ok && cross) ok = loadAffine(T, p + ".norm3", kDim, l.n3);
    return ok;
}

bool fileExistsS(const std::string& p) { return platform::isFile(p); }
std::string dirOfS(const std::string& p) { return platform::dirOf(p); }

}  // namespace

bool DemucsVocals::load(const std::string& path, std::string& err) {
    net_.reset();
    std::ifstream f(platform::fsPath(path), std::ios::binary);
    if (!f) { err = "model not found: " + path; return false; }
    auto u32 = [&f]() { uint32_t v = 0; f.read(reinterpret_cast<char*>(&v), 4); return v; };
    char magic[4];
    f.read(magic, 4);
    if (!f || std::memcmp(magic, "FCPM", 4) != 0 || u32() != 2) { err = "invalid model format"; return false; }
    const uint32_t count = u32();
    if (count > 10000) { err = "damaged model"; return false; }
    Tensors T;
    std::vector<uint16_t> raw;
    for (uint32_t i = 0; i < count && f; ++i) {
        const uint32_t nl = u32();
        if (nl == 0 || nl > 256) { err = "damaged model"; return false; }
        std::string name(nl, '\0');
        f.read(&name[0], nl);
        const uint32_t nd = u32();
        if (nd > 6) { err = "damaged model"; return false; }
        std::vector<int> shape;
        size_t n = 1;
        for (uint32_t k = 0; k < nd; ++k) { const uint32_t d = u32(); if (d > (1u << 24)) { err = "damaged model"; return false; } shape.push_back(int(d)); n *= d; }
        if (n > (size_t(1) << 24)) { err = "damaged model"; return false; }
        const uint32_t type = u32();
        Vec v(n);
        if (type == 1) {
            raw.resize(n);
            f.read(reinterpret_cast<char*>(raw.data()), std::streamsize(n * 2));
            for (size_t k = 0; k < n; ++k) v[k] = halfToFloat(raw[k]);
        } else if (type == 0) {
            f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n * 4));
        } else {
            err = "damaged model";
            return false;
        }
        T.t[name] = {shape, std::move(v)};
    }
    if (!f) { err = "incomplete model"; return false; }

    auto net = std::make_shared<Net>();
    bool ok = true;
    for (int i = 0; i < 4 && ok; ++i) {
        const int C = 48 << i;
        const std::string e = "encoder." + std::to_string(i), te = "tencoder." + std::to_string(i);
        ok = loadConv(T, e + ".conv", net->enc[i].conv) && loadConv(T, e + ".rewrite", net->enc[i].rw) &&
             loadDConv(T, e, C, net->enc[i].d) && loadConv(T, te + ".conv", net->tenc[i].conv) &&
             loadConv(T, te + ".rewrite", net->tenc[i].rw) && loadDConv(T, te, C, net->tenc[i].d);
        // decoder.0 e' il piu' profondo (384 canali); decoder.3 esce con 16 canali: si tengono i 4 della voce (12..15)
        const int Cd = 384 >> i;
        const std::string d = "decoder." + std::to_string(i), td = "tdecoder." + std::to_string(i);
        const bool last = i == 3;
        ok = ok && loadConvTr(T, d + ".conv_tr", net->dec[i].tr, last ? 12 : 0, last ? 4 : -1) &&
             loadConv(T, d + ".rewrite", net->dec[i].rw) && loadDConv(T, d, Cd, net->dec[i].d) &&
             loadConvTr(T, td + ".conv_tr", net->tdec[i].tr, last ? 6 : 0, last ? 2 : -1) &&
             loadConv(T, td + ".rewrite", net->tdec[i].rw) && loadDConv(T, td, Cd, net->tdec[i].d);
    }
    ok = ok && T.take("freq_emb.embedding.weight", {512, 48}, net->freqEmb) &&
         loadConv(T, "channel_upsampler", net->up) && loadConv(T, "channel_downsampler", net->down) &&
         loadConv(T, "channel_upsampler_t", net->upT) && loadConv(T, "channel_downsampler_t", net->downT) &&
         loadAffine(T, "crosstransformer.norm_in", kDim, net->normIn) &&
         loadAffine(T, "crosstransformer.norm_in_t", kDim, net->normInT);
    for (int i = 0; i < 5 && ok; ++i) {
        const bool cross = i % 2 == 1;
        ok = loadTLayer(T, "crosstransformer.layers." + std::to_string(i), cross, net->L[i]) &&
             loadTLayer(T, "crosstransformer.layers_t." + std::to_string(i), cross, net->LT[i]);
    }
    if (!ok) { err = T.err.empty() ? "invalid model" : T.err; return false; }
    if (net->enc[0].conv.cin != 4 || net->enc[0].conv.kh != 8 || net->tenc[0].conv.cin != 2 || net->dec[3].rw.kh != 3 ||
        net->up.cout != kDim || net->up.cin != 384) {
        err = "unexpected model architecture";
        return false;
    }
    net->window.resize(kNfft);
    for (int n = 0; n < kNfft; ++n) net->window[size_t(n)] = float(0.5 - 0.5 * std::cos(2 * kPiD * n / kNfft));
    net_ = net;
    return true;
}

void DemucsVocals::forward(const float* l, const float* r, float* vocL, float* vocR) const {
    const Net& n = *net_;
    const int L = kSegment;
    const int T = (L + kHop - 1) / kHop;  // 336 fotogrammi
    Fft fft(kNfft);

    // Ramo spettrale: "complex as channels" (4, 2048, T), normalizzato (media e deviazione standard corretta)
    Vec x(size_t(4) * kBins * size_t(T));
    spec(n, l, L, T, x.data(), 0, fft);
    spec(n, r, L, T, x.data(), 1, fft);
    double s = 0, v = 0;
    for (float q : x) s += q;
    const double mean = s / double(x.size());
    for (float q : x) v += (q - mean) * (q - mean);
    const double stdv = std::sqrt(v / double(x.size() - 1));
    for (float& q : x) q = float((q - mean) / (1e-5 + stdv));

    // Ramo temporale
    Vec xt(size_t(2) * size_t(L));
    s = 0;
    for (int i = 0; i < L; ++i) s += double(l[i]) + double(r[i]);
    const double meant = s / (2.0 * L);
    v = 0;
    for (int i = 0; i < L; ++i) v += (l[i] - meant) * (l[i] - meant) + (r[i] - meant) * (r[i] - meant);
    const double stdt = std::sqrt(v / (2.0 * L - 1));
    for (int i = 0; i < L; ++i) {
        xt[size_t(i)] = float((l[i] - meant) / (1e-5 + stdt));
        xt[size_t(L + i)] = float((r[i] - meant) / (1e-5 + stdt));
    }

    // Codificatori
    Vec saved[4], savedT[4];
    int lensT[4];
    int F = kBins, Lt = L;
    for (int i = 0; i < 4; ++i) {
        lensT[i] = Lt;
        encodeTime(n.tenc[i], xt, Lt);
        savedT[i] = xt;
        encodeFreq(n.enc[i], x, F, T);
        if (i == 0) {  // embedding di frequenza: x += 0,2 * 10 * emb[f, c]
            const int C = n.enc[0].conv.cout;
            for (int c = 0; c < C; ++c)
                for (int f = 0; f < F; ++f) {
                    const float e = 2.0f * n.freqEmb[size_t(f) * size_t(C) + size_t(c)];
                    float* p = x.data() + (size_t(c) * size_t(F) + size_t(f)) * size_t(T);
                    for (int t = 0; t < T; ++t) p[t] += e;
                }
        }
        saved[i] = x;
    }

    // Transformer incrociato: ramo spettrale (384, F=8, T) e temporale (384, Lt)
    {
        const int Fr = F, N = Fr * T, M = Lt;
        Vec u;
        int Ho, Wo;
        conv2d(n.up, x.data(), 1, N, 1, 1, 0, 0, 1, u, Ho, Wo);  // (512, F*T), ordine (f, t)
        Vec tok(size_t(N) * kDim), tokT(size_t(M) * kDim);
        for (int c = 0; c < kDim; ++c)
            for (int f = 0; f < Fr; ++f)
                for (int t = 0; t < T; ++t) tok[(size_t(t) * size_t(Fr) + size_t(f)) * kDim + size_t(c)] = u[(size_t(c) * size_t(Fr) + size_t(f)) * size_t(T) + size_t(t)];
        layerNorm(tok.data(), tok.data(), N, n.normIn);
        // embedding sinusoidale 2D: prima meta' dei canali sul tempo, seconda sulla frequenza
        const int half = kDim / 2;
        for (int t = 0; t < T; ++t)
            for (int f = 0; f < Fr; ++f) {
                float* p = tok.data() + (size_t(t) * size_t(Fr) + size_t(f)) * kDim;
                for (int i = 0; i < half / 2; ++i) {
                    const double div = std::exp(double(2 * i) * -(std::log(10000.0) / half));
                    p[2 * i] += float(std::sin(t * div));
                    p[2 * i + 1] += float(std::cos(t * div));
                    p[half + 2 * i] += float(std::sin(f * div));
                    p[half + 2 * i + 1] += float(std::cos(f * div));
                }
            }
        conv2d(n.upT, xt.data(), 1, M, 1, 1, 0, 0, 1, u, Ho, Wo);  // (512, M)
        for (int c = 0; c < kDim; ++c)
            for (int t = 0; t < M; ++t) tokT[size_t(t) * kDim + size_t(c)] = u[size_t(c) * size_t(M) + size_t(t)];
        layerNorm(tokT.data(), tokT.data(), M, n.normInT);
        for (int t = 0; t < M; ++t) {
            float* p = tokT.data() + size_t(t) * kDim;
            for (int i = 0; i < half; ++i) {
                const double ph = t / std::pow(10000.0, double(i) / (half - 1));
                p[i] += float(std::cos(ph));
                p[half + i] += float(std::sin(ph));
            }
        }
        for (int i = 0; i < 5; ++i) {
            if (!n.L[i].cross) {
                tlayer(n.L[i], tok, N, nullptr, 0);
                tlayer(n.LT[i], tokT, M, nullptr, 0);
            } else {
                Vec old = tok;
                tlayer(n.L[i], tok, N, &tokT, M);
                tlayer(n.LT[i], tokT, M, &old, N);
            }
        }
        u.resize(size_t(kDim) * size_t(N));
        for (int c = 0; c < kDim; ++c)
            for (int f = 0; f < Fr; ++f)
                for (int t = 0; t < T; ++t) u[(size_t(c) * size_t(Fr) + size_t(f)) * size_t(T) + size_t(t)] = tok[(size_t(t) * size_t(Fr) + size_t(f)) * kDim + size_t(c)];
        conv2d(n.down, u.data(), 1, N, 1, 1, 0, 0, 1, x, Ho, Wo);
        u.resize(size_t(kDim) * size_t(M));
        for (int c = 0; c < kDim; ++c)
            for (int t = 0; t < M; ++t) u[size_t(c) * size_t(M) + size_t(t)] = tokT[size_t(t) * kDim + size_t(c)];
        conv2d(n.downT, u.data(), 1, M, 1, 1, 0, 0, 1, xt, Ho, Wo);
    }

    // Decodificatori
    for (int i = 0; i < 4; ++i) {
        const int lev = 3 - i;
        const bool last = i == 3;
        decodeFreq(n.dec[i], x, saved[lev], F, T, last);
        decodeTime(n.tdec[i], xt, savedT[lev], Lt, lensT[lev], last);
        Lt = lensT[lev];
        saved[lev].clear();
        savedT[lev].clear();
    }

    // Uscita: ramo temporale + iSTFT del ramo spettrale, entrambi riportati alla scala dell'ingresso
    for (int i = 0; i < L; ++i) {
        vocL[i] = float(xt[size_t(i)] * stdt + meant);
        vocR[i] = float(xt[size_t(L + i)] * stdt + meant);
    }
    const size_t plane = size_t(kBins) * size_t(T);
    for (float& q : x) q = float(q * stdv + mean);
    ispec(n, x.data(), x.data() + plane, T, L, vocL, fft);
    ispec(n, x.data() + 2 * plane, x.data() + 3 * plane, T, L, vocR, fft);
}

bool DemucsVocals::separate(const AudioBuffer& in, AudioBuffer& vocals, std::string& err,
                            std::function<bool(double)> progress, int shifts, int threads) const {
    if (!net_) { err = "separation model not loaded"; return false; }
    if (in.r.size() != in.l.size()) { err = "invalid audio buffer"; return false; }
    vocals.sampleRate = in.sampleRate;
    const size_t frames = in.frames();
    if (frames == 0) { vocals.l.clear(); vocals.r.clear(); return true; }

    AudioBuffer a;
    if (std::abs(in.sampleRate - kRate) > 1e-6) {
        if (!resample(in, kRate, a, err)) return false;
    } else {
        a = in;
    }
    const size_t n = a.frames();

    // Normalizzazione di Demucs (separate.py): media e deviazione standard del mono
    double s = 0, v = 0;
    for (size_t i = 0; i < n; ++i) s += 0.5 * (double(a.l[i]) + double(a.r[i]));
    const double refMean = s / double(n);
    for (size_t i = 0; i < n; ++i) { const double d = 0.5 * (double(a.l[i]) + double(a.r[i])) - refMean; v += d * d; }
    const double refStd = n > 1 ? std::sqrt(v / double(n - 1)) : 0.0;
    if (!(refStd > 1e-9)) {  // silenzio (o costante): nessuna voce
        vocals.l.assign(frames, 0.0f);
        vocals.r.assign(frames, 0.0f);
        if (progress) progress(1.0);
        return true;
    }

    // Segnale normalizzato con margine per gli spostamenti (shifts) di apply_model
    const size_t maxShift = shifts > 0 ? size_t(kRate / 2) : 0;
    const size_t U = n + 2 * maxShift;
    std::vector<float> ul(U, 0.0f), ur(U, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        ul[maxShift + i] = float((a.l[i] - refMean) / refStd);
        ur[maxShift + i] = float((a.r[i] - refMean) / refStd);
    }

    const int passes = std::max(1, shifts);
    std::vector<size_t> shiftOff(size_t(passes), 0);
    uint64_t rng = 42;
    for (int p = 0; p < passes && shifts > 0; ++p) {  // spostamenti pseudo-casuali ma riproducibili in [0, maxShift]
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        shiftOff[size_t(p)] = size_t((rng >> 33) % (maxShift + 1));
    }

    const size_t seg = kSegment, stride = size_t(0.75 * kSegment);
    std::vector<float> weight(seg);
    for (size_t i = 0; i < seg / 2; ++i) weight[i] = float(i + 1);
    for (size_t i = seg / 2; i < seg; ++i) weight[i] = float(seg - i);
    const float wmax = *std::max_element(weight.begin(), weight.end());
    for (float& w : weight) w /= wmax;

    struct Job { int pass; size_t base, length, off; };
    std::vector<Job> jobs;
    for (int p = 0; p < passes; ++p) {
        const size_t base = shifts > 0 ? shiftOff[size_t(p)] : 0;
        const size_t length = shifts > 0 ? n + maxShift - base : n;
        for (size_t off = 0; off < length; off += stride) jobs.push_back({p, base, length, off});
    }
    using Acc = std::vector<std::vector<float>>;
    Acc accL = Acc(size_t(passes)), accR = Acc(size_t(passes)), accW = Acc(size_t(passes));
    for (int p = 0; p < passes; ++p) {
        const size_t length = shifts > 0 ? n + maxShift - shiftOff[size_t(p)] : n;
        accL[size_t(p)].assign(length, 0.0f);
        accR[size_t(p)].assign(length, 0.0f);
        accW[size_t(p)].assign(length, 0.0f);
    }

    std::mutex mu;
    std::atomic<size_t> next{0};
    std::atomic<bool> stop{false};
    size_t done = 0;
    auto worker = [&]() {
        std::vector<float> il(seg), ir(seg), ol(seg), orr(seg);
        for (;;) {
            const size_t j = next++;
            if (j >= jobs.size() || stop.load()) return;
            const Job& jb = jobs[j];
            const size_t chunk = std::min(seg, jb.length - jb.off);
            const size_t delta = seg - chunk;
            // TensorChunk.padded: finestra centrata sul pezzo, presa dal segnale sottostante (zeri fuori)
            const long start = long(jb.base + jb.off) - long(delta / 2);
            for (size_t i = 0; i < seg; ++i) {
                const long p = start + long(i);
                const bool in = p >= 0 && size_t(p) < U;
                il[i] = in ? ul[size_t(p)] : 0.0f;
                ir[i] = in ? ur[size_t(p)] : 0.0f;
            }
            forward(il.data(), ir.data(), ol.data(), orr.data());
            std::lock_guard<std::mutex> g(mu);
            float* dl = accL[size_t(jb.pass)].data() + jb.off;
            float* dr = accR[size_t(jb.pass)].data() + jb.off;
            float* dw = accW[size_t(jb.pass)].data() + jb.off;
            for (size_t i = 0; i < chunk; ++i) {  // center_trim: si scartano delta/2 campioni a sinistra
                const float w = weight[i];
                dl[i] += w * ol[delta / 2 + i];
                dr[i] += w * orr[delta / 2 + i];
                dw[i] += w;
            }
            ++done;
            if (progress && !progress(double(done) / double(jobs.size()))) stop.store(true);
        }
    };
    int nt = threads > 0 ? threads : int(std::thread::hardware_concurrency());
    if (const char* e = std::getenv("RESTAURO_DEMUCS_THREADS")) if (std::atoi(e) > 0) nt = std::atoi(e);
    if (threads <= 0) nt = std::min(nt, 6);  // ~350 MB per segmento in parallelo (su ogni sistema)
    nt = std::max(1, std::min(nt, int(jobs.size())));
    std::vector<std::thread> pool;
    for (int t = 1; t < nt; ++t) pool.emplace_back(worker);
    worker();
    for (auto& t : pool) t.join();
    if (stop.load()) { err = "cancelled"; return false; }

    AudioBuffer out44;
    out44.sampleRate = kRate;
    out44.l.assign(n, 0.0f);
    out44.r.assign(n, 0.0f);
    for (int p = 0; p < passes; ++p) {
        const size_t skip = shifts > 0 ? maxShift - shiftOff[size_t(p)] : 0;
        for (size_t i = 0; i < n; ++i) {
            const size_t k = skip + i;
            const float w = accW[size_t(p)][k] > 0 ? accW[size_t(p)][k] : 1.0f;
            out44.l[i] += accL[size_t(p)][k] / w;
            out44.r[i] += accR[size_t(p)][k] / w;
        }
    }
    for (size_t i = 0; i < n; ++i) {
        out44.l[i] = float(out44.l[i] / passes * refStd + refMean);
        out44.r[i] = float(out44.r[i] / passes * refStd + refMean);
    }

    if (std::abs(in.sampleRate - kRate) > 1e-6) {
        if (!resample(out44, in.sampleRate, vocals, err)) return false;
    } else {
        vocals = std::move(out44);
    }
    vocals.sampleRate = in.sampleRate;
    vocals.l.resize(frames, 0.0f);
    vocals.r.resize(frames, 0.0f);
    return true;
}

std::string findDemucsModel(const std::string& exePath) {
    if (const char* e = std::getenv("RESTAURO_DEMUCS_MODEL")) if (fileExistsS(e)) return e;
    std::string exe = exePath;
    if (exe.empty() || exe.find_first_of("/\\") == std::string::npos) exe = platform::exePath();
    const std::string d = dirOfS(exe);
    for (const std::string& c : {d + "/demucs-vocals.fcpm", d + "/../models/demucs-vocals.fcpm",
                                 d + "/../Resources/demucs-vocals.fcpm", std::string("models/demucs-vocals.fcpm")})
        if (fileExistsS(c)) return c;
    // una sola copia (84 MB) per app e plugin: dati dell'utente, installer, app RESTAURO, poi FCP PRECISION (stesso file)
    std::vector<std::string> dirs;
    const std::string dd = platform::dataDir();
    if (!dd.empty()) dirs.push_back(dd);
#if defined(__APPLE__)
    const char* h = std::getenv("HOME");
    const std::string home = h ? h : "";
    for (const char* sub : {"/Library/Application Support/FCP RESTAURO", "/Applications/FCP RESTAURO.app/Contents/Resources",
                            "/Library/Application Support/FCP PRECISION"}) {
        dirs.push_back(sub);
        if (!home.empty()) dirs.push_back(home + sub);
    }
#endif
#if defined(_WIN32)
    if (const char* pf = std::getenv("ProgramFiles")) dirs.push_back(std::string(pf) + "/FCP RESTAURO/app/resources");
#elif !defined(__APPLE__)
    if (const char* u = std::getenv("HOME")) dirs.push_back(std::string(u) + "/.local/share/fcp-restauro/app/resources");
#endif
    for (const std::string& m : dirs)
        if (fileExistsS(m + "/demucs-vocals.fcpm")) return m + "/demucs-vocals.fcpm";
    return "";
}

static std::mutex gDemucsMu;
static std::shared_ptr<DemucsVocals> gDemucs;

const DemucsVocals* sharedDemucs(const std::string& exePath) {
    std::lock_guard<std::mutex> g(gDemucsMu);
    if (!gDemucs) {
        const std::string path = findDemucsModel(exePath);
        if (!path.empty()) {
            auto d = std::make_shared<DemucsVocals>();
            std::string err;
            if (d->load(path, err)) gDemucs = d;
            else std::fprintf(stderr, "FCP RESTAURO: %s\n", err.c_str());
        }
    }
    return gDemucs.get();
}

bool separateVocals(const AudioBuffer& in, AudioBuffer& vocals, std::string& err, std::function<bool(double)> progress) {
    const DemucsVocals* m = sharedDemucs();
    if (!m) { err = "separation model demucs-vocals.fcpm not found"; return false; }
    return m->separate(in, vocals, err, std::move(progress));
}

}  // namespace restauro
