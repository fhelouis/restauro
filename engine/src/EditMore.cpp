// FCP RESTAURO - EDITOR, seconda serie di moduli in differita (vedi Edit.h): VOICE ISOLATE, AMBIENCE, EQ MATCH,
// INTERPOLATE, LOUDNESS, AZIMUTH, PHASE.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

#include "restauro/Dsp.h"
#include "restauro/Edit.h"
#include "EditStft.h"
#include "restauro/Separate.h"

namespace restauro {
namespace edit {

// ---------------------------------------------------------------- VOICE ISOLATE
bool separateBlock(const std::string& exe, const Block& x, double fs, const std::shared_ptr<VoiceCache>& cache,
                   const Progress& progress, Block& voice, std::string& err) {
    if (x.empty() || x[0].empty()) { err = "no audio"; return false; }
    uint64_t key = 1469598103934665603ull ^ uint64_t(fs);
    for (auto& c : x) {
        for (float v : c) { uint32_t u; std::memcpy(&u, &v, 4); key = (key ^ u) * 1099511628211ull; }
        key = (key ^ c.size()) * 1099511628211ull;
    }
    if (cache && cache->key == key && cache->voice.size() == x.size()) { voice = cache->voice; return true; }
    const DemucsVocals* net = sharedDemucs(exe);
    if (!net) { err = "the voice model (demucs-vocals.fcpm) is missing: install FCP RESTAURO again"; return false; }
    const Layout lay = layoutFor(int(x.size()));
    voice.assign(x.size(), std::vector<float>(x[0].size(), 0.f));
    const double parts = double(lay.pairs.size() + lay.monos.size());
    double done = 0;
    auto run = [&](int l, int r) {
        AudioBuffer in, out;
        in.sampleRate = fs; in.l = x[size_t(l)]; in.r = x[size_t(r)];
        auto pr = [&](double p) { return !progress || progress((done + p) / parts); };
        if (!net->separate(in, out, err, pr)) return false;
        if (l == r) for (size_t i = 0; i < out.l.size(); ++i) voice[size_t(l)][i] = 0.5f * (out.l[i] + out.r[i]);
        else { voice[size_t(l)] = std::move(out.l); voice[size_t(r)] = std::move(out.r); }
        done += 1;
        return true;
    };
    for (auto& p : lay.pairs) if (!run(p.first, p.second)) return false;
    for (int m : lay.monos) if (!run(m, m)) return false;
    if (cache) { cache->key = key; cache->voice = voice; }
    return true;
}
Processor voiceIsolate(const std::string& exe, double voiceDb, double restDb, std::shared_ptr<VoiceCache> cache, Progress progress) {
    return [=](Block& x, double fs, size_t, size_t, std::string& err) {
        Block voice;
        if (!separateBlock(exe, x, fs, cache, progress, voice, err)) return false;
        const double gv = levelOf(voiceDb), gr = levelOf(restDb);
        for (size_t c = 0; c < x.size(); ++c)
            for (size_t i = 0; i < x[c].size(); ++i) {
                const double v = voice[c][i], r = double(x[c][i]) - v;
                x[c][i] = float(gv * v + gr * r);
            }
        return true;
    };
}

// ---------------------------------------------------------------- AMBIENCE
static Ambience ambienceFrom(const Block& x, double fs, const std::vector<size_t>& starts, int n) {
    Ambience a;
    if (starts.empty()) return a;
    const int B = n / 2 + 1;
    const std::vector<double> w = rootHann(n);
    RealFft fft(n);
    std::vector<double> buf(static_cast<size_t>(n));
    std::vector<std::vector<cplx>> X(x.size(), std::vector<cplx>(static_cast<size_t>(B)));
    a.psd.assign(x.size(), std::vector<double>(size_t(B), 0.0));
    a.rho.assign(x.size(), std::vector<double>(size_t(B), 0.0));
    for (size_t st : starts)
        for (size_t c = 0; c < x.size(); ++c) {
            fotogramma(x[c], (long long)st, w, buf);
            fft.forward(buf.data(), X[c].data());
            for (int k = 0; k < B; ++k) {
                a.psd[c][size_t(k)] += std::norm(X[c][size_t(k)]) * 2.0 / n / double(starts.size());
                a.rho[c][size_t(k)] += std::real(X[c][size_t(k)] * std::conj(X[0][size_t(k)])) * 2.0 / n / double(starts.size());
            }
        }
    // media su 1/12 d'ottava (un rumore misurato per poco tempo e' frastagliato), poi la somiglianza fra i canali
    for (size_t c = x.size(); c-- > 0;)
        for (auto* v : {&a.psd[c], &a.rho[c]}) {
            std::vector<double> s(*v);
            for (int k = 0; k < B; ++k) {
                const int h = std::max(1, int(k * 0.03));
                double t = 0; int m = 0;
                for (int j = std::max(0, k - h); j <= std::min(B - 1, k + h); ++j) { t += s[size_t(j)]; ++m; }
                (*v)[size_t(k)] = t / m;
            }
        }
    for (size_t c = x.size(); c-- > 0;)
        for (int k = 0; k < B; ++k)
            a.rho[c][size_t(k)] = std::clamp(a.rho[c][size_t(k)] / std::sqrt(a.psd[c][size_t(k)] * a.psd[0][size_t(k)] + 1e-60), -1.0, 1.0);
    a.fs = fs; a.n = n;
    return a;
}

Ambience learnAmbience(const Document& d, const Selection& sel) {
    size_t s0, s1;
    if (d.empty() || !rangeOf(d, sel, s0, s1)) return {};
    const int n = fftSizeFor(d.fs());
    std::vector<size_t> st;
    for (size_t p = s0; p + size_t(n) <= s1; p += size_t(n / 2)) st.push_back(p);
    return st.size() < 3 ? Ambience() : ambienceFrom(d.audio(), d.fs(), st, n);
}

Processor ambience(bool add, double levelDb, const Ambience* learned, unsigned seed) {
    const Ambience given = learned && learned->valid() ? *learned : Ambience();
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        const size_t L = x.empty() ? 0 : x[0].size();
        const int n = fftSizeFor(fs), H = n / 4, B = n / 2 + 1;
        Ambience am = given;
        if (!am.valid() || am.fs != fs || am.psd.size() != x.size()) {
            // i momenti piu' silenziosi vicini (non il silenzio digitale): fra il 5 e il 25 % piu' basso
            std::vector<std::pair<double, size_t>> fr;
            for (size_t p = 0; p + size_t(n) <= L; p += size_t(n / 2)) {
                if (!add && p + size_t(n) > a && p < b) continue;
                double e = 0, mn = 1e30;
                for (int q = 0; q < 4; ++q) {  // un fotogramma con un pezzo vuoto non vale
                    double s = 0;
                    for (auto& c : x) for (int j = q * n / 4; j < (q + 1) * n / 4; ++j) s += double(c[p + size_t(j)]) * c[p + size_t(j)];
                    e += s; mn = std::min(mn, s);
                }
                if (mn > 1e-11 * n) fr.emplace_back(e, p);
            }
            if (fr.size() < 8) { err = "no room tone nearby: select a quiet piece, press LEARN, then select the hole"; return false; }
            std::sort(fr.begin(), fr.end());
            std::vector<size_t> st;
            for (size_t i = fr.size() / 20; i < std::max(fr.size() / 20 + 4, fr.size() / 4); ++i) st.push_back(fr[i].second);
            am = ambienceFrom(x, fs, st, n);
        }
        const double g = dbToLin(levelDb);
        const std::vector<double> w = rootHann(n);
        RealFft fft(n);
        std::mt19937 rng(seed);
        std::normal_distribution<double> gauss;
        const long long len = (long long)(b - a);
        std::vector<std::vector<double>> y(x.size(), std::vector<double>(size_t(len), 0.0));
        std::vector<double> buf(static_cast<size_t>(n));
        std::vector<double> n0(size_t(len + 2 * n)), nc(size_t(len + 2 * n));
        for (double& v : n0) v = gauss(rng);
        std::vector<cplx> X(static_cast<size_t>(B)), Z(static_cast<size_t>(B));
        for (size_t c = 0; c < x.size(); ++c) {
            for (double& v : nc) v = gauss(rng);
            for (long long st = 0; st + n <= len + 2 * n; st += H) {
                for (int j = 0; j < n; ++j) buf[size_t(j)] = n0[size_t(st + j)] * w[size_t(j)];
                fft.forward(buf.data(), X.data());
                for (int j = 0; j < n; ++j) buf[size_t(j)] = nc[size_t(st + j)] * w[size_t(j)];
                fft.forward(buf.data(), Z.data());
                for (int k = 0; k < B; ++k) {
                    const double r = c == 0 ? 1.0 : am.rho[c][size_t(k)];
                    X[size_t(k)] = (X[size_t(k)] * r + Z[size_t(k)] * std::sqrt(std::max(0.0, 1 - r * r))) * std::sqrt(am.psd[c][size_t(k)]);
                }
                fft.inverse(X.data(), buf.data());
                for (int j = 0; j < n; ++j) {
                    const long long i = st + j - n;
                    if (i >= 0 && i < len) y[c][size_t(i)] += buf[size_t(j)] * w[size_t(j)] * 0.5;
                }
            }
            for (long long i = 0; i < len; ++i) x[c][a + size_t(i)] = float((add ? double(x[c][a + size_t(i)]) : 0.0) + g * y[c][size_t(i)]);
        }
        return true;
    };
}

// ---------------------------------------------------------------- EQ MATCH
double eqBandHz(int b) { return 40.0 * std::exp2(b / 6.0); }

static std::vector<double> bandSpectrum(const Block& x, double fs, size_t a, size_t b) {
    const int n = fftSizeFor(fs) * 2, B = n / 2 + 1;
    const std::vector<double> w = rootHann(n);
    RealFft fft(n);
    std::vector<double> buf(static_cast<size_t>(n));
    std::vector<cplx> X(static_cast<size_t>(B));
    std::vector<std::vector<float>> fr;
    std::vector<double> lev;
    for (size_t p = a; p + size_t(n) <= b; p += size_t(n / 2)) {
        std::vector<float> P(size_t(B), 0.f);
        double e = 0;
        for (auto& c : x) {
            fotogramma(c, (long long)p, w, buf);
            fft.forward(buf.data(), X.data());
            for (int k = 0; k < B; ++k) { const double v = std::norm(X[size_t(k)]) * 2.0 / n; P[size_t(k)] += float(v); e += v; }
        }
        lev.push_back(powToDb(e));
        fr.push_back(std::move(P));
        if (fr.size() > 6000) break;  // qualche minuto basta, e la memoria resta piccola
    }
    if (fr.size() < 4) return {};
    std::vector<double> s = lev;
    std::sort(s.begin(), s.end());
    const double gate = s[size_t(double(s.size()) * 0.95)] - 25;
    std::vector<double> P(size_t(B), 0.0);
    int cnt = 0;
    for (size_t f = 0; f < fr.size(); ++f) {
        if (lev[f] < gate) continue;
        ++cnt;
        for (int k = 0; k < B; ++k) P[size_t(k)] += fr[f][size_t(k)];
    }
    std::vector<double> out(size_t(kEqBands), -200.0);
    const double bin = fs / n;
    for (int q = 0; q < kEqBands; ++q) {
        const double f = eqBandHz(q);
        if (f > 0.47 * fs) { out[size_t(q)] = out[size_t(q - 1)]; continue; }
        // triangolo in ottave largo un sesto per parte
        const int k0 = std::max(1, int(f * 0.891 / bin)), k1 = std::min(B - 1, int(std::ceil(f * 1.122 / bin)));
        double t = 0, ws = 0;
        for (int k = k0; k <= k1; ++k) {
            const double u = std::max(0.02, 1 - 6 * std::fabs(std::log2(k * bin / f)));
            t += u * P[size_t(k)]; ws += u;
        }
        out[size_t(q)] = powToDb(t / ws / std::max(1, cnt));
    }
    return out;
}
std::vector<double> eqSpectrum(const Document& d, const Selection& sel) {
    size_t s0, s1;
    if (d.empty() || !rangeOf(d, sel, s0, s1)) return {};
    return bandSpectrum(d.audio(), d.fs(), s0, s1);
}
std::vector<double> eqCurve(const std::vector<double>& own, const std::vector<double>& ref, double amount, double rangeDb) {
    std::vector<double> c(size_t(kEqBands), 0.0);
    if (own.size() != c.size() || ref.size() != c.size()) return c;
    double m = 0; int n = 0;
    for (int b = 0; b < kEqBands; ++b) {
        c[size_t(b)] = ref[size_t(b)] - own[size_t(b)];
        if (eqBandHz(b) >= 200 && eqBandHz(b) <= 4000) { m += c[size_t(b)]; ++n; }
    }
    m /= n;  // conta la forma, non il volume
    double mx = -300;
    for (double v : own) mx = std::max(mx, v);
    std::vector<double> t(c);
    for (int b = 0; b < kEqBands; ++b) {
        double s = 0, w = 0;
        for (int j = -2; j <= 2; ++j) {
            const int q = b + j;
            if (q < 0 || q >= kEqBands) continue;
            const double u = 3 - std::abs(j);
            s += u * (c[size_t(q)] - m); w += u;
        }
        double v = s / w;
        if (v > 0) v *= std::clamp((own[size_t(b)] - mx + 85) / 20, 0.0, 1.0);  // dove non c'e' suono non si alza il rumore
        t[size_t(b)] = std::clamp(v, -rangeDb, rangeDb) * amount;
    }
    return t;
}
Processor eqMatch(const std::vector<double>& ref, double amount, double rangeDb, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        if (ref.size() != size_t(kEqBands)) { err = "learn the sound you want first: select a piece that sounds right and press LEARN"; return false; }
        const std::vector<double> own = bandSpectrum(x, fs, a, b);
        if (own.empty()) { err = "select at least half a second"; return false; }
        const std::vector<double> c = eqCurve(own, ref, amount, rangeDb);
        const int n = fftSizeFor(fs) * 2;
        std::vector<double> g(size_t(n / 2 + 1));
        double mx = 0;
        for (double v : c) mx = std::max(mx, std::fabs(v));
        for (int k = 0; k <= n / 2; ++k) {
            const double q = std::clamp(6 * std::log2(std::max(1e-6, k * fs / n) / 40.0), 0.0, double(kEqBands - 1));
            const int i = std::min(int(q), kEqBands - 2);
            g[size_t(k)] = dbToLin(c[size_t(i)] * (1 - (q - i)) + c[size_t(i) + 1] * (q - i));
        }
        for (auto& ch : x) stftEach(ch, n, [&](cplx* X, int B) { for (int k = 0; k < B; ++k) X[k] *= g[size_t(k)]; });
        say(note, "up to %.1f dB", mx);
        return true;
    };
}

// ---------------------------------------------------------------- INTERPOLATE
Processor interpolate() {
    return [](Block& block, double fs, size_t a, size_t b, std::string& err) {
        const int len = int(b - a);
        if (len < 1 || len > int(0.080 * fs) + 1) { err = "select up to 80 ms (for longer holes use Retouch)"; return false; }
        for (auto& x : block) {
            // 42 ms per parte, con piu' peso vicino al buco (mezza finestra di Hann): provato su voci vere, 2-4 dB meglio di
            // una finestra intera piu' lunga
            const int L = int(x.size()), near_ = int(0.042 * fs), pre = std::min(int(a), near_), post = std::min(L - int(b), near_);
            const double k48 = fs / 48000;
            const int p = std::min(int(std::clamp(200 + 125.0 * 1000 * len / fs, 300.0, 700.0) * k48), std::max(pre, post) / 3);
            if (p < 16 || pre < p || post < p) { err = "not enough audio around the selection"; return false; }
            // autocorrelazione dei due lati, ognuno con la sua finestra
            std::vector<double> r(size_t(p) + 1, 0.0);
            for (int side = 0; side < 2; ++side) {
                const int s0 = side ? int(b) : int(a) - pre, sl = side ? post : pre;
                std::vector<double> v(static_cast<size_t>(sl));
                for (int i = 0; i < sl; ++i) v[size_t(i)] = x[size_t(s0 + i)] * (0.5 - 0.5 * std::cos(kPi * ((side ? sl - i : i) + 0.5) / sl));
                for (int k = 0; k <= p; ++k) { double s = 0; for (int i = k; i < sl; ++i) s += v[size_t(i)] * v[size_t(i - k)]; r[size_t(k)] += s; }
            }
            if (r[0] < 1e-14) { std::fill(x.begin() + long(a), x.begin() + long(b), 0.f); continue; }
            r[0] *= 1 + 1e-9;
            std::vector<double> c(size_t(p) + 1, 0.0), t;  // Levinson-Durbin
            c[0] = 1;
            double e = r[0];
            for (int m = 1; m <= p; ++m) {
                double k = 0;
                for (int i = 0; i < m; ++i) k += c[size_t(i)] * r[size_t(m - i)];
                k = -k / e;
                t = c;
                for (int i = 1; i <= m; ++i) c[size_t(i)] = t[size_t(i)] + k * t[size_t(m - i)];
                e *= 1 - k * k;
                if (e <= 0) break;
            }
            std::vector<double> q(size_t(p) + 1, 0.0);
            for (int l = 0; l <= p; ++l) for (int i = 0; i + l <= p; ++i) q[size_t(l)] += c[size_t(i)] * c[size_t(i + l)];
            // minimi quadrati sul buco: matrice di Toeplitz a banda, Cholesky
            const int W = std::min(p, len - 1);
            std::vector<double> R(size_t(len) * size_t(W + 1), 0.0), y(static_cast<size_t>(len));
            for (int i = 0; i < len; ++i) {
                double s = 0;
                for (int d = -p; d <= p; ++d) {
                    const int j = i + d;
                    if (j < 0 || j >= len) s -= q[size_t(std::abs(d))] * x[size_t(int(a) + j)];
                }
                y[size_t(i)] = s;
            }
            auto A = [&](int i, int j) -> double& { return R[size_t(i) * size_t(W + 1) + size_t(i - j)]; };  // i >= j
            for (int i = 0; i < len; ++i) {
                const int j0 = std::max(0, i - W);
                for (int j = j0; j <= i; ++j) {
                    double s = q[size_t(i - j)] + (i == j ? 1e-12 * q[0] : 0.0);
                    const double *ri = &R[size_t(i) * size_t(W + 1)], *rj = &R[size_t(j) * size_t(W + 1)];
                    for (int k = std::max(j0, j - W); k < j; ++k) s -= ri[i - k] * rj[j - k];
                    if (i == j) A(i, i) = std::sqrt(std::max(s, 1e-18 * q[0]));
                    else A(i, j) = s / A(j, j);
                }
            }
            for (int i = 0; i < len; ++i) { double s = y[size_t(i)]; for (int k = std::max(0, i - W); k < i; ++k) s -= A(i, k) * y[size_t(k)]; y[size_t(i)] = s / A(i, i); }
            for (int i = len - 1; i >= 0; --i) { double s = y[size_t(i)]; for (int k = i + 1; k <= std::min(len - 1, i + W); ++k) s -= A(k, i) * y[size_t(k)]; y[size_t(i)] = s / A(i, i); }
            for (int i = 0; i < len; ++i) x[a + size_t(i)] = float(y[size_t(i)]);
        }
        return true;
    };
}

// ---------------------------------------------------------------- LOUDNESS
double loudness(const Block& ch, double fs, size_t a, size_t b) {
    const size_t N = b - a, hop = size_t(fs * 0.1), win = hop * 4;
    if (ch.empty() || N < win) return -240;
    const Layout lay = layoutFor(int(ch.size()));
    std::vector<double> h(N / hop, 0.0);
    for (size_t c = 0; c < ch.size(); ++c) {
        const double w = c < lay.weight.size() ? lay.weight[c] : 1.0;
        if (w <= 0) continue;
        Biquad k1, k2;
        designKWeighting(fs, k1, k2);
        for (size_t i = 0; i < h.size() * hop; ++i) { const double y = k2.process(k1.process(ch[c][a + i])); h[i / hop] += w * y * y; }
    }
    std::vector<double> m;
    for (size_t i = 0; i + 4 <= h.size(); ++i) m.push_back((h[i] + h[i + 1] + h[i + 2] + h[i + 3]) / double(win));
    auto lk = [](double v) { return v > 1e-20 ? -0.691 + 10 * std::log10(v) : -200.0; };
    auto mean = [&](double gate) { double s = 0; int n = 0; for (double v : m) if (lk(v) > gate) { s += v; ++n; } return n ? s / n : 0.0; };
    const double r = mean(-70);
    return r > 0 ? lk(mean(std::max(-70.0, lk(r) - 10))) : -240;
}

// massimo fra i campioni e tre punti in mezzo (sinc con finestra di Hann, 24 campioni)
static void peaks4x(const std::vector<float>& x, size_t a, size_t b, std::vector<float>& pk) {
    static const std::vector<double> ph = [] {
        std::vector<double> t(72);
        for (int p = 1; p < 4; ++p) {
            double s = 0;
            for (int j = 0; j < 24; ++j) {
                const double d = j - 11 - p / 4.0;
                const double v = std::sin(kPi * d) / (kPi * d) * (0.5 + 0.5 * std::cos(kPi * d / 12.5));
                t[size_t((p - 1) * 24 + j)] = v; s += v;
            }
            for (int j = 0; j < 24; ++j) t[size_t((p - 1) * 24 + j)] /= s;
        }
        return t;
    }();
    const long long L = (long long)x.size();
    for (size_t i = a; i < b; ++i) {
        double m = std::fabs(x[i]);
        for (int p = 0; p < 3; ++p) {
            double s = 0;
            for (int j = 0; j < 24; ++j) { const long long q = (long long)i + j - 11; if (q >= 0 && q < L) s += ph[size_t(p * 24 + j)] * x[size_t(q)]; }
            m = std::max(m, std::fabs(s));
        }
        pk[i - a] = std::max(pk[i - a], float(m));
    }
}
double truePeakDb(const Block& ch, size_t a, size_t b) {
    std::vector<float> pk(b - a, 0.f);
    for (auto& c : ch) peaks4x(c, a, b, pk);
    return pk.empty() ? -240 : linToDb(*std::max_element(pk.begin(), pk.end()));
}
Processor loudnessTo(double target, double ceiling, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        const double l0 = loudness(x, fs, a, b);
        if (l0 < -70) { err = b - a < size_t(0.4 * fs) ? "select at least half a second" : "the selection is silent"; return false; }
        const size_t N = b - a;
        std::vector<float> pk(N, 0.f);
        for (auto& c : x) peaks4x(c, a, b, pk);
        const double top = dbToLin(ceiling - 0.05);
        const int h = std::max(1, int(0.004 * fs));  // limiter con 4 ms di anticipo e di rilascio lento
        double g = dbToLin(target - l0);
        Block y;
        std::vector<double> env(N), e2(N);
        for (int it = 0; it < 4; ++it) {
            bool lim = false;
            for (size_t i = 0; i < N; ++i) { env[i] = std::min(1.0, top / std::max(1e-9, pk[i] * g)); lim = lim || env[i] < 1; }
            if (lim) {
                // rilascio di 60 ms, poi minimo e doppia media dentro l'anticipo: il guadagno arriva prima del picco
                const double rel = std::exp(-1.0 / (0.06 * fs));
                double s = 1;
                for (size_t i = 0; i < N; ++i) { s = std::min(env[i], 1 - rel * (1 - s)); env[i] = s; }
                s = 1;
                const double at = std::exp(-1.0 / (0.002 * fs));
                for (size_t i = N; i-- > 0;) { s = std::min(env[i], 1 - at * (1 - s)); env[i] = s; }
                // finestra mobile del minimo (+-h), poi due medie di h+1 campioni
                std::vector<size_t> dq(N + 1);
                size_t hd = 0, tl = 0;
                for (size_t i = 0, r = 0; i < N; ++i) {
                    for (; r < std::min(N, i + size_t(h) + 1); ++r) { while (tl > hd && env[dq[tl - 1]] >= env[r]) --tl; dq[tl++] = r; }
                    while (dq[hd] + size_t(h) < i) ++hd;
                    e2[i] = env[dq[hd]];
                }
                for (int pass = 0; pass < 2; ++pass) {
                    const int lo = pass ? h - h / 2 : h / 2, hi = h - lo;  // insieme: centrata, +-h
                    double sum = 0; long long p0 = -(long long)lo;
                    auto at2 = [&](long long i) { return e2[size_t(std::clamp(i, 0LL, (long long)N - 1))]; };
                    for (long long i = p0; i <= hi; ++i) sum += at2(i);
                    for (size_t i = 0; i < N; ++i) {
                        env[i] = sum / (lo + hi + 1);
                        sum += at2((long long)i + hi + 1) - at2((long long)i - lo);
                    }
                    e2 = env;
                }
            } else std::fill(env.begin(), env.end(), 1.0);
            y.assign(x.size(), std::vector<float>(N));
            for (size_t c = 0; c < x.size(); ++c) for (size_t i = 0; i < N; ++i) y[c][i] = float(x[c][a + i] * g * env[i]);
            const double l1 = loudness(y, fs, 0, N);
            if (std::fabs(l1 - target) < 0.05 || !lim) break;
            if (target - l1 > 6) break;  // obiettivo irraggiungibile senza schiacciare: ci si ferma
            g *= dbToLin(target - l1);
        }
        for (size_t c = 0; c < x.size(); ++c) std::copy(y[c].begin(), y[c].end(), x[c].begin() + long(a));
        say(note, "%.1f > %.1f LUFS", l0, loudness(x, fs, a, b));
        return true;
    };
}

// ---------------------------------------------------------------- AZIMUTH
static void fractionalDelay(std::vector<float>& x, double d) {  // d campioni (positivo: piu' tardi), sinc di Kaiser
    if (std::fabs(d) < 1e-6) return;
    constexpr int T = 64;
    const double fl = std::floor(d), fr = d - fl;
    auto i0 = [](double v) { double s = 1, t = 1; for (int k = 1; k < 40; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); s += t; } return s; };
    std::vector<double> h(static_cast<size_t>(T));
    double sum = 0;
    for (int j = 0; j < T; ++j) {
        const double t = j - (T / 2 - 1) - fr, u = t / (T / 2.0);
        h[size_t(j)] = (std::fabs(t) < 1e-9 ? 1.0 : std::sin(kPi * t) / (kPi * t)) * (std::fabs(u) < 1 ? i0(9 * std::sqrt(1 - u * u)) / i0(9) : 0.0);
        sum += h[size_t(j)];
    }
    const std::vector<float> s(x);
    const long long L = (long long)x.size(), D = (long long)fl;
    for (long long i = 0; i < L; ++i) {
        double y = 0;
        for (int j = 0; j < T; ++j) { const long long q = i - D - (j - (T / 2 - 1)); if (q >= 0 && q < L) y += h[size_t(j)] * s[size_t(q)]; }
        x[size_t(i)] = float(y / sum);
    }
}
Processor azimuth(bool automatic, double delayMs, double levelDb, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        if (x.size() != 2) { err = "this module needs a stereo file"; return false; }
        double d = delayMs * fs / 1000, lev = levelDb;
        if (automatic) {
            // ritardo: fase dello spettro incrociato (200 Hz - 10 kHz), massimo a frazioni di campione entro +-2 ms
            const int n = fftSizeFor(fs) * 2, B = n / 2 + 1;
            const std::vector<double> w = rootHann(n);
            RealFft fft(n);
            std::vector<double> buf(static_cast<size_t>(n));
            std::vector<cplx> X(static_cast<size_t>(B)), Y(static_cast<size_t>(B)), C(static_cast<size_t>(B), cplx(0, 0));
            std::vector<double> pl(size_t(B), 0.0), pr(size_t(B), 0.0);
            const size_t step = std::max(size_t(n / 2), (b - a) / 2000);
            for (size_t p = a; p + size_t(n) <= std::max(b, a + size_t(n)) && p < b; p += step) {
                fotogramma(x[0], (long long)p, w, buf); fft.forward(buf.data(), X.data());
                fotogramma(x[1], (long long)p, w, buf); fft.forward(buf.data(), Y.data());
                for (int k = 0; k < B; ++k) { C[size_t(k)] += X[size_t(k)] * std::conj(Y[size_t(k)]); pl[size_t(k)] += std::norm(X[size_t(k)]); pr[size_t(k)] += std::norm(Y[size_t(k)]); }
            }
            const int k0 = std::max(1, int(200 * n / fs)), k1 = std::min(B - 1, int(std::min(10000.0, 0.45 * fs) * n / fs));
            double sl = 0, sr = 0;
            for (int k = k0; k <= k1; ++k) { sl += pl[size_t(k)]; sr += pr[size_t(k)]; }
            if (sl < 1e-12 || sr < 1e-12) { err = "one side is silent"; return false; }
            std::vector<cplx> Q(C);
            double coh = 0;
            for (int k = k0; k <= k1; ++k) {  // peso: quanto i due lati si somigliano in quel bin
                const double c = std::abs(C[size_t(k)]) / std::sqrt(pl[size_t(k)] * pr[size_t(k)] + 1e-60);
                Q[size_t(k)] = C[size_t(k)] / (std::abs(C[size_t(k)]) + 1e-60) * c * c;
                coh += c / (k1 - k0 + 1);
            }
            if (coh < 0.25) { err = "left and right are too different to line up"; return false; }
            auto corr = [&](double t) { double s = 0; for (int k = k0; k <= k1; ++k) s += std::real(Q[size_t(k)] * std::polar(1.0, -2 * kPi * k * t / n)); return s; };
            const double R = 0.002 * fs;
            double best = -1e300;
            d = 0;
            for (double t = -R; t <= R; t += 0.25) { const double v = corr(t); if (v > best) { best = v; d = t; } }
            for (double st = 0.1; st > 0.002; st *= 0.5) for (double t : {d - st, d + st}) { const double v = corr(t); if (v > best) { best = v; d = t; } }
            lev = 10 * std::log10(sr / sl);
        }
        // meta' per parte: il centro resta dov'era
        fractionalDelay(x[0], 0.5 * d);
        fractionalDelay(x[1], -0.5 * d);
        const double g = dbToLin(0.5 * lev);
        for (float& v : x[0]) v = float(v * g);
        for (float& v : x[1]) v = float(v / g);
        say(note, "R %+.3f ms, %+.1f dB", d * 1000 / fs, lev);
        return true;
    };
}

// ---------------------------------------------------------------- PHASE
Processor phaseRotate(bool automatic, double degrees, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string&) {
        const int n = fftSizeFor(fs) * 2;
        Block h = x;  // trasformata di Hilbert: -90 gradi su ogni frequenza
        for (auto& c : h) stftEach(c, n, [](cplx* X, int B) { X[0] = 0; X[B - 1] = 0; for (int k = 1; k < B - 1; ++k) X[k] *= cplx(0, -1); });
        // l'inizio e la fine del file sono gradini: li' la trasformata ha picchi che nella musica non ci sono
        const size_t L = x.empty() ? 0 : x[0].size(), mg = L > size_t(8 * n) ? size_t(n / 2) : 0;
        const size_t pa = std::max(a, mg), pb = std::max(pa + 1, std::min(b, L - mg));
        double deg = degrees;
        auto peak = [&](double dg) {
            const double c = std::cos(dg * kPi / 180), s = std::sin(dg * kPi / 180);
            double p = 0;
            for (size_t q = 0; q < x.size(); ++q) for (size_t i = pa; i < pb; ++i) p = std::max(p, std::fabs(c * x[q][i] - s * h[q][i]));
            return p;
        };
        const double p0 = peak(0);
        if (automatic) {
            double best = p0;
            deg = 0;
            for (int t = -90; t <= 90; t += 6) { const double p = peak(t); if (p < best * 0.999) { best = p; deg = t; } }
            for (int t = int(deg) - 5; t <= int(deg) + 5; ++t) { const double p = peak(t); if (p < best * 0.999) { best = p; deg = t; } }
        }
        const double c = std::cos(deg * kPi / 180), s = std::sin(deg * kPi / 180), p1 = peak(deg);
        for (size_t q = 0; q < x.size(); ++q) for (size_t i = 0; i < x[q].size(); ++i) x[q][i] = float(c * x[q][i] - s * h[q][i]);
        say(note, "%.0f deg, peak %+.1f dB", deg, linToDb(p1) - linToDb(p0));
        return true;
    };
}

}  // namespace edit
}  // namespace restauro
