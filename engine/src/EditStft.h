// FCP RESTAURO - EDITOR: pezzi comuni ai moduli in differita (interno al motore).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "restauro/Dsp.h"
#include "restauro/Edit.h"
#include "restauro/Fft.h"

namespace restauro {
namespace edit {

using Block = std::vector<std::vector<float>>;

inline int fftSizeFor(double fs) { return fs >= 176400 ? 8192 : fs >= 88200 ? 4096 : 2048; }
inline std::vector<double> rootHann(int n) {
    std::vector<double> w(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) w[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * i / n));
    return w;
}
inline void fotogramma(const std::vector<float>& x, long long st, const std::vector<double>& w, std::vector<double>& buf) {
    for (size_t j = 0; j < w.size(); ++j) {
        const long long i = st + (long long)j;
        buf[j] = i >= 0 && i < (long long)x.size() ? x[size_t(i)] * w[j] : 0.0;
    }
}
// stesso filtro (guadagno complesso per bin, 0..n/2) su tutto il segnale: STFT con passo n/4
template <class F> void stftEach(std::vector<float>& x, int n, F&& change) {
    const int H = n / 4, B = n / 2 + 1;
    const std::vector<double> w = rootHann(n);
    RealFft fft(n);
    std::vector<double> buf(static_cast<size_t>(n)), y(x.size(), 0.0);
    std::vector<cplx> X(static_cast<size_t>(B));
    for (long long st = -n + H; st < (long long)x.size(); st += H) {
        fotogramma(x, st, w, buf);
        fft.forward(buf.data(), X.data());
        change(X.data(), B);
        fft.inverse(X.data(), buf.data());
        for (int j = 0; j < n; ++j) {
            const long long i = st + j;
            if (i >= 0 && i < (long long)x.size()) y[size_t(i)] += buf[size_t(j)] * w[size_t(j)] * 0.5;
        }
    }
    for (size_t i = 0; i < x.size(); ++i) x[i] = float(y[i]);
}
inline bool rangeOf(const Document& d, const Selection& sel, size_t& s0, size_t& s1) {
    const long long N = (long long)d.frames();
    s0 = 0; s1 = size_t(N);
    if (sel.t1 > sel.t0) {
        s0 = size_t(std::clamp(std::llround(sel.t0 * d.fs()), 0LL, N));
        s1 = size_t(std::clamp(std::llround(sel.t1 * d.fs()), 0LL, N));
    }
    return s1 > s0;
}
inline void say(const Note& n, const char* f, double a, double b = 0) {
    if (!n) return;
    char t[96];
    std::snprintf(t, sizeof t, f, a, b);
    *n = t;
}
inline double levelOf(double db) { return db <= -59.5 ? 0.0 : dbToLin(db); }  // manopole con OFF in fondo

// voce di un blocco con la rete (EditMore.cpp), tutti i canali
bool separateBlock(const std::string& exe, const Block& x, double fs, const std::shared_ptr<VoiceCache>& cache,
                   const Progress& progress, Block& voice, std::string& err);

// sinc con finestra di Hann a T punti, letta in posizioni qualsiasi; cut < 1 abbassa il taglio (contro l'aliasing)
class SincReader {
public:
    explicit SincReader(double cut = 1.0) : cut_(std::min(1.0, cut)), half_(int(std::ceil(32 / cut_))), t_(size_t(half_) * kRes + 2) {
        for (size_t i = 0; i < t_.size(); ++i) {
            const double d = double(i) / kRes, u = d / half_;
            t_[i] = float(u >= 1 ? 0.0 : (d < 1e-9 ? cut_ : std::sin(kPi * d * cut_) / (kPi * d)) * (0.5 + 0.5 * std::cos(kPi * u)));
        }
    }
    double at(const std::vector<float>& x, double p) const {
        const long long i0 = (long long)std::floor(p) - half_ + 1, i1 = i0 + 2 * half_;
        double s = 0;
        for (long long i = std::max(0LL, i0); i < std::min((long long)x.size(), i1); ++i) {
            const double d = std::fabs(p - double(i)) * kRes;
            const size_t k = size_t(d);
            if (k + 1 >= t_.size()) continue;
            const double f = d - double(k);
            s += x[size_t(i)] * (t_[k] * (1 - f) + t_[k + 1] * f);
        }
        return s;
    }

private:
    static constexpr int kRes = 512;
    double cut_;
    int half_;
    std::vector<float> t_;
};

// file lunghi: pezzi da sec secondi sovrapposti di ov secondi, incrociati. fn(pezzo, inizio) lavora sul posto.
template <class F> bool inPieces(Block& x, double fs, double sec, double ov, F&& fn) {
    const size_t L = x[0].size(), P = size_t(sec * fs), O = size_t(ov * fs);
    if (L <= P + P / 2) return fn(x, size_t(0));
    Block y(x.size(), std::vector<float>(L, 0.f));
    for (size_t s = 0; s < L;) {
        size_t e = std::min(L, s + P);
        if (L - e < P / 2) e = L;
        const size_t a = s > 0 ? s - O : 0;  // il pezzo comincia prima: i primi O campioni si incrociano
        Block p(x.size());
        for (size_t c = 0; c < x.size(); ++c) p[c].assign(x[c].begin() + long(a), x[c].begin() + long(e));
        if (!fn(p, a)) return false;
        for (size_t c = 0; c < x.size(); ++c)
            for (size_t i = a; i < e; ++i) {
                const double w = s > 0 && i < s ? 0.5 - 0.5 * std::cos(kPi * (double(i - a) + 0.5) / double(O)) : 1.0;
                y[c][i] = float(y[c][i] * (1 - w) + p[c][i - a] * w);
            }
        s = e;
    }
    x.swap(y);
    return true;
}

// spettri di tutto un pezzo: fotogrammi da -n + H, passo H
struct Stft {
    int n, H, B;
    size_t F = 0;
    std::vector<std::complex<float>> X;
    std::complex<float>* row(size_t f) { return &X[f * size_t(B)]; }
    const std::complex<float>* row(size_t f) const { return &X[f * size_t(B)]; }
    Stft(int size, int hop) : n(size), H(hop), B(size / 2 + 1) {}
    void analyse(const std::vector<float>& x) {
        const std::vector<double> w = rootHann(n);
        RealFft fft(n);
        std::vector<double> buf(static_cast<size_t>(n));
        std::vector<cplx> Z(static_cast<size_t>(B));
        F = (x.size() + size_t(n) - 1) / size_t(H);
        X.resize(F * size_t(B));
        for (size_t f = 0; f < F; ++f) {
            fotogramma(x, start(f), w, buf);
            fft.forward(buf.data(), Z.data());
            for (int k = 0; k < B; ++k) row(f)[k] = std::complex<float>(Z[size_t(k)]);
        }
    }
    long long start(size_t f) const { return (long long)f * H - n + H; }
    void synth(std::vector<float>& x) const {
        const std::vector<double> w = rootHann(n);
        RealFft fft(n);
        std::vector<double> buf(static_cast<size_t>(n)), y(x.size(), 0.0);
        std::vector<cplx> Z(static_cast<size_t>(B));
        const double g = 2.0 * H / n;
        for (size_t f = 0; f < F; ++f) {
            for (int k = 0; k < B; ++k) Z[size_t(k)] = cplx(row(f)[k]);
            fft.inverse(Z.data(), buf.data());
            const long long st = start(f);
            for (int j = 0; j < n; ++j) {
                const long long i = st + j;
                if (i >= 0 && i < (long long)x.size()) y[size_t(i)] += buf[size_t(j)] * w[size_t(j)] * g;
            }
        }
        for (size_t i = 0; i < x.size(); ++i) x[i] = float(y[i]);
    }
};

// lavoro diviso fra i processori: fn(indice)
template <class F> void parallelFor(int count, F&& fn) {
    const int nt = std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
    std::atomic<int> next{0};
    auto body = [&] { for (int i; (i = next.fetch_add(1)) < count;) fn(i); };
    std::vector<std::thread> pool;
    for (int t = 1; t < std::min(nt, count); ++t) pool.emplace_back(body);
    body();
    for (auto& t : pool) t.join();
}

// inviluppo spettrale (logaritmo) dal logaritmo del modulo: cepstrum, tenuti solo i tempi corti
inline void fft2env(const Fft& f, std::vector<cplx>& q, int lif, std::vector<double>& env) {
    const int n = f.size();
    f.transform(q.data());
    for (int k = 0; k < n; ++k) {
        const int t = std::min(k, n - k);
        q[size_t(k)] *= t <= lif ? (t > lif * 3 / 4 ? 0.5 + 0.5 * std::cos(kPi * (t - lif * 0.75) / (lif * 0.25)) : 1.0) : 0.0;
    }
    f.inverse(q.data());
    for (size_t k = 0; k < env.size(); ++k) env[k] = q[k].real();
}

// traccia di riferimento allo stesso tempo e alla stessa frequenza di un blocco (al massimo due canali), spostata di lag
Block referenceAt(const Reference& ref, double fs, double blockStart, size_t L, double lag);
// TIME & PITCH con l'intonazione che cambia nel tempo: ratio(campione del blocco) = quante volte piu' acuto
bool timePitchCurve(Block& x, double fs, double stretch, const std::function<double(double)>& ratio, bool steady, bool voice,
                    const Progress& progress, std::string& err);

}  // namespace edit
}  // namespace restauro
