// FCP RESTAURO - EDITOR, terza serie di moduli in differita (vedi Edit.h): DE-RUSTLE, DE-BLEED, CENTER EXTRACT,
// DECONSTRUCT, WOW & FLUTTER, SPECTRAL RECOVERY, TIME & PITCH.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <atomic>
#include <thread>

#include "EditStft.h"

namespace restauro {
namespace edit {

namespace {

// pendenza (dB per ottava) sopra il taglio, da quella misurata sotto (vedi tests: provata su voci vere tagliate)
double recoverySlope(double below, double /*cut*/) { return clampd(-8 + 0.4 * below, -24, 4); }

double smoothstep(double a, double b, double x) { const double u = clampd((x - a) / (b - a), 0, 1); return u * u * (3 - 2 * u); }

}  // namespace


// ---------------------------------------------------------------- DE-RUSTLE
// La voce esce dalla rete e non si tocca. In quello che resta, il fruscio dei vestiti e' a folate: si misura il fondo
// fermo (stanza, musica tenuta) e si abbassa solo quello che lo supera.
Processor deRustle(const std::string& exe, double sens, double reductionDb, double topHz, std::shared_ptr<VoiceCache> cache,
                   Progress progress, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        Block voice;
        if (!separateBlock(exe, x, fs, cache, progress, voice, err)) return false;
        const double gmin = dbToLin(-reductionDb), over = dbToLin(2 * (14 - 12 * sens));  // quanto sopra il fondo (potenza)
        const int n = fftSizeFor(fs) / 2, H = n / 4;
        double before = 0, after = 0;
        for (size_t c = 0; c < x.size(); ++c) {
            std::vector<float> rest(x[c].size());
            for (size_t i = 0; i < rest.size(); ++i) rest[i] = x[c][i] - voice[c][i];
            Block one{rest};
            inPieces(one, fs, 40, 2, [&](Block& p, size_t) {
                Stft S(n, H);
                S.analyse(p[0]);
                // bande di un terzo d'ottava circa: una folata e' larga, i bin da soli tremano
                std::vector<int> edge{1};
                while (edge.back() < S.B - 1) edge.push_back(std::min(S.B - 1, std::max(edge.back() + 2, int(edge.back() * 1.26))));
                const int nb = int(edge.size()) - 1;
                std::vector<float> E(S.F * size_t(nb)), G(S.F * size_t(nb), 1.f);
                for (size_t f = 0; f < S.F; ++f)
                    for (int q = 0; q < nb; ++q) {
                        double e = 0;
                        for (int k = edge[size_t(q)]; k < edge[size_t(q) + 1]; ++k) e += std::norm(S.row(f)[k]);
                        E[f * size_t(nb) + size_t(q)] = float(e / (edge[size_t(q) + 1] - edge[size_t(q)]) + 1e-12);
                    }
                const int R = std::max(4, int(1.5 * fs / H));
                parallelFor(nb, [&](int q) {
                    std::vector<float> win, env(S.F);
                    const int step = std::max(1, R / 12);
                    for (size_t f = 0; f < S.F; ++f) {  // media di 3 fotogrammi
                        double s = 0; int m = 0;
                        for (long long j = (long long)f - 1; j <= (long long)f + 1; ++j) if (j >= 0 && j < (long long)S.F) { s += E[size_t(j) * size_t(nb) + size_t(q)]; ++m; }
                        env[f] = float(s / m);
                    }
                    std::vector<float> base(S.F / size_t(step) + 2);
                    for (size_t i = 0; i < base.size(); ++i) {  // fondo fermo: il 30 % piu' basso in +-1,5 s
                        const long long mid = (long long)(i * size_t(step));
                        win.clear();
                        for (long long j = std::max(0LL, mid - R); j < std::min((long long)S.F, mid + R); j += 2) win.push_back(env[size_t(j)]);
                        if (win.empty()) { base[i] = i ? base[i - 1] : 1e-12f; continue; }
                        auto nth = win.begin() + long(win.size() * 3 / 10);
                        std::nth_element(win.begin(), nth, win.end());
                        base[i] = *nth;
                    }
                    const double fc = 0.5 * (edge[size_t(q)] + edge[size_t(q) + 1]) * fs / n;
                    const double t = fc <= topHz ? 1.0 : std::max(0.0, 1 - 2 * std::log2(fc / topHz));
                    for (size_t f = 0; f < S.F; ++f) {
                        const double u = double(f) / step, fl = base[size_t(u)] * (1 - (u - std::floor(u))) + base[size_t(u) + 1] * (u - std::floor(u));
                        const double g = std::sqrt(std::min(1.0, fl * over / env[f]));
                        G[f * size_t(nb) + size_t(q)] = float(std::pow(std::max(gmin, g), t));
                    }
                });
                for (size_t f = 0; f < S.F; ++f) {
                    const float* g = &G[f * size_t(nb)];
                    for (int k = 0; k < S.B; ++k) {  // guadagno interpolato fra i centri delle bande
                        int q = int(std::upper_bound(edge.begin(), edge.end(), k) - edge.begin()) - 1;
                        q = std::clamp(q, 0, nb - 1);
                        const double mid = 0.5 * (edge[size_t(q)] + edge[size_t(q) + 1]), w = (k - mid) / (edge[size_t(q) + 1] - edge[size_t(q)]);
                        const int q2 = std::clamp(q + (w >= 0 ? 1 : -1), 0, nb - 1);
                        S.row(f)[k] *= float(g[q] * (1 - std::fabs(w)) + g[q2] * std::fabs(w));
                    }
                }
                S.synth(p[0]);
                return true;
            });
            for (size_t i = 0; i < rest.size(); ++i) {
                if (i >= a && i < b) { before += double(rest[i]) * rest[i]; after += double(one[0][i]) * one[0][i]; }
                x[c][i] = voice[c][i] + one[0][i];
            }
        }
        if (before > 0) say(note, "%.1f dB off the rustle", powToDb(after / before));
        return true;
    };
}

// ---------------------------------------------------------------- DE-BLEED
// X = voce + somma di H[l] R[t-l]: le H (una per bin, pochi fotogrammi di coda) si trovano coi minimi quadrati pesati
// con l'inverso del residuo, cosi' contano i momenti in cui la traccia da pulire tace. Tolta la parte prevista, quello che
// avanza nei momenti di solo rientro misura quanto la previsione sbaglia e guida una maschera.
static double findLag(const std::vector<float>& x, const std::vector<float>& r, double fs, double maxLag) {
    int n = 1;
    while (n < int(4 * maxLag * fs)) n *= 2;
    n = std::max(n, 16384);
    Fft fft(n);
    std::vector<cplx> X(static_cast<size_t>(n)), R(X), C(static_cast<size_t>(n), cplx(0, 0));
    const size_t L = std::min(x.size(), r.size());
    const size_t step = std::max(size_t(n / 2), L / 60);
    const int lo = std::max(1, int(80.0 * n / fs)), hi = std::min(n / 2 - 1, int(8000.0 * n / fs));
    for (size_t s = 0; s < L; s += step) {
        for (int j = 0; j < n; ++j) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * j / n);
            X[size_t(j)] = s + size_t(j) < L ? x[s + size_t(j)] * w : 0.0;
            R[size_t(j)] = s + size_t(j) < L ? r[s + size_t(j)] * w : 0.0;
        }
        fft.transform(X.data()); fft.transform(R.data());
        for (int k = lo; k <= hi; ++k) { const cplx c = X[size_t(k)] * std::conj(R[size_t(k)]); C[size_t(k)] += c / std::sqrt(std::abs(c) + 1e-30); }
    }
    for (int k = lo; k <= hi; ++k) C[size_t(k)] /= std::sqrt(std::abs(C[size_t(k)]) + 1e-30);
    fft.inverse(C.data());
    const int M = int(maxLag * fs);
    double best = -1, sum = 0;
    int at = 0;
    for (int d = -M; d <= M; ++d) {
        const double v = std::abs(C[size_t(d < 0 ? d + n : d)]);
        sum += v;
        if (v > best) { best = v; at = d; }
    }
    return best > 10 * sum / (2 * M + 1) ? at : 0;  // niente picco netto: si lascia com'e'
}

Block referenceAt(const Reference& ref, double fs, double blockStart, size_t L, double lag) {
    Block r(std::min<size_t>(2, ref.audio.size()), std::vector<float>(L));
    const double q = ref.fs / fs, p0 = (blockStart + ref.start) * ref.fs - lag * q;
    const SincReader rd(1 / q);
    const bool whole = std::fabs(q - 1) < 1e-9 && std::fabs(p0 - std::round(p0)) < 1e-6;
    for (size_t c = 0; c < r.size(); ++c)
        for (size_t i = 0; i < L; ++i) {
            const double p = p0 + double(i) * q;
            if (whole) { const long long j = std::llround(p); r[c][i] = j >= 0 && j < (long long)ref.audio[c].size() ? ref.audio[c][size_t(j)] : 0.f; }
            else r[c][i] = float(rd.at(ref.audio[c], p));
        }
    return r;
}
Processor deBleed(std::shared_ptr<const Reference> ref, double amount, double reductionDb, double blockStart, Progress progress, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        if (!ref || ref->audio.empty() || ref->audio[0].empty()) { err = "choose the other track first"; return false; }
        const size_t L = x[0].size();
        // riferimento allo stesso tempo e alla stessa frequenza del blocco, al massimo due canali
        auto fetch = [&](double lag) { return referenceAt(*ref, fs, blockStart, L, lag); };
        auto mono = [](const Block& v) { std::vector<float> m(v[0]); for (size_t c = 1; c < v.size(); ++c) for (size_t i = 0; i < m.size(); ++i) m[i] += v[c][i]; return m; };
        Block R = fetch(0);
        double er = 0;
        for (auto& c : R) for (float v : c) er += double(v) * v;
        if (er < 1e-9) { err = "the other track is silent here"; return false; }
        if (R.size() == 2) {  // due canali uguali contano come uno
            double d = 0;
            for (size_t i = 0; i < L; ++i) { const double v = double(R[0][i]) - R[1][i]; d += v * v; }
            if (d < 1e-7 * er) R.resize(1);
        }
        const size_t nr = R.size();
        // le prese coprono gia' da -20 a +60 ms: si sposta solo se le due tracce sono davvero sfasate (un ritardo piccolo
        // puo' essere la voce che a sua volta entra nell'altro microfono)
        double lag = findLag(mono(x), mono(R), fs, 0.5);
        if (std::fabs(lag) < 0.020 * fs) lag = 0;
        if (lag != 0) { R = fetch(lag); R.resize(nr); }

        const int n = fftSizeFor(fs) * 2, H = n / 4, T = 5;  // prese: da un fotogramma prima a tre dopo
        const int D = int(nr) * T;
        const double gmin = dbToLin(-reductionDb);
        double before = 0, after = 0;
        const double total = double(x.size()) * std::ceil(double(L) / (30 * fs));
        std::atomic<int> done{0};
        bool stopped = false;
        const Block orig = x;
        for (size_t c = 0; c < x.size() && !stopped; ++c) {
            Block one{x[c]};
            inPieces(one, fs, 30, 2, [&](Block& p, size_t at) {
                Stft S(n, H), Y(n, H);
                S.analyse(p[0]);
                std::vector<Stft> Q;
                for (size_t r = 0; r < nr; ++r) {
                    Q.emplace_back(n, H);
                    Q.back().analyse(std::vector<float>(R[r].begin() + long(at), R[r].begin() + long(at + p[0].size())));
                }
                const size_t F = S.F;
                parallelFor(S.B, [&](int k) {
                    std::vector<cplx> A(size_t(D * D)), g(static_cast<size_t>(D)), h(static_cast<size_t>(D), cplx(0, 0)), u(static_cast<size_t>(D));
                    auto tap = [&](size_t f, int d) -> cplx {
                        const long long j = (long long)f + 1 - d % T;
                        return j >= 0 && j < (long long)F ? cplx(Q[size_t(d / T)].row(size_t(j))[k]) : cplx(0, 0);
                    };
                    double ex = 0, eq = 0;
                    for (size_t f = 0; f < F; ++f) { ex += std::norm(S.row(f)[k]); eq += std::norm(tap(f, 1)); }
                    if (eq < 1e-12 * double(F) || ex <= 0) return;
                    std::vector<cplx> pred(F, cplx(0, 0));
                    for (int it = 0; it < 5; ++it) {
                        std::fill(A.begin(), A.end(), cplx(0, 0));
                        std::fill(g.begin(), g.end(), cplx(0, 0));
                        for (size_t f = 0; f < F; ++f) {
                            const cplx X = cplx(S.row(f)[k]);
                            const double w = 1 / (std::norm(X - pred[f]) + 1e-4 * ex / double(F));
                            for (int d = 0; d < D; ++d) u[size_t(d)] = tap(f, d);
                            for (int i = 0; i < D; ++i) {
                                const cplx ui = std::conj(u[size_t(i)]) * w;
                                g[size_t(i)] += ui * X;
                                for (int j = 0; j <= i; ++j) A[size_t(i * D + j)] += ui * u[size_t(j)];
                            }
                        }
                        double tr = 0;
                        for (int i = 0; i < D; ++i) tr += A[size_t(i * D + i)].real();
                        for (int i = 0; i < D; ++i) A[size_t(i * D + i)] += 1e-4 * tr / D + 1e-30;
                        // Cholesky complessa
                        bool bad = false;
                        for (int i = 0; i < D && !bad; ++i)
                            for (int j = 0; j <= i; ++j) {
                                cplx s = A[size_t(i * D + j)];
                                for (int m = 0; m < j; ++m) s -= A[size_t(i * D + m)] * std::conj(A[size_t(j * D + m)]);
                                if (i == j) { if (s.real() <= 0) { bad = true; break; } A[size_t(i * D + i)] = std::sqrt(s.real()); }
                                else A[size_t(i * D + j)] = s / A[size_t(j * D + j)].real();
                            }
                        if (bad) return;
                        for (int i = 0; i < D; ++i) { cplx s = g[size_t(i)]; for (int m = 0; m < i; ++m) s -= A[size_t(i * D + m)] * h[size_t(m)]; h[size_t(i)] = s / A[size_t(i * D + i)].real(); }
                        for (int i = D - 1; i >= 0; --i) { cplx s = h[size_t(i)]; for (int m = i + 1; m < D; ++m) s -= std::conj(A[size_t(m * D + i)]) * h[size_t(m)]; h[size_t(i)] = s / A[size_t(i * D + i)].real(); }
                        for (size_t f = 0; f < F; ++f) { cplx s(0, 0); for (int d = 0; d < D; ++d) s += h[size_t(d)] * tap(f, d); pred[f] = s; }
                    }
                    // errore della previsione, dai fotogrammi dove il residuo e' piu' piccolo rispetto al rientro previsto
                    std::vector<double> q;
                    double pm = 0;
                    for (auto& v : pred) pm += std::norm(v);
                    pm /= double(F);
                    for (size_t f = 0; f < F; ++f) if (std::norm(pred[f]) > 0.3 * pm) q.push_back(std::norm(cplx(S.row(f)[k]) - pred[f]) / std::norm(pred[f]));
                    double rho = 0;
                    if (q.size() > 8) { std::nth_element(q.begin(), q.begin() + long(q.size() * 35 / 100), q.end()); rho = std::min(1.0, q[q.size() * 35 / 100] * 1.2); }
                    double ps = 0;
                    for (size_t f = 0; f < F; ++f) {
                        const cplx X = cplx(S.row(f)[k]), E = X - pred[f] * amount;
                        ps = std::max(std::norm(pred[f]), ps * 0.6);  // la coda della stanza dura oltre le prese
                        const double e2 = std::norm(X - pred[f]) + 1e-30, g2 = std::max(0.0, 1 - rho * ps / e2);
                        S.row(f)[k] = std::complex<float>(E * std::pow(std::max(gmin, std::sqrt(g2)), amount));
                    }
                });
                // la maschera sui bin vicini e' gia' coerente: il rientro previsto e' continuo
                S.synth(p[0]);
                if (progress && !progress(std::min(1.0, ++done / total))) { stopped = true; return false; }
                return true;
            });
            if (!stopped) x[c].swap(one[0]);
        }
        if (stopped) { err = "cancelled"; return false; }
        for (size_t c = 0; c < x.size(); ++c) for (size_t i = a; i < b; ++i) { before += double(orig[c][i]) * orig[c][i]; after += double(x[c][i]) * x[c][i]; }
        say(note, lag != 0 ? "%.1f dB, other track %+.1f ms" : "%.1f dB", powToDb(after / std::max(1e-30, before)), lag * 1000 / fs);
        return true;
    };
}

// ---------------------------------------------------------------- CENTER EXTRACT
Processor centerExtract(double centerDb, double sidesDb, double focus) {
    return [=](Block& x, double fs, size_t, size_t, std::string& err) {
        if (x.size() != 2) { err = "this module needs a stereo file"; return false; }
        const double gc = levelOf(centerDb), gs = levelOf(sidesDb), pw = std::pow(2.0, 4 * focus - 1);  // 0,5 .. 8
        inPieces(x, fs, 40, 1, [&](Block& p, size_t) {
            Stft A(fftSizeFor(fs) * 2, fftSizeFor(fs) / 2), Z(A.n, A.H);
            A.analyse(p[0]); Z.analyse(p[1]);
            std::vector<double> lr(size_t(A.B), 0.0), ll(lr), rr(lr), m(lr);
            for (size_t f = 0; f < A.F; ++f) {
                auto *l = A.row(f), *r = Z.row(f);
                for (int k = 0; k < A.B; ++k) {  // somiglianza fra i lati, con un po' di memoria
                    lr[size_t(k)] = 0.5 * lr[size_t(k)] + 0.5 * std::real(cplx(l[k]) * std::conj(cplx(r[k])));
                    ll[size_t(k)] = 0.5 * ll[size_t(k)] + 0.5 * std::norm(l[k]);
                    rr[size_t(k)] = 0.5 * rr[size_t(k)] + 0.5 * std::norm(r[k]);
                    m[size_t(k)] = std::max(0.0, 2 * lr[size_t(k)] / (ll[size_t(k)] + rr[size_t(k)] + 1e-30));
                }
                for (int k = 0; k < A.B; ++k) {
                    const double v = (m[size_t(std::max(0, k - 1))] + 2 * m[size_t(k)] + m[size_t(std::min(A.B - 1, k + 1))]) / 4;
                    const cplx C = 0.5 * (cplx(l[k]) + cplx(r[k])) * std::pow(v, pw);
                    l[k] = std::complex<float>(gs * (cplx(l[k]) - C) + gc * C);
                    r[k] = std::complex<float>(gs * (cplx(r[k]) - C) + gc * C);
                }
            }
            A.synth(p[0]); Z.synth(p[1]);
            return true;
        });
        return true;
    };
}

// ---------------------------------------------------------------- DECONSTRUCT
// Mediane del modulo: nel tempo restano le note, in frequenza restano i colpi; dove nessuna delle due vince e' rumore.
Processor deconstruct(double tonalDb, double noiseDb, double hitsDb) {
    return [=](Block& x, double fs, size_t, size_t, std::string&) {
        const double gt = levelOf(tonalDb), gn = levelOf(noiseDb), gh = levelOf(hitsDb);
        if (gt == gn && gn == gh) { for (auto& c : x) for (float& v : c) v = float(v * gt); return true; }
        const int n = fftSizeFor(fs), H = n / 4, RT = std::max(3, int(0.095 * fs / H)), RF = std::max(3, int(std::lround(230.0 * n / fs)));
        inPieces(x, fs, 30, 1, [&](Block& p, size_t) {
            std::vector<Stft> S;
            for (auto& c : p) { S.emplace_back(n, H); S.back().analyse(c); }
            const size_t F = S[0].F;
            const int B = S[0].B;
            std::vector<float> M(F * size_t(B));  // modulo di tutti i canali insieme: stessa maschera, immagine ferma
            for (size_t i = 0; i < M.size(); ++i) { double e = 0; for (auto& s : S) e += std::norm(s.X[i]); M[i] = float(std::sqrt(e)); }
            parallelFor(int(F), [&](int fi) {
                const long long f = fi;
                std::vector<float> w;
                auto med = [&] { auto m = w.begin() + long(w.size() / 2); std::nth_element(w.begin(), m, w.end()); return double(*m); };
                for (int k = 0; k < B; ++k) {
                    w.clear();
                    for (long long j = std::max(0LL, f - RT); j <= std::min((long long)F - 1, f + RT); ++j) w.push_back(M[size_t(j) * size_t(B) + size_t(k)]);
                    const double t = med();
                    w.clear();
                    for (int j = std::max(0, k - RF); j <= std::min(B - 1, k + RF); ++j) w.push_back(M[size_t(f) * size_t(B) + size_t(j)]);
                    const double h = med(), r = t * t / (t * t + h * h + 1e-30);
                    const double mt = smoothstep(0.62, 0.85, r), mh = smoothstep(0.62, 0.85, 1 - r);
                    const float g = float(gt * mt + gh * mh + gn * (1 - mt - mh));
                    for (auto& s : S) s.row(size_t(f))[k] *= g;
                }
            });
            for (size_t c = 0; c < p.size(); ++c) S[c].synth(p[c]);
            return true;
        });
        return true;
    };
}

// ---------------------------------------------------------------- WOW & FLUTTER
// Ogni nota tenuta e' una riga di frequenza costante; se il nastro ondeggia, ondeggiano tutte insieme. Si seguono i
// picchi (frequenza riassegnata, precisa a millesimi di bin), si cerca la curva comune che li raddrizza tutti e si rilegge
// l'audio a velocita' inversa, con la stessa durata.
static std::vector<double> smoothCurve(std::vector<double> v, double hz, double fr) {  // due medie mobili
    const long long h = std::max(1LL, std::llround(fr / hz * 0.3));
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<double> y(v.size());
        for (long long i = 0; i < (long long)v.size(); ++i) {
            const long long q = std::min({h, i, (long long)v.size() - 1 - i});  // ai bordi finestra simmetrica piu' corta
            double s = 0;
            for (long long j = i - q; j <= i + q; ++j) s += v[size_t(j)];
            y[size_t(i)] = s / double(2 * q + 1);
        }
        v.swap(y);
    }
    return v;
}
static int wowHop(double fs) { return std::max(1, int(0.010 * fs)); }
static bool speedCurve(const std::vector<float>& m, double fs, int mode, double p0, const Progress& progress,
                       std::vector<double>& c, std::string& err) {
        const size_t L = m.size();
        const int n = fftSizeFor(fs) * 2, B = n / 2 + 1, H = wowHop(fs);
        const double fr = fs / H;
        std::vector<double> w(static_cast<size_t>(n)), dw(static_cast<size_t>(n)), b1(static_cast<size_t>(n)), b2(b1);
        for (int i = 0; i < n; ++i) {
            w[size_t(i)] = 0.5 - 0.5 * std::cos(2 * kPi * i / n);
            dw[size_t(i)] = kPi / n * std::sin(2 * kPi * i / n);
        }
        RealFft fft(n);
        std::vector<cplx> X(static_cast<size_t>(B)), D(static_cast<size_t>(B));
        std::vector<double> P(static_cast<size_t>(B));
        const size_t F = L / size_t(H);
        struct Track { size_t f0; std::vector<float> lf; double amp = 0, off = 0; int gap = 0; };
        std::vector<Track> tracks;
        std::vector<size_t> alive;
        for (size_t f = 0; f < F; ++f) {
            const long long st = (long long)(f * size_t(H)) - n / 2;
            for (int j = 0; j < n; ++j) {
                const long long i = st + j;
                const double v = i >= 0 && i < (long long)L ? m[size_t(i)] : 0.0;
                b1[size_t(j)] = v * w[size_t(j)]; b2[size_t(j)] = v * dw[size_t(j)];
            }
            fft.forward(b1.data(), X.data()); fft.forward(b2.data(), D.data());
            double top = 0;
            for (int k = 0; k < B; ++k) { P[size_t(k)] = std::norm(X[size_t(k)]); top = std::max(top, P[size_t(k)]); }
            std::vector<std::pair<double, double>> pk;  // log-frequenza, ampiezza
            const int k0 = std::max(4, int(90.0 * n / fs)), k1 = std::min(B - 5, int(6000.0 * n / fs));
            for (int k = k0; k <= k1; ++k) {
                const double v = P[size_t(k)];
                if (v < top * 1e-6 || v < 1e-9 || v <= P[size_t(k - 1)] || v < P[size_t(k + 1)]) continue;
                // una riga vera: cade di almeno 12 dB a tre bin di distanza
                if (v < 16 * P[size_t(k - 3)] || v < 16 * P[size_t(k + 3)]) continue;
                const double fq = k - std::imag(D[size_t(k)] / X[size_t(k)]) * n / (2 * kPi);
                if (std::fabs(fq - k) > 1) continue;
                pk.emplace_back(std::log(fq), std::sqrt(v));
            }
            std::vector<size_t> next;
            std::vector<char> used(pk.size(), 0);
            for (size_t t : alive) {
                const double last = tracks[t].lf.back();
                int bi = -1;
                double bd = 0.009;
                for (size_t i = 0; i < pk.size(); ++i) if (!used[i] && std::fabs(pk[i].first - last) < bd) { bd = std::fabs(pk[i].first - last); bi = int(i); }
                if (bi < 0) {  // coperta per un attimo da un colpo: si tiene ferma, poi si riprende
                    if (tracks[t].gap < 4) { ++tracks[t].gap; tracks[t].lf.push_back(float(last)); next.push_back(t); }
                    continue;
                }
                tracks[t].gap = 0;
                used[size_t(bi)] = 1;
                tracks[t].lf.push_back(float(pk[size_t(bi)].first));
                tracks[t].amp += pk[size_t(bi)].second;
                next.push_back(t);
            }
            for (size_t i = 0; i < pk.size(); ++i) if (!used[i]) { tracks.push_back({f, {float(pk[i].first)}, pk[i].second, 0, 0}); next.push_back(tracks.size() - 1); }
            alive.swap(next);
            if (progress && f % 200 == 0 && !progress(p0 + 0.45 * double(f) / double(F))) { err = "cancelled"; return false; }
        }
        const size_t minLen = size_t(0.25 * fr);
        tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [&](const Track& t) { return t.lf.size() < minLen; }), tracks.end());
        const size_t trim = size_t(std::ceil(0.35 * n / H));  // ai capi di una nota la finestra prende anche quella accanto
        for (auto& t : tracks) { t.lf.erase(t.lf.begin(), t.lf.begin() + long(trim)); t.lf.resize(t.lf.size() - trim); t.f0 += trim; }
        std::vector<double> jump, cov(F, 0.0);
        for (auto& t : tracks) {  // pesa di piu' chi e' forte e si muove liscio (una riga falsa trema)
            jump.clear();
            for (size_t i = 2; i < t.lf.size(); ++i) jump.push_back(std::fabs(double(t.lf[i]) - 2.0 * t.lf[i - 1] + t.lf[i - 2]));
            std::nth_element(jump.begin(), jump.begin() + long(jump.size() / 2), jump.end());
            const double q = jump[jump.size() / 2] / 0.0004;
            t.amp = std::pow(t.amp / double(t.lf.size()), 0.3) / (1 + q * q);
            for (size_t i = 0; i < t.lf.size(); ++i) cov[t.f0 + i] += 1;
        }
        size_t good = 0;
        for (double v : cov) good += v >= 2;
        if (good < F / 4) { err = "not enough steady notes to follow: Tape Drift needs music with held notes"; return false; }
        const double lo = mode == kWowFast ? 4.0 : 0.3;  // Hz: piu' lento di cosi' e' musica (o un giradischi storto: resta)
        auto highpass = [&](std::vector<double>& v, double hz) {
            const std::vector<double> s = smoothCurve(v, hz, fr);
            for (size_t i = 0; i < v.size(); ++i) v[i] -= s[i];
        };
        // curva comune a un gruppo di note: partenza dalla mediana pesata dei passi, poi curva e note si aggiustano a vicenda
        auto common = [&](int part) {  // -1 tutte, 0 e 1 le due meta'
            std::vector<Track*> use;
            for (size_t i = 0; i < tracks.size(); ++i) if (part < 0 || int(i % 2) == part) use.push_back(&tracks[i]);
            std::vector<double> v(F, 0.0), num(F), den(F), q;
            std::vector<std::vector<std::pair<double, double>>> st(F);
            for (auto* t : use) for (size_t i = 1; i < t->lf.size(); ++i) st[t->f0 + i].emplace_back(t->lf[i] - t->lf[i - 1], t->amp);
            for (size_t f = 1; f < F; ++f) {
                double d = 0;
                if (st[f].size() >= 2) {
                    std::sort(st[f].begin(), st[f].end());
                    double tot = 0, s = 0;
                    for (auto& e : st[f]) tot += e.second;
                    for (auto& e : st[f]) { s += e.second; if (s >= tot / 2) { d = e.first; break; } }
                }
                v[f] = v[f - 1] + d;
            }
            highpass(v, 0.3);
            double sig = 0.004;
            for (int it = 0; it < 120; ++it) {
                for (auto* t : use) {  // nota: mediana di quello che resta tolta la curva
                    q.resize(t->lf.size());
                    for (size_t i = 0; i < q.size(); ++i) q[i] = t->lf[i] - v[t->f0 + i];
                    std::nth_element(q.begin(), q.begin() + long(q.size() / 2), q.end());
                    t->off = q[q.size() / 2];
                }
                std::fill(num.begin(), num.end(), 0.0);
                std::fill(den.begin(), den.end(), 0.02);
                for (auto* t : use)
                    for (size_t i = 0; i < t->lf.size(); ++i) {
                        const double r = t->lf[i] - t->off - v[t->f0 + i], wt = t->amp / (1 + (r / sig) * (r / sig));
                        num[t->f0 + i] += wt * r; den[t->f0 + i] += wt;
                    }
                for (size_t f = 0; f < F; ++f) v[f] += num[f] / den[f];
                if (it % 10 == 9) highpass(v, 0.15);
                sig = std::max(0.0010, sig * 0.99);
            }
            highpass(v, lo);
            return v;
        };
        c = common(-1);
        // prova del nove: le due meta' delle note devono raccontare la stessa oscillazione. Quello che non hanno in comune
        // (vibrato, una riga seguita male) non e' il nastro, e non si corregge.
        const std::vector<double> h0 = common(0), h1 = common(1);
        const std::vector<double> s0 = smoothCurve(h0, 4.0, fr), s1 = smoothCurve(h1, 4.0, fr), sc = smoothCurve(c, 4.0, fr);
        double cs = 0, vs = 0, cf = 0, vf = 0;
        for (size_t f = 0; f < F; ++f) {
            const double a0 = h0[f] - s0[f], a1 = h1[f] - s1[f];
            cs += s0[f] * s1[f]; vs += 0.5 * (s0[f] * s0[f] + s1[f] * s1[f]);
            cf += a0 * a1; vf += 0.5 * (a0 * a0 + a1 * a1);
        }
        auto trust = [](double both, double each, double least) { const double r = each > 0 ? both / each : 0; return r < least ? 0.0 : clampd(2 * r / (1 + r), 0, 1); };
        const double ts = trust(cs, vs, 0.65), tf = mode == kWowSlow ? 0.0 : trust(cf, vf, 0.4);
        for (size_t f = 0; f < F; ++f) c[f] = ts * sc[f] + tf * (c[f] - sc[f]);
        return true;
}

Processor wowFlutter(int mode, double amount, Note note, Progress progress) {
    return [=](Block& x, double fs, size_t, size_t, std::string& err) {
        const size_t L = x[0].size();
        const int H = wowHop(fs);
        if (L < size_t(2 * fs)) { err = "select at least two seconds"; return false; }
        std::vector<float> m(L, 0.f);
        for (auto& c : x) for (size_t i = 0; i < L; ++i) m[i] += c[i];
        const SincReader rd;
        // tempo nuovo di ogni fotogramma: dove il suono e' alto si va piu' piano. Durata totale uguale.
        auto straighten = [&](const std::vector<double>& c, double k, const Block& in) {
            std::vector<double> T(c.size() + 2, 0.0);
            for (size_t f = 1; f < T.size(); ++f) T[f] = T[f - 1] + std::exp(k * clampd(c[std::min(c.size() - 1, f - 1)], -0.06, 0.06));
            const double g = double(T.size() - 1) / T.back();
            for (double& v : T) v *= g;
            Block y(in.size(), std::vector<float>(L));
            size_t j = 0;
            for (size_t i = 0; i < L; ++i) {
                const double t = double(i) / H;
                while (j + 2 < T.size() && T[j + 1] <= t) ++j;
                const double p = (double(j) + (t - T[j]) / (T[j + 1] - T[j])) * H;
                for (size_t q = 0; q < in.size(); ++q) y[q][i] = float(rd.at(in[q], p));
            }
            return y;
        };
        // due giri: il secondo, sull'audio gia' quasi dritto, trova la parte svelta che la finestra del primo aveva smussato
        std::vector<double> c, more;
        if (!speedCurve(m, fs, mode, 0, progress, c, err)) return false;
        if (!speedCurve(straighten(c, 1, Block{m})[0], fs, mode, 0.45, progress, more, err)) return false;
        for (size_t f = 0; f < c.size(); ++f) c[f] += more[f];
        const std::vector<double> slow = smoothCurve(c, 4.0, fs / H);
        double rs = 0, rf = 0;
        for (size_t f = 0; f < c.size(); ++f) { const double q = mode == kWowFast ? 0.0 : slow[f]; rs += q * q; rf += (c[f] - q) * (c[f] - q); }
        if (rs + rf < 1e-10 * double(c.size())) { say(note, "steady: nothing to straighten", 0); return true; }
        if (amount > 0) x = straighten(c, amount, x);
        say(note, "wow %.2f%%, flutter %.2f%%", 100 * std::sqrt(rs / double(c.size())), 100 * std::sqrt(rf / double(c.size())));
        return true;
    };
}

// ---------------------------------------------------------------- SPECTRAL RECOVERY
double findCutoff(const Block& x, double fs, size_t a, size_t b) {
    const int n = fftSizeFor(fs) * 2, B = n / 2 + 1;
    const std::vector<double> w = rootHann(n);
    RealFft fft(n);
    std::vector<double> buf(static_cast<size_t>(n)), P(size_t(B), 0.0);
    std::vector<cplx> X(static_cast<size_t>(B));
    const size_t step = std::max(size_t(n / 2), (b - a) / 3000);
    for (size_t p = a; p + size_t(n) <= b; p += step)
        for (auto& c : x) { fotogramma(c, (long long)p, w, buf); fft.forward(buf.data(), X.data()); for (int k = 0; k < B; ++k) P[size_t(k)] += std::norm(X[size_t(k)]); }
    // livello medio (dB) di un dodicesimo d'ottava sotto e sopra ogni frequenza: il taglio di un codec e' uno scalino
    std::vector<double> C(size_t(B) + 1, 0.0);
    for (int k = 0; k < B; ++k) C[size_t(k) + 1] = C[size_t(k)] + powToDb(P[size_t(k)] + 1e-20);
    auto mean = [&](double f0, double f1) { const int k0 = std::clamp(int(f0 * n / fs), 0, B - 1), k1 = std::clamp(int(f1 * n / fs), k0 + 1, B); return (C[size_t(k1)] - C[size_t(k0)]) / (k1 - k0); };
    double best = 0, at = 0;
    for (double f = 2500; f < std::min(21500.0, 0.46 * fs); f *= 1.01) {
        const double under = mean(f * 0.87, f * 0.94), over = mean(f * 1.06, std::min(f * 1.14, 0.495 * fs)), all = mean(f * 1.1, 0.49 * fs), d = under - over;
        if (d <= best || under - all <= 0.8 * d) continue;
        // sopra un taglio vero non risale niente (un buco fra due formanti o l'ultima armonica di una nota tenuta si'), e la discesa e' ripida (quella naturale no)
        double top = -1e9, steep = 0;
        for (double g = f * 1.12; g * 1.12 < std::min(20000.0, 0.48 * fs); g *= 1.06) top = std::max(top, mean(g, g * 1.12));
        for (double g = f * 0.9; g <= f * 1.1; g *= 1.01) steep = std::max(steep, mean(g * 0.93, g * 0.97) - mean(g * 1.03, g * 1.07));
        if (std::min(under, mean(f * 0.6, f * 0.94)) - top > 0.7 * d && steep > 10) { best = d; at = f; }
    }
    if (best <= 18 || at > 19000) return 0;  // da 19 kHz in su e' il filtro di chi ha registrato, non un danno
    // il gradino piu' ripido sta gia' dentro il filtro: si torna indietro fin dove comincia a scendere
    const double flat = mean(at * 0.5, at * 0.7);
    double f = at;
    while (f > at * 0.6 && mean(f * 0.985, f * 1.015) < std::min(flat, mean(f * 0.82, f * 0.90)) - 6) f *= 0.99;
    return f;
}

Processor spectralRecovery(double cutHz, double topHz, double levelDb, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        const double cut = cutHz > 0 ? cutHz : findCutoff(x, fs, a, b);
        if (cut <= 0) { err = "the highs are all there: no cut found (set CUT by hand to force it)"; return false; }
        const double top = std::min(topHz, 0.48 * fs);
        if (top < cut * 1.1) { err = fs < 2.2 * cut * 1.1 ? "this file cannot hold higher frequencies: its sample rate is too low" : "UP TO is below the cut"; return false; }
        const int n = fftSizeFor(fs), H = n / 4, B = n / 2 + 1;
        const double bin = fs / n, gain = dbToLin(levelDb);
        // si copia da poco sotto il taglio: li' il filtro del codec non ha ancora morso
        const int kc = int(cut * 0.93 / bin), ks = std::max(4, int(cut * 0.50 / bin)), kt = std::min(B - 2, int(top / bin));
        const int W = kc - ks;
        for (auto& ch : x) {
            const std::vector<double> w = rootHann(n);
            RealFft fft(n);
            std::vector<double> buf(static_cast<size_t>(n)), y(ch.size(), 0.0);
            std::vector<cplx> X(static_cast<size_t>(B)), Y(static_cast<size_t>(B));
            double e1s = 0, e2s = 0;
            long long fi = 0;
            for (long long st = -n + H; st < (long long)ch.size(); st += H, ++fi) {
                fotogramma(ch, st, w, buf);
                fft.forward(buf.data(), X.data());
                double e1 = 0, e2 = 0;
                const int km = int(std::sqrt(double(ks) * kc));
                for (int k = ks; k < km; ++k) e1 += std::norm(X[size_t(k)]);
                for (int k = km; k < kc; ++k) e2 += std::norm(X[size_t(k)]);
                e1 /= km - ks; e2 /= kc - km;
                e1s += 0.5 * (e1 - e1s); e2s += 0.5 * (e2 - e2s);
                std::fill(Y.begin(), Y.end(), cplx(0, 0));
                if (e2s > 1e-16) {
                    // pendenza (dB per ottava): le sibilanti salgono ancora sopra il taglio, le vocali scendono
                    const double sl = clampd((powToDb(e2s) - powToDb(e1s)) / std::log2(double(kc) / ks) * 2, -30, 30);
                    const double f2 = std::sqrt(double(km) * kc) * bin;
                    for (int k = kc; k <= kt; ++k) {
                        const int shift = ((k - kc) / W + 1) * W, src = k - shift;
                        const double oct = std::log2(k * bin / f2);
                        const double db = recoverySlope(sl, cut) * oct - 1.5 * oct * oct * (k * bin > 8000 ? 2 : 1);
                        // energia locale della sorgente: si sposta la trama, non il livello
                        double loc = 1e-30;
                        const int r = std::max(3, W / 10), j0 = std::max(ks, src - r), j1 = std::min(kc - 1, src + r);
                        for (int j = j0; j <= j1; ++j) loc += std::norm(X[size_t(j)]);
                        loc /= j1 - j0 + 1;
                        const cplx ph = std::polar(1.0, 2 * kPi * double((long long)shift * H % n) / n * double(fi % n));
                        const double in = clampd((k - kc) / (0.07 * cut / bin), 0, 1), out = clampd((kt - k) / (0.06 * kt), 0, 1);
                        Y[size_t(k)] = X[size_t(src)] * ph * (std::sqrt(e2s / loc) * dbToLin(std::min(6.0, db)) * gain * in * out);
                        // dove qualcosa c'e' gia' (codec che lascia passare a tratti) si aggiunge solo quello che manca
                        const double have = std::norm(X[size_t(k)]), want = std::norm(Y[size_t(k)]);
                        if (want > 0) Y[size_t(k)] *= std::sqrt(std::max(0.0, want - have) / want);
                    }
                }
                fft.inverse(Y.data(), buf.data());
                for (int j = 0; j < n; ++j) { const long long i = st + j; if (i >= 0 && i < (long long)ch.size()) y[size_t(i)] += buf[size_t(j)] * w[size_t(j)] * 0.5; }
            }
            for (size_t i = 0; i < ch.size(); ++i) ch[i] = float(ch[i] + y[i]);
        }
        say(note, "from %.1f to %.1f kHz", cut / 1000, top / 1000);
        return true;
    };
}

// ---------------------------------------------------------------- TIME & PITCH
// Vocoder di fase con i picchi agganciati (Laroche e Dolson) e due analisi per fotogramma (Puckette): l'avanzamento di
// fase si legge dal segnale, non si indovina. La stessa rotazione va a tutti i canali (immagine ferma); sugli attacchi la
// fase riparte da quella vera. L'intonazione e' durata piu' rilettura; con VOICE l'inviluppo (cepstrum) resta al suo posto.
Processor timePitch(double stretch, double semitones, bool voice, Progress progress) {
    return [=](Block& x, double fs, size_t, size_t, std::string& err) {
        const double r = std::exp2(semitones / 12);
        return timePitchCurve(x, fs, stretch, [r](double) { return r; }, true, voice, progress, err);
    };
}
bool timePitchCurve(Block& x, double fs, double stretch, const std::function<double(double)>& ratio, bool steady, bool voice,
                    const Progress& progress, std::string& err) {
        const size_t L = x[0].size(), out = size_t(std::llround(double(L) * stretch));
        double r = ratio(0), rmax = r;
        // posizione nel suono allungato di ogni campione d'ingresso: integrale di stretch * r (una voce ogni G campioni)
        const int G = 64;
        std::vector<double> P(1, 0.0);
        if (!steady) for (size_t i = 0; i < L + size_t(G); i += size_t(G)) { const double v = ratio(double(i) + G / 2.0); rmax = std::max(rmax, v); P.push_back(P.back() + G * stretch * v); }
        auto posOf = [&](double src) { const double u = clampd(src / G, 0, double(P.size() - 1) - 1e-9); const size_t i = size_t(u); return P[i] + (P[i + 1] - P[i]) * (u - double(i)); };
        auto srcOf = [&](double pos) {
            if (pos <= 0) return pos / (stretch * r);
            const size_t i = std::min(size_t(std::upper_bound(P.begin(), P.end(), pos) - P.begin()), P.size() - 1) - 1;
            return G * (double(i) + (pos - P[i]) / (P[i + 1] - P[i]));
        };
        double S = steady ? stretch * r : P.back() / (double(P.size() - 1) * G);  // prima si allunga di S, poi si rilegge a velocita' r
        if (S < 0.2 || S > 5) { err = "time and pitch together are out of range"; return false; }
        Block y(x.size(), std::vector<float>(size_t(std::ceil(double(L) * S)) + 64, 0.f));
        const int n = voice ? fftSizeFor(fs) : fftSizeFor(fs) * 2, Hs = n / 8, B = n / 2 + 1;
        if (steady && std::fabs(S - 1) < 1e-9 && std::fabs(r - 1) < 1e-9) return true;
        std::vector<double> w(static_cast<size_t>(n)), buf(static_cast<size_t>(n));
        double norm = 0;
        for (int i = 0; i < n; ++i) { w[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / n)); norm += w[size_t(i)] * w[size_t(i)]; }
        norm = Hs / norm;
        RealFft fft(n);
        const size_t C = x.size();
        std::vector<std::vector<cplx>> X(C, std::vector<cplx>(static_cast<size_t>(B)));
        std::vector<cplx> M(static_cast<size_t>(B)), Mb(static_cast<size_t>(B)), Yp(static_cast<size_t>(B), cplx(0, 0)), Z(static_cast<size_t>(B));
        std::vector<float> mid(L, 0.f);
        for (auto& c : x) for (size_t i = 0; i < L; ++i) mid[i] += c[i];
        std::vector<double> mag(static_cast<size_t>(B)), old(static_cast<size_t>(B), 0.0), fluxes, env(static_cast<size_t>(B));
        Fft cep(n);
        std::vector<cplx> q(static_cast<size_t>(n));
        const int lif = int(0.0016 * fs);  // sotto 1,6 ms il cepstrum e' il timbro, sopra e' la nota
        bool first = true;
        int hold = 0;
        const long long frames = (long long)(double(L) * S / Hs) + 2;
        for (long long u = 0; u <= frames; ++u) {
            const long long ta = std::llround(steady ? double(u) * Hs / S : srcOf(double(u) * Hs)) - n / 2, ts = u * Hs - n / 2;
            if (!steady) r = ratio(double(ta) + n / 2.0);
            for (size_t c = 0; c < C; ++c) { fotogramma(x[c], ta, w, buf); fft.forward(buf.data(), X[c].data()); }
            fotogramma(mid, ta, w, buf); fft.forward(buf.data(), M.data());
            fotogramma(mid, ta - Hs, w, buf); fft.forward(buf.data(), Mb.data());
            double flux = 0, tot = 0;
            for (int k = 0; k < B; ++k) {
                mag[size_t(k)] = std::abs(M[size_t(k)]);
                flux += std::max(0.0, mag[size_t(k)] - old[size_t(k)]); tot += mag[size_t(k)];
            }
            // attacco: lo spettro cresce di colpo molto piu' del solito
            fluxes.push_back(flux);
            if (fluxes.size() > 40) fluxes.erase(fluxes.begin());
            std::vector<double> fs2(fluxes);
            std::nth_element(fs2.begin(), fs2.begin() + long(fs2.size() / 2), fs2.end());
            const bool hit = !first && hold == 0 && flux > 0.35 * tot && flux > 4 * fs2[fs2.size() / 2];
            hold = hit ? 6 : std::max(0, hold - 1);
            old = mag;
            if (first || hit) { for (int k = 0; k < B; ++k) Z[size_t(k)] = 1.0; first = false; }
            else {
                // picchi del fotogramma; ogni bin ruota col suo picco
                int prev = -1, from = 0;
                auto region = [&](int p, int k0, int k1) {
                    const cplx d = Yp[size_t(p)] * std::conj(Mb[size_t(p)]);
                    const double ad = std::abs(d);
                    const cplx z = ad > 1e-30 ? d / ad : cplx(1, 0);
                    for (int k = k0; k < k1; ++k) Z[size_t(k)] = z;
                };
                for (int k = 0; k < B; ++k) {
                    const double v = mag[size_t(k)];
                    bool pk = true;
                    for (int j = std::max(0, k - 2); j <= std::min(B - 1, k + 2) && pk; ++j) pk = j == k || (j < k ? v > mag[size_t(j)] : v >= mag[size_t(j)]);
                    if (!pk) continue;
                    if (prev >= 0) {
                        int mn = prev;
                        for (int j = prev; j < k; ++j) if (mag[size_t(j)] < mag[size_t(mn)]) mn = j;
                        region(prev, from, mn + 1);
                        from = mn + 1;
                    }
                    prev = k;
                }
                region(std::max(0, prev), from, B);
            }
            for (int k = 0; k < B; ++k) Yp[size_t(k)] = M[size_t(k)] * Z[size_t(k)];
            if (voice && std::fabs(r - 1) > 1e-9) {
                for (int k = 0; k < n; ++k) q[size_t(k)] = std::log(mag[size_t(k <= n / 2 ? k : n - k)] + 1e-9);
                fft2env(cep, q, lif, env);
            }
            for (size_t c = 0; c < C; ++c) {
                for (int k = 0; k < B; ++k) {
                    X[c][size_t(k)] *= Z[size_t(k)];
                    if (voice && std::fabs(r - 1) > 1e-9) {  // dopo la rilettura il bin k sara' in k*r: li' ci vuole il timbro di k*r
                        const double p = std::min(double(B - 1), k * r);
                        const int i = std::min(B - 2, int(p));
                        const double e = env[size_t(i)] * (1 - (p - i)) + env[size_t(i) + 1] * (p - i);
                        X[c][size_t(k)] *= std::exp(clampd(e - env[size_t(k)], -4.6, 2.8));
                    }
                }
                X[c][0] = X[c][0].real(); X[c][size_t(B - 1)] = X[c][size_t(B - 1)].real();
                fft.inverse(X[c].data(), buf.data());
                for (int j = 0; j < n; ++j) { const long long i = ts + j; if (i >= 0 && i < (long long)y[c].size()) y[c][size_t(i)] += float(buf[size_t(j)] * w[size_t(j)] * norm); }
            }
            if (progress && u % 100 == 0 && !progress(double(u) / double(frames))) { err = "cancelled"; return false; }
        }
        if (steady && std::fabs(r - 1) < 1e-9) { for (auto& c : y) c.resize(out); x.swap(y); return true; }
        const SincReader rd(1 / rmax);
        Block z(C, std::vector<float>(out));
        parallelFor(int(C), [&](int c) { for (size_t i = 0; i < out; ++i) z[size_t(c)][i] = float(rd.at(y[size_t(c)], steady ? double(i) * r : posOf(double(i) / stretch))); });
        x.swap(z);
        return true;
}

}  // namespace edit
}  // namespace restauro
