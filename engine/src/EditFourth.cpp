// FCP RESTAURO - EDITOR, quarta serie di moduli in differita (vedi Edit.h): DE-FEEDBACK, DROPOUTS, GUITAR DE-NOISE,
// PITCH CONTOUR, ALIGN, EQ, CHANNELS, SIGNAL, e la ricerca dei suoni simili.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <numeric>
#include <random>

#include "EditStft.h"

namespace restauro {
namespace edit {

namespace {

std::vector<float> monoOf(const Block& x) {
    std::vector<float> m(x[0]);
    for (size_t c = 1; c < x.size(); ++c) for (size_t i = 0; i < m.size(); ++i) m[i] += x[c][i];
    const float g = 1.f / float(x.size());
    for (float& v : m) v *= g;
    return m;
}
double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// fondo (dB) di uno spettro: mediana di ogni sesto d'ottava, interpolata. Un fischio o una nota non la spostano.
struct Floor {
    std::vector<int> edge;
    std::vector<double> mid;
    Floor(int n, double fs) {
        const int B = n / 2 + 1;
        for (double f = 60; f < 0.5 * fs; f *= std::exp2(1.0 / 6)) {
            const int k = int(f * n / fs);
            if (edge.empty() || k >= edge.back() + 10) edge.push_back(k);
        }
        if (edge.back() < B) edge.push_back(B);
        for (size_t i = 0; i + 1 < edge.size(); ++i) mid.push_back(0.5 * (edge[i] + edge[i + 1]));
    }
    void of(const std::vector<double>& db, std::vector<double>& out) const {
        std::vector<double> m;
        for (size_t i = 0; i + 1 < edge.size(); ++i) m.push_back(median(std::vector<double>(db.begin() + edge[i], db.begin() + edge[i + 1])));
        out.resize(db.size());
        size_t j = 0;
        for (size_t k = 0; k < db.size(); ++k) {
            while (j + 1 < mid.size() && double(k) > mid[j + 1]) ++j;
            if (double(k) <= mid[0] || mid.size() < 2) out[k] = m[0];
            else if (j + 1 >= mid.size()) out[k] = m.back();
            else { const double u = (double(k) - mid[j]) / (mid[j + 1] - mid[j]); out[k] = m[j] * (1 - u) + m[j + 1] * u; }
        }
    }
};

}  // namespace

// ---------------------------------------------------------------- DE-FEEDBACK
// Un innesco e' una riga sola, sottile e ferma, che cresce e resta. Si seguono i picchi da un fotogramma all'altro e si
// scartano le note: quelle hanno le armoniche, che cominciano insieme a loro, oppure partono forte e poi calano.
namespace {
struct Track { size_t f0 = 0; std::vector<double> bin, db; std::vector<double> over; bool ring = false; int gap = 0; size_t end() const { return f0 + bin.size(); } };

void ringTracks(const Stft& S, double fs, double sens, bool trust, std::vector<Track>& out) {
    const double promin = 22 - 12 * sens, minDur = 0.6 - 0.45 * sens;
    const double hop = S.H / fs;
    const int k0 = std::max(4, int(120.0 * S.n / fs)), k1 = std::min(S.B - 4, int(15000.0 * S.n / fs));
    const Floor fl(S.n, fs);
    std::vector<double> db(static_cast<size_t>(S.B)), bg, z(static_cast<size_t>(S.B));
    std::vector<Track> act, done;
    const double ref = powToDb(double(S.n) * S.n / 16);  // sinusoide a fondo scala con la radice di Hann: circa 0 dB
    for (size_t f = 0; f < S.F; ++f) {
        for (int k = 0; k < S.B; ++k) db[size_t(k)] = powToDb(double(std::norm(S.row(f)[k])) + 1e-12) - ref;
        fl.of(db, bg);
        struct Pk { double bin, db, over; bool used; };
        std::vector<Pk> pk;
        for (int k = k0; k <= k1; ++k) {
            const double v = db[size_t(k)];
            if (v < -78 || v - bg[size_t(k)] < promin - 4) continue;
            if (!(v > db[size_t(k) - 1] && v >= db[size_t(k) + 1] && v > db[size_t(k) - 2] && v > db[size_t(k) + 2])) continue;
            const double a = db[size_t(k) - 1], c = db[size_t(k) + 1];
            pk.push_back({k + clampd(0.5 * (a - c) / (a - 2 * v + c - 1e-9), -0.5, 0.5), v, v - bg[size_t(k)], false});
        }
        std::vector<Track> next;
        std::sort(act.begin(), act.end(), [](const Track& p, const Track& q) { return p.db.back() > q.db.back(); });
        for (Track& t : act) {
            Pk* best = nullptr;
            for (Pk& p : pk) if (!p.used && std::fabs(p.bin - t.bin.back()) < 0.7 && (!best || std::fabs(p.bin - t.bin.back()) < std::fabs(best->bin - t.bin.back()))) best = &p;
            if (best) { best->used = true; t.gap = 0; t.bin.push_back(best->bin); t.db.push_back(best->db); t.over.push_back(best->over); next.push_back(std::move(t)); }
            else if (++t.gap <= 2) { t.bin.push_back(t.bin.back()); t.db.push_back(t.db.back()); t.over.push_back(t.over.back()); next.push_back(std::move(t)); }
            else done.push_back(std::move(t));
        }
        act.swap(next);
        for (Pk& p : pk) if (!p.used) { Track t; t.f0 = f; t.bin = {p.bin}; t.db = {p.db}; t.over = {p.over}; act.push_back(std::move(t)); }
    }
    for (Track& t : act) done.push_back(std::move(t));
    std::vector<Track> tr;
    for (Track& t : done) {
        for (int g = 0; g < t.gap && t.bin.size() > 1; ++g) { t.bin.pop_back(); t.db.pop_back(); t.over.pop_back(); }
        if (double(t.bin.size()) * hop >= std::min(0.12, minDur)) tr.push_back(std::move(t));
    }
    for (Track& t : tr) {
        const size_t L = t.bin.size();
        if (double(L) * hop < minDur || median(t.over) < promin) continue;
        double m = 0, v = 0;
        for (double b : t.bin) m += b;
        m /= double(L);
        for (double b : t.bin) v += (b - m) * (b - m);
        // fermo: entro un ottavo di bin (circa 0,7 Hz) o 3 centesimi di semitono
        if (std::sqrt(v / double(L)) > std::max(0.12, m * 0.0017)) continue;
        // colpita e lasciata andare: il massimo e' all'inizio e poi cala
        const size_t pkAt = size_t(std::max_element(t.db.begin(), t.db.end()) - t.db.begin());
        const size_t blur = size_t(S.n / S.H);
        const double tail = t.db[L - 1 - std::min(L - 1, blur)];
        const bool atStart = t.f0 < blur;  // c'era gia' quando il pezzo comincia
        if (!atStart && pkAt <= blur + 2 && t.db[pkAt] - tail > 6) continue;
        // note ripetute: il livello passa quasi tutto il tempo a calare; un innesco cresce e poi resta
        const size_t w3 = std::max<size_t>(4, size_t(0.3 / hop));
        size_t down = 0, all = 0;
        for (size_t i = w3; i + blur < L; ++i) { ++all; if (t.db[i] - t.db[i - w3] < -3 * 0.3) ++down; }
        if (all > 8 && double(down) > 0.5 * double(all)) continue;
        // su un pezzo intero non basta che sia ferma: deve crescere a lungo e restare su (misurato su 30 tracce vere: senza questa
        // regola 2800 note prese per inneschi, con questa una quindicina). Dentro una selezione l'ha gia' deciso chi l'ha fatta.
        if (!trust) {
            const size_t E = L > 3 * blur ? L - blur : L;  // l'ultima finestra sfuma gia' nel silenzio
            const double mx = t.db[pkAt], half = double(E - E / 2);
            size_t up = 0;
            while (t.db[up] < mx - 2) ++up;
            double mean = 0, dev = 0;
            for (size_t i = E / 2; i < E; ++i) mean += t.db[i] / half;
            for (size_t i = E / 2; i < E; ++i) dev += (t.db[i] - mean) * (t.db[i] - mean) / half;
            if (double(L) * hop < 0.9 - 0.6 * sens || double(up) * hop < 0.45 - 0.3 * sens || mx - t.db[0] < 15 - 10 * sens) continue;
            if (t.db[E - 1] < mx - 4 || std::sqrt(dev) > 2) continue;
        }
        // armoniche intere che stanno con lei per la maggior parte del tempo: e' una nota
        std::vector<char> with(L, 0);
        for (const Track& o : tr) {
            if (&o == &t || median(o.db) < median(t.db) - 40) continue;
            for (size_t f = std::max(o.f0, t.f0); f < std::min(o.end(), t.end()); ++f) {
                const double p = o.bin[f - o.f0], u = t.bin[f - t.f0], q = std::max(p, u) / std::min(p, u), h = std::round(q);
                if (h >= 2 && h <= 12 && std::fabs(q - h) < 0.002 * q + 0.3 / u) with[f - t.f0] = 1;
            }
        }
        const bool note = double(std::count(with.begin(), with.end(), 1)) > 0.5 * double(L);
        if (!note) t.ring = true;
    }
    for (Track& t : tr) if (t.ring) out.push_back(t);
}
}  // namespace

std::vector<Ring> findRings(const std::vector<std::vector<float>>& x, double fs, double sens, bool trust) {
    std::vector<Ring> out;
    if (x.empty() || x[0].empty()) return out;
    const int n = fftSizeFor(fs) * 4;
    Block m{monoOf(x)};
    inPieces(m, fs, 30, 2, [&](Block& p, size_t at) {
        Stft S(n, n / 8);
        S.analyse(p[0]);
        std::vector<Track> tr;
        ringTracks(S, fs, sens, trust, tr);
        for (const Track& t : tr) {
            const double hz = median(t.bin) * fs / n, t0 = (double(at) + double(t.f0) * S.H) / fs, t1 = (double(at) + double(t.end()) * S.H) / fs;
            bool same = false;
            for (Ring& r : out) if (std::fabs(r.hz / hz - 1) < 0.003 && t0 < r.t1 + 0.5) { r.t1 = std::max(r.t1, t1); same = true; break; }
            if (!same) out.push_back({hz, t0, t1});
        }
        return true;
    });
    return out;
}

Processor deFeedback(double sens, double reductionDb, Note note, Progress progress, bool trust) {
    return [=](Block& x, double fs, size_t, size_t, std::string& err) {
        const int n = fftSizeFor(fs) * 4;
        const double gmin = dbToLin(-reductionDb);
        const size_t total = x[0].size();
        std::vector<double> found;
        bool stopped = false;
        inPieces(x, fs, 30, 2, [&](Block& p, size_t at) {
            Stft M(n, n / 8);
            M.analyse(monoOf(p));
            std::vector<Track> tr;
            ringTracks(M, fs, sens, trust, tr);
            if (progress && !progress(double(at + p[0].size() / 2) / double(total))) { stopped = true; return false; }
            if (tr.empty()) return true;
            for (const Track& t : tr) found.push_back(median(t.bin) * fs / n);
            const Floor fl(n, fs);
            parallelFor(int(p.size()), [&](int c) {
                Stft S(n, n / 8);
                S.analyse(p[size_t(c)]);
                // fotogrammi toccati: dal primo in cui la riga esce dal fondo fino alla coda
                const long long ext = 2 * S.n / S.H;
                std::vector<std::vector<double>> want(S.F);
                for (const Track& t : tr)
                    for (long long f = (long long)t.f0 - ext; f < (long long)t.end() + ext; ++f)
                        if (f >= 0 && f < (long long)S.F) want[size_t(f)].push_back(t.bin[size_t(clampd(double(f) - double(t.f0), 0, double(t.bin.size() - 1)))]);
                std::vector<double> db(static_cast<size_t>(S.B)), bg;
                for (size_t f = 0; f < S.F; ++f) {
                    if (want[f].empty()) continue;
                    for (int k = 0; k < S.B; ++k) db[size_t(k)] = powToDb(double(std::norm(S.row(f)[k])) + 1e-18);
                    fl.of(db, bg);
                    for (double b : want[f])
                        for (int k = std::max(1, int(std::floor(b)) - 3); k <= std::min(S.B - 2, int(std::ceil(b)) + 3); ++k) {
                            const double g = dbToLin(std::min(0.0, bg[size_t(k)] - db[size_t(k)]));
                            S.row(f)[k] *= float(std::max(gmin, g));
                            db[size_t(k)] = std::min(db[size_t(k)], std::max(bg[size_t(k)], db[size_t(k)] - reductionDb));
                        }
                }
                S.synth(p[size_t(c)]);
            });
            return true;
        });
        if (stopped) { err = "cancelled"; return false; }
        if (note) {
            std::vector<double> u;
            std::sort(found.begin(), found.end());
            for (double f : found) if (u.empty() || f > u.back() * 1.01) u.push_back(f);
            if (u.empty()) *note = "none found";
            else {
                *note = std::to_string(u.size()) + (u.size() == 1 ? " ring: " : " rings: ");
                for (size_t i = 0; i < u.size() && i < 4; ++i) { char t[24]; std::snprintf(t, sizeof t, u[i] >= 1000 ? "%s%.2f kHz" : "%s%.0f Hz", i ? ", " : "", u[i] >= 1000 ? u[i] / 1000 : u[i]); *note += t; }
                if (u.size() > 4) *note += "...";
            }
        }
        return true;
    };
}

// ---------------------------------------------------------------- DROPOUTS
// Buchi netti: campioni fermi in mezzo al suono (radiomicrofono, videochiamata) o il livello che crolla e torna in meno
// di 2 ms. Una pausa vera sfuma, un buco no. Fino a 10 ms si ricostruisce col modello autoregressivo; oltre si prolunga
// il suono dai due lati ripetendone il periodo, con la fase portata a combaciare in mezzo.
std::vector<std::pair<size_t, size_t>> findDropouts(const std::vector<float>& x, double fs, double sens, double maxMs) {
    std::vector<std::pair<size_t, size_t>> out;
    const size_t N = x.size(), longest = size_t(maxMs * 0.001 * fs), side = size_t(0.004 * fs);
    if (N < 8 * side) return out;
    auto rms = [&](size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += double(x[i]) * x[i]; return std::sqrt(s / double(std::max<size_t>(1, b - a))); };
    const double loud = dbToLin(-48);
    // campioni fermi
    const size_t run = std::max<size_t>(12, size_t(0.0005 * fs));
    for (size_t i = side; i + side < N;) {
        size_t j = i + 1;
        while (j < N && std::fabs(x[j] - x[i]) < 2e-7f) ++j;
        if (j - i >= run && j - i <= longest && j + side < N && rms(i - side, i) > loud && rms(j, j + side) > loud && std::fabs(x[i]) < 0.9f) out.push_back({i, j});
        i = j;
    }
    const size_t runs = out.size();
    // livello che crolla: blocchi da mezzo millisecondo
    const size_t h = std::max<size_t>(8, size_t(0.0005 * fs));
    const size_t F = N / h;
    std::vector<double> e(F);
    for (size_t f = 0; f < F; ++f) {  // l'onda e la sua pendenza insieme: un basso che passa per lo zero non e' un buco
        double q = 0;
        for (size_t i = std::max<size_t>(1, f * h); i < f * h + h; ++i) { const double d = 20 * (double(x[i]) - x[i - 1]); q += double(x[i]) * x[i] + d * d; }
        e[f] = 10 * std::log10(q / double(h) + 1e-14);
    }
    const double drop = 38 - 22 * sens;
    const size_t back = 60;  // 30 ms
    for (size_t f = back; f + back < F; ++f) {
        double before = -200, lowest = 200;
        for (size_t k = f - 16; k < f - 3; ++k) before = std::max(before, e[k]);
        if (before < -44 || e[f] > before - drop) continue;
        for (size_t k = f - back; k < f - 3; ++k) lowest = std::min(lowest, e[k]);
        // anche il momento piu' debole di prima (fra un colpo di glottide e l'altro) stava ben sopra
        if (e[f] > lowest - drop * 0.4) continue;
        size_t g = f;
        const double lim = std::max(e[f] + 10, before - drop * 0.75);
        while (g < F && e[g] < lim) ++g;
        if (g + 16 >= F || (g - f) * h > longest) { f = g; continue; }
        double after = -200, lowAfter = 200;
        for (size_t k = g + 1; k < g + 14; ++k) after = std::max(after, e[k]);
        for (size_t k = g + 3; k < std::min(F, g + back); ++k) lowAfter = std::min(lowAfter, e[k]);
        if (e[std::min(F - 1, g + 3)] < before - drop * 0.6 && after < before - drop * 0.5) { f = g; continue; }
        if (after < -44 || lowAfter < e[f] + drop * 0.25) { f = g; continue; }
        // bordi al campione: dove il livello passa la soglia
        const double th = dbToLin(lim);
        size_t a = (f - std::min<size_t>(f, 4)) * h, b = std::min(N, (g + 2) * h);
        size_t last = a;
        for (size_t i = a; i < f * h + h; ++i) if (std::fabs(x[i]) > th) last = i + 1;
        size_t first = b;
        for (size_t i = g * h; i < b; ++i) if (std::fabs(x[i]) > th) { first = i; break; }
        // sotto i 3 ms un calo breve e' anche nei suoni veri: valgono solo i campioni fermi, gia' presi sopra (coi bordi esatti)
        bool known = double(first) < double(last) + 0.003 * fs;
        for (size_t i = 0; i < runs && !known; ++i) known = out[i].first < first && out[i].second > last;
        if (!known) out.push_back({last, first});
        f = g;
    }
    std::sort(out.begin(), out.end());
    std::vector<std::pair<size_t, size_t>> m;
    for (auto& g : out) { if (!m.empty() && g.first < m.back().second + size_t(0.002 * fs)) m.back().second = std::max(m.back().second, g.second); else m.push_back(g); }
    return m;
}

namespace {
// prolunga il suono oltre la fine di c (o prima dell'inizio, se c e' rovesciato) per len campioni
std::vector<double> prolong(const std::vector<double>& c, double fs, size_t len, double& corr) {
    const int W = int(0.016 * fs), L = int(c.size());
    const int lo = int(0.0020 * fs), hi = std::min(int(0.022 * fs), L - W - 1);
    int T = hi;
    corr = -1;
    for (int t = lo; t <= hi; ++t) {
        double xy = 0, yy = 1e-12, xx = 1e-12;
        for (int i = L - W; i < L; ++i) { xy += c[size_t(i)] * c[size_t(i - t)]; yy += c[size_t(i - t)] * c[size_t(i - t)]; xx += c[size_t(i)] * c[size_t(i)]; }
        const double r = xy / std::sqrt(xx * yy) - 0.00002 * t;  // a parita', il periodo piu' corto
        if (r > corr) { corr = r; T = t; }
    }
    std::vector<double> y(len);
    if (corr > 0.45) {
        // l'ultimo periodo ripetuto; il punto di giunta si incrocia con quello prima, cosi' non scatta
        std::vector<double> p(static_cast<size_t>(T));
        const int q = std::max(1, T / 4);
        for (int i = 0; i < T; ++i) {
            p[size_t(i)] = c[size_t(L - T + i)];
            if (i >= T - q && L - 2 * T + i >= 0) { const double w = double(i - (T - q) + 1) / (q + 1); p[size_t(i)] = p[size_t(i)] * (1 - w) + c[size_t(L - 2 * T + i)] * w; }
        }
        // (la fine del periodo somiglia a quella di un periodo prima, che continua nell'inizio di questo)
        for (size_t i = 0; i < len; ++i) y[i] = p[i % size_t(T)];
    } else {  // niente periodo: lo stesso suono letto all'indietro e avanti, che non si sente ripetere
        const size_t M = std::min<size_t>(size_t(L - 1), size_t(0.030 * fs));
        for (size_t i = 0; i < len; ++i) { const size_t k = i % (2 * M); y[i] = c[size_t(L) - 1 - (k < M ? k : 2 * M - k)]; }
    }
    return y;
}
void fillGap(std::vector<float>& x, double fs, size_t a, size_t b) {
    const size_t ctx = size_t(0.060 * fs), len = b - a, N = x.size();
    if (a < ctx / 2 || b + ctx / 2 > N) return;
    if (double(len) <= 0.010 * fs) {
        const size_t pre = std::min(a, size_t(0.12 * fs)), post = std::min(N - b, size_t(0.12 * fs));
        Block p{std::vector<float>(x.begin() + long(a - pre), x.begin() + long(b + post))};
        std::string e;
        if (interpolate()(p, fs, pre, pre + len, e)) { std::copy(p[0].begin() + long(pre), p[0].begin() + long(pre + len), x.begin() + long(a)); return; }
    }
    const size_t la = std::min(a, ctx), lb = std::min(N - b, ctx);
    std::vector<double> l(x.begin() + long(a - la), x.begin() + long(a)), r(x.begin() + long(b), x.begin() + long(b + lb));
    std::reverse(r.begin(), r.end());
    const size_t ex = size_t(0.024 * fs);
    double cl, cr;
    std::vector<double> f = prolong(l, fs, len + ex, cl), g = prolong(r, fs, len + ex, cr);
    // dove il prolungamento da sinistra combacia meglio col suono che torna
    double d = 0;
    if (cl > 0.45 && cr > 0.45) {
        const int M = int(0.011 * fs), W = int(0.010 * fs);
        double best = -2;
        for (int t = -std::min(M, int(len) - 1); t <= M; ++t) {
            double xy = 0, xx = 1e-12, yy = 1e-12;
            for (int i = 0; i < W && size_t(i) < lb; ++i) {
                const double u = f[size_t(int(len) + t + i) % f.size()], v = x[b + size_t(i)];
                xy += u * v; xx += u * u; yy += v * v;
            }
            const double c = xy / std::sqrt(xx * yy) - 0.1 * std::fabs(t) / M;
            if (c > best) { best = c; d = t; }
        }
        if (best < 0.3) d = 0;
    }
    auto at = [](const std::vector<double>& v, double p) { p = clampd(p, 0, double(v.size()) - 1.001); const size_t i = size_t(p); return v[i] + (v[i + 1] - v[i]) * (p - double(i)); };
    for (size_t i = 0; i < len; ++i) {
        const double u = (double(i) + 0.5) / double(len), w = 0.5 + 0.5 * std::cos(kPi * u);
        const double p = at(f, double(i) + d * u);                                // da sinistra
        const double q = at(g, double(len) - 1 - double(i) + d * (1 - u));        // da destra
        // due suoni senza rapporto di fase si incrociano in potenza
        const bool same = cl > 0.45 && cr > 0.45;
        x[a + i] = float(same ? p * w + q * (1 - w) : p * std::sqrt(w) + q * std::sqrt(1 - w));
    }
}
}  // namespace

Processor dropouts(double sens, double maxMs, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string&) {
        size_t count = 0, longest = 0;
        for (auto& c : x) {
            const auto g = findDropouts(c, fs, sens, maxMs);
            size_t here = 0;
            for (auto& q : g) {
                if (q.second <= a || q.first >= b) continue;
                const size_t m = size_t(0.0003 * fs);  // un capello in piu' per parte: i bordi del buco sono rovinati
                fillGap(c, fs, q.first - std::min(q.first, m), std::min(c.size(), q.second + m));
                ++here; longest = std::max(longest, q.second - q.first);
            }
            count = std::max(count, here);
        }
        if (note) { if (count) say(note, count == 1 ? "%.0f hole, %.1f ms" : "%.0f holes, longest %.1f ms", double(count), 1000.0 * double(longest) / fs); else *note = "no holes found"; }
        return true;
    };
}

// ---------------------------------------------------------------- GUITAR DE-NOISE
// SQUEAK: lo striscio delle dita sulle corde fasciate e' acuto che cresce senza che sotto parta una nota: quei bin tornano
// al livello che avevano prima e che hanno dopo. PICK: il plettro e' lo scatto acuto nei primi 20 ms dell'attacco, sopra
// quello che resta a suonare. AMP: ronzio della rete e soffio dell'amplificatore, coi moduli del motore.
Processor guitarDenoise(double squeakDb, double pickDb, double ampDb, double sens, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        int squeaks = 0, picks = 0;
        if (ampDb > 0.05) {
            // 50 o 60 Hz: quale famiglia di righe e' piu' forte
            const std::vector<float> m = monoOf(x);
            auto comb = [&](double f0) {
                double s = 0;
                for (int h = 1; h <= 7; h += 2) {
                    double re = 0, im = 0;
                    const double w = 2 * kPi * f0 * h / fs;
                    for (size_t i = 0; i < m.size(); ++i) { re += m[i] * std::cos(w * double(i)); im += m[i] * std::sin(w * double(i)); }
                    s += std::sqrt(re * re + im * im);
                }
                return s;
            };
            Params p;
            for (int k = 0; k < kNumModules; ++k) p[moduleOnParam(k)] = 0;
            p[pDelta] = 0; p[pMix] = 100; p[pOutput] = 0; p[pActive] = 1;
            p[pHumOn] = 1; p.set("humFreq", comb(60) > comb(50) ? 60 : 50); p.set("humAmount", std::min(100.0, ampDb * 8)); p.set("humHarm", 20);
            p[pNoiseOn] = 1; p[pNoiseMode] = 0; p.set("noiseRed", ampDb);
            if (!engineProcessor(p)(x, fs, a, b, err)) return false;
        }
        if (squeakDb > 0.05) {
            const int n = fftSizeFor(fs) / 2, H = n / 4;
            const double gmin = dbToLin(-squeakDb), up = 11 - 7 * sens;
            const int l0 = std::max(1, int(70.0 * n / fs)), l1 = int(900.0 * n / fs), h0 = int(1300.0 * n / fs), h1 = std::min(n / 2, int(11000.0 * n / fs));
            Stft M(n, H);
            M.analyse(monoOf(x));
            const size_t F = M.F;
            std::vector<double> hi(F), lo(F);
            for (size_t f = 0; f < F; ++f) {
                double s = 1e-9, t = 1e-9;
                for (int k = l0; k <= l1; ++k) s += std::norm(M.row(f)[k]);
                // media che conta anche le valli fra le armoniche: lo striscio le riempie, la nota no
                for (int k = h0; k <= h1; ++k) t += std::pow(double(std::norm(M.row(f)[k])) + 1e-12, 0.15);
                lo[f] = powToDb(s); hi[f] = powToDb(t / (h1 - h0 + 1)) / 0.15;
            }
            const double hop = H / fs;
            const long long w = std::llround(0.045 / hop), maxF = std::llround(0.7 / hop), minF = std::llround(0.025 / hop);
            const double top = *std::max_element(hi.begin(), hi.end());
            auto attack = [&](long long f) {  // parte una nota: sotto sale
                double m0 = 1e9, m1 = -1e9;
                for (long long k = f - w; k <= f + w; ++k) if (k >= 0 && k < (long long)F) { if (k <= f) m0 = std::min(m0, lo[size_t(k)]); if (k >= f) m1 = std::max(m1, lo[size_t(k)]); }
                return m1 - m0 > 3.5;
            };
            std::vector<std::pair<size_t, size_t>> ev;
            for (long long f = w; f + w < (long long)F; ++f) {
                // fondo di prima: il piu' basso dei 60 ms precedenti
                double base = 1e9;
                for (long long k = std::max(0LL, f - 2 * w); k < f; ++k) base = std::min(base, hi[size_t(k)]);
                if (hi[size_t(f)] < base + up || hi[size_t(f)] < top - 50) continue;
                // torna a dove e' cominciata la salita
                long long s = f;
                while (s > 0 && hi[size_t(s - 1)] < hi[size_t(s)] - 0.05 && hi[size_t(s)] > base + 1.5) --s;
                if (attack(s) || attack(f)) { f += 2 * w; continue; }
                long long e = f;
                while (e < (long long)F && e - s < maxF && hi[size_t(e)] > base + std::min(3.0, up / 2)) ++e;
                // se in mezzo parte una nota, lo striscio finisce li'
                for (long long k = f + 1; k < e; ++k) if (lo[size_t(std::min((long long)F - 1, k + 3))] - lo[size_t(k)] > 6) { e = k; break; }
                // lo striscio sale in decine di millisecondi, il plettro di colpo
                double mx = -1e9;
                for (long long k = s; k < e; ++k) mx = std::max(mx, hi[size_t(k)]);
                long long pk = s;
                while (pk < e && hi[size_t(pk)] < mx - 2) ++pk;
                if (e - s >= minF && e - s < maxF && pk - s >= std::llround(0.040 / hop)) { ev.push_back({size_t(s), size_t(e)}); f = std::max(f, e); }
                else f = std::max(f, pk) + 2 * w;
            }
            squeaks = int(ev.size());
            if (!ev.empty()) parallelFor(int(x.size()), [&](int c) {
                Stft S(n, H);
                S.analyse(x[size_t(c)]);
                std::vector<double> A(static_cast<size_t>(S.B)), Z(A);
                for (auto& q : ev) {
                    auto level = [&](long long f0, long long f1, std::vector<double>& o) {
                        std::vector<double> r(static_cast<size_t>(S.B), 0.0);
                        int cnt = 0;
                        for (long long f = f0; f < f1; ++f) if (f >= 0 && f < (long long)F) { for (int k = 0; k < S.B; ++k) r[size_t(k)] += std::norm(S.row(size_t(f))[k]); ++cnt; }
                        for (int k = 0; k < S.B; ++k) { double s = 0; int m = 0; for (int j = std::max(0, k - 1); j <= std::min(S.B - 1, k + 1); ++j) { s += r[size_t(j)]; ++m; } o[size_t(k)] = 0.5 * std::log(s / std::max(1, cnt * m) + 1e-16); }
                    };
                    const long long s = (long long)q.first, e = (long long)q.second;
                    level(s - 5, s - 1, A); level(e + 1, e + 5, Z);
                    for (size_t k = 0; k < A.size(); ++k) Z[k] = std::min(Z[k], A[k] + 0.35);  // dopo puo' partire una nota nuova
                    for (long long f = s - 1; f <= e; ++f) {
                        if (f < 0 || f >= (long long)F) continue;
                        const double u = clampd(double(f - s) / double(std::max(1LL, e - s)), 0, 1);
                        for (int k = h0 * 3 / 4; k < S.B; ++k) {
                            const double ramp = clampd((k - h0 * 0.75) / (h0 * 0.25), 0, 1);
                            // prima l'acuto cala da solo: il livello di dopo da solo non basta, si prende il piu' alto dei due vicini
                            const double want = std::exp(A[size_t(k)] * (1 - u) + Z[size_t(k)] * u) * 1.3, m = std::abs(S.row(size_t(f))[k]);
                            const double g = m > want ? std::max(gmin, want / m) : 1.0;
                            S.row(size_t(f))[k] *= float(1 - ramp * (1 - g));
                        }
                    }
                }
                S.synth(x[size_t(c)]);
            });
        }
        if (pickDb > 0.05) {
            const int n = fftSizeFor(fs) / 4, H = n / 4;
            const double gmin = dbToLin(-pickDb), hop = H / fs;
            const int p0 = int(1500.0 * n / fs);
            Stft M(n, H);
            M.analyse(monoOf(x));
            const size_t F = M.F;
            std::vector<double> flux(F, 0.0), e(F, 0.0);
            for (size_t f = 0; f < F; ++f) {
                for (int k = 1; k < M.B; ++k) e[f] += std::norm(M.row(f)[k]);
                if (f >= 2) flux[f] = powToDb(e[f] + 1e-7) - powToDb(e[f - 2] + 1e-7);
            }
            const double loud = powToDb(*std::max_element(e.begin(), e.end()) + 1e-12) - 40;
            std::vector<size_t> at;
            const size_t apart = size_t(0.045 / hop);
            for (size_t f = 3; f + 3 < F; ++f)
                if (flux[f] > 8 - 4 * sens && powToDb(e[std::min(F - 1, f + 2)] + 1e-12) > loud && flux[f] >= flux[f - 1] && flux[f] > flux[f + 1] && (at.empty() || f - at.back() > apart)) at.push_back(f);
            picks = int(at.size());
            if (!at.empty()) parallelFor(int(x.size()), [&](int c) {
                Stft S(n, H);
                S.analyse(x[size_t(c)]);
                const long long w = std::llround(0.022 / hop), s0 = std::llround(0.030 / hop), s1 = std::llround(0.050 / hop);
                for (size_t f : at) {
                    std::vector<double> sus(static_cast<size_t>(S.B), 0.0);
                    int cnt = 0;
                    for (long long j = (long long)f + s0; j <= (long long)f + s1; ++j) if (j < (long long)F) { for (int k = 0; k < S.B; ++k) sus[size_t(k)] += std::norm(S.row(size_t(j))[k]); ++cnt; }
                    if (!cnt) continue;
                    for (long long j = (long long)f - 3; j < (long long)f + w; ++j) {
                        if (j < 0 || j >= (long long)F) continue;
                        const double out = clampd((double(f) + double(w) - double(j)) / (double(w) * 0.4), 0, 1);
                        for (int k = p0 * 2 / 3; k < S.B; ++k) {
                            const double ramp = clampd((k - p0 * 0.667) / (p0 * 0.333), 0, 1) * out;
                            double t = 0; int m = 0;
                            for (int i = std::max(0, k - 1); i <= std::min(S.B - 1, k + 1); ++i) { t += sus[size_t(i)]; ++m; }
                            const double want = 1.2 * std::sqrt(t / (cnt * m)), v = std::abs(S.row(size_t(j))[k]);
                            const double g = v > want ? std::max(gmin, want / v) : 1.0;
                            S.row(size_t(j))[k] *= float(1 - ramp * (1 - g));
                        }
                    }
                }
                S.synth(x[size_t(c)]);
            });
        }
        if (note) {
            std::string s;
            auto add = [&](int v, const char* one, const char* many) { if (!s.empty()) s += ", "; s += v ? std::to_string(v) + " " + (v == 1 ? one : many) : std::string("no ") + many; };
            if (squeakDb > 0.05) add(squeaks, "squeak", "squeaks");
            if (pickDb > 0.05) add(picks, "pick", "picks");
            *note = s;
        }
        return true;
    };
}

// ---------------------------------------------------------------- PITCH CONTOUR
// L'altezza della voce ogni 10 ms (0: non e' una vocale): autocorrelazione normalizzata su 8-12 kHz.
std::vector<double> voicePitch(const std::vector<float>& x, double fs) {
    const int D = std::max(1, int(fs / 11000));
    const double fd = fs / D;
    Biquad l1, l2; l1.setLowpass(fs, 1500, 0.54); l2.setLowpass(fs, 1500, 1.31);
    std::vector<float> y;
    for (size_t i = 0; i < x.size(); ++i) { const double v = l2.process(l1.process(x[i])); if (i % size_t(D) == 0) y.push_back(float(v)); }
    const int W = int(0.032 * fd), lo = int(fd / 520), hi = int(fd / 62);
    const size_t F = size_t(double(x.size()) / fs / 0.010) + 1;
    std::vector<double> out(F, 0.0);
    double peak = 1e-9;
    for (float v : y) peak = std::max(peak, double(std::fabs(v)));
    parallelFor(int(F), [&](int f) {
        const long long c = std::llround(f * 0.010 * fd) - (W + hi) / 2;
        if (c < 0 || c + W + hi + 1 >= (long long)y.size()) return;
        const float* p = &y[size_t(c)];
        double e = 0;
        for (int i = 0; i < W; ++i) e += double(p[i]) * p[i];
        if (std::sqrt(e / W) < 0.01 * peak) return;
        std::vector<double> r(static_cast<size_t>(hi) + 2, 0.0);
        double best = 0;
        for (int t = lo; t <= hi + 1; ++t) {
            double xy = 0, yy = 1e-12;
            for (int i = 0; i < W; ++i) { xy += double(p[i]) * p[i + t]; yy += double(p[i + t]) * p[i + t]; }
            r[size_t(t)] = xy / std::sqrt((e + 1e-12) * yy);
            if (t <= hi) best = std::max(best, r[size_t(t)]);
        }
        if (best < 0.72) return;
        for (int t = lo + 1; t <= hi; ++t)  // il primo massimo quasi alto quanto il piu' alto: niente ottave sotto
            if (r[size_t(t)] > 0.9 * best && r[size_t(t)] >= r[size_t(t) - 1] && r[size_t(t)] > r[size_t(t) + 1]) {
                const double a = r[size_t(t) - 1], b = r[size_t(t)], g = r[size_t(t) + 1];
                out[size_t(f)] = fd / (t + 0.5 * (a - g) / (a - 2 * b + g - 1e-12));
                break;
            }
    });
    for (size_t f = 1; f + 1 < F; ++f) if (out[f] > 0 && !(out[f - 1] > 0) && !(out[f + 1] > 0)) out[f] = 0;
    return out;
}
Processor pitchContour(double startSt, double midSt, double endSt, double range, Note note, Progress progress) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        const double hop = 0.010 * fs;
        const size_t F = size_t(double(x[0].size()) / hop) + 2;
        std::vector<double> st(F, 0.0);  // semitoni da aggiungere, ogni 10 ms
        // curva dolce per tre punti: inizio, meta', fine
        for (size_t f = 0; f < F; ++f) {
            const double u = (double(f) * hop - double(a)) / std::max(1.0, double(b - a));
            if (u < 0 || u > 1) { st[f] = u < 0 ? startSt : endSt; continue; }
            const double q = u < 0.5 ? u * 2 : (u - 0.5) * 2, s = 0.5 - 0.5 * std::cos(kPi * q);
            st[f] = u < 0.5 ? startSt + (midSt - startSt) * s : midSt + (endSt - midSt) * s;
        }
        if (std::fabs(range - 1) > 0.005) {
            const std::vector<double> p = voicePitch(monoOf(x), fs);
            std::vector<double> l;
            for (size_t f = 0; f < p.size(); ++f) if (p[f] > 0 && double(f) * hop >= double(a) && double(f) * hop < double(b)) l.push_back(12 * std::log2(p[f]));
            if (l.size() < 8) { err = "no voice with a clear pitch here: Expression needs one"; return false; }
            const double c = median(l);
            std::vector<double> dev(F, 0.0);
            // fra una vocale e l'altra la curva passa dritta
            long long last = -1;
            for (size_t f = 0; f < F; ++f) {
                if (f >= p.size() || p[f] <= 0) continue;
                const double v = clampd(12 * std::log2(p[f]) - c, -9, 9);
                const size_t from = size_t(last + 1);
                const double v0 = last < 0 ? v : dev[size_t(last)];
                for (size_t k = from; k < f; ++k) dev[k] = v0 + (v - v0) * double(k - from + 1) / double(f - from + 1);
                dev[f] = v; last = (long long)f;
            }
            if (last >= 0) for (size_t k = size_t(last) + 1; k < F; ++k) dev[k] = dev[size_t(last)];
            std::vector<double> sm(F);
            for (size_t f = 0; f < F; ++f) { std::vector<double> w; for (long long k = (long long)f - 2; k <= (long long)f + 2; ++k) if (k >= 0 && k < (long long)F) w.push_back(dev[size_t(k)]); sm[f] = median(w); }
            for (size_t f = 0; f < F; ++f) st[f] += clampd((range - 1) * sm[f], -12, 12);
            say(note, "expression %.0f%%, around %.0f Hz", range * 100, std::exp2(c / 12));
        }
        for (double& s : st) s = std::exp2(clampd(s, -14, 14) / 12);
        auto ratio = [&](double i) { const double u = clampd(i / hop, 0, double(F) - 1.001); const size_t k = size_t(u); return st[k] + (st[k + 1] - st[k]) * (u - double(k)); };
        return timePitchCurve(x, fs, 1, ratio, false, true, progress, err);
    };
}

// ---------------------------------------------------------------- ALIGN
// Quanto questa traccia e' in ritardo sull'altra (campioni, con la frazione) e se una delle due ha la fase rovesciata.
namespace {
struct Lag { double at = 0, sharp = 0; bool flip = false; };
Lag lagBetween(const std::vector<float>& x, const std::vector<float>& r, double fs, size_t s0, size_t s1, double centre, double maxLag) {
    const size_t L = s1 - s0;
    int n = 1;
    while (n < int(std::min<double>(double(2 * L), 4 * maxLag + 4096))) n *= 2;
    n = std::max(n, 16384);
    Fft fft(n);
    std::vector<cplx> X(static_cast<size_t>(n)), R(X), C(static_cast<size_t>(n), cplx(0, 0));
    const int lo = std::max(1, int(80.0 * n / fs)), hi = std::min(n / 2 - 1, int(9000.0 * n / fs));
    const long long shift = std::llround(centre);
    const size_t step = std::max(size_t(n / 4), L / 40);
    for (size_t s = s0; s < s1; s += step) {
        for (int j = 0; j < n; ++j) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * j / n);
            const long long i = (long long)s + j, k = i + shift;
            X[size_t(j)] = k >= 0 && k < (long long)x.size() && i < (long long)s1 + shift * 0 ? x[size_t(k)] * w : 0.0;
            R[size_t(j)] = i < (long long)std::min(s1, r.size()) ? r[size_t(i)] * w : 0.0;
        }
        fft.transform(X.data()); fft.transform(R.data());
        for (int k = lo; k <= hi; ++k) { const cplx c = X[size_t(k)] * std::conj(R[size_t(k)]); C[size_t(k)] += c / std::sqrt(std::abs(c) + 1e-30); }
    }
    for (int k = lo; k <= hi; ++k) C[size_t(k)] /= std::pow(std::abs(C[size_t(k)]) + 1e-30, 0.7);
    for (int k = 1; k < n / 2; ++k) C[size_t(n - k)] = std::conj(C[size_t(k)]);
    fft.inverse(C.data());
    const int M = std::min(n / 2 - 2, int(maxLag));
    auto v = [&](int d) { return C[size_t(d < 0 ? d + n : d)].real(); };
    double best = -1, sum = 0;
    int at = 0;
    for (int d = -M; d <= M; ++d) { const double q = std::fabs(v(d)); sum += q; if (q > best) { best = q; at = d; } }
    Lag o;
    const double b = v(at), a = v(at - 1), c = v(at + 1), den = a - 2 * b + c;
    o.at = double(shift) + at + (std::fabs(den) > 1e-30 ? clampd(0.5 * (a - c) / den, -0.5, 0.5) : 0);
    o.flip = b < 0;
    o.sharp = best / (sum / (2 * M + 1) + 1e-30);
    return o;
}
}  // namespace
Processor alignTo(std::shared_ptr<const Reference> ref, bool follow, double offsetMs, double blockStart, Note note) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string& err) {
        if (!ref || ref->audio.empty() || ref->audio[0].empty()) { err = "choose the other track first"; return false; }
        const size_t L = x[0].size();
        const std::vector<float> r = monoOf(referenceAt(*ref, fs, blockStart, L, 0)), m = monoOf(x);
        const Lag g = lagBetween(m, r, fs, a, b, 0, 1.0 * fs);
        if (g.sharp < 9) { err = "these two tracks have nothing in common here: nothing to line up"; return false; }
        const double extra = offsetMs * 0.001 * fs;
        std::vector<std::pair<double, double>> pts;  // campione, ritardo
        const SincReader rd(1);
        auto lagAt = [&](double i) {
            size_t j = 0;
            while (j + 1 < pts.size() && i > pts[j + 1].first) ++j;
            double d = pts[j].second;
            if (j + 1 < pts.size() && i > pts[j].first) d += (pts[j + 1].second - d) * (i - pts[j].first) / (pts[j + 1].first - pts[j].first);
            return d;
        };
        bool straight = false;
        // la seconda volta si misura sulla traccia gia' raddrizzata: dentro la finestra il ritardo non cambia piu' e il picco e' netto
        for (int pass = 0; follow && pass < 2; ++pass) {
            std::vector<float> z = m;
            if (pass) for (size_t i = 0; i < L; ++i) z[i] = float(rd.at(m, double(i) + lagAt(double(i))));
            const double mid = pass ? 0 : g.at;
            const size_t W = size_t(3 * fs), H = size_t(0.75 * fs);
            std::vector<double> at, lag;
            for (size_t s = a; s + W / 2 < b; s += H) {
                const size_t e = std::min(b, s + W);
                const Lag q = lagBetween(z, r, fs, s, e, mid, (pass ? 0.003 : 0.030) * fs);
                if (q.sharp <= 9 || q.flip != g.flip) continue;
                double w = 1e-12, t = 0;  // il ritardo misurato vale dove nella finestra c'e' suono, non nel suo centro
                for (size_t i = s; i < e; i += 8) { const double v = double(r[i]) * r[i]; w += v; t += v * double(i); }
                at.push_back(t / w); lag.push_back(q.at + (pass ? lagAt(t / w) : 0));
            }
            if (at.empty()) break;
            pts.clear();
            for (size_t i = 0; i < at.size(); ++i) {
                std::vector<double> w;
                for (size_t k = i - std::min<size_t>(i, 1); k <= std::min(at.size() - 1, i + 1); ++k) w.push_back(lag[k]);
                std::sort(w.begin(), w.end());
                if (pts.empty() || at[i] > pts.back().first + 1) pts.push_back({at[i], w.size() == 2 ? 0.5 * (w[0] + w[1]) : w[w.size() / 2]});
            }
            // due orologi diversi: la deriva e' una retta, che si prolunga anche ai bordi dove non si e' potuto misurare
            if (pts.size() >= 4) {
                double mx = 0, my = 0, xx = 0, xy = 0, worst = 0;
                for (auto& p : pts) { mx += p.first; my += p.second; }
                mx /= double(pts.size()); my /= double(pts.size());
                for (auto& p : pts) { xx += (p.first - mx) * (p.first - mx); xy += (p.first - mx) * (p.second - my); }
                const double k = xy / std::max(1e-9, xx);
                for (auto& p : pts) worst = std::max(worst, std::fabs(my + k * (p.first - mx) - p.second));
                straight = worst < (pass ? 0.00006 : 0.00015) * fs;
                if (straight) pts = {{double(a), my + k * (double(a) - mx)}, {double(b), my + k * (double(b) - mx)}};
            }
        }
        if (pts.empty()) pts.push_back({0.0, g.at});
        const float sg = g.flip ? -1.f : 1.f;
        const Block y = x;
        parallelFor(int(x.size()), [&](int c) {
            for (size_t i = 0; i < L; ++i) {
                const double d = lagAt(double(i));
                x[size_t(c)][i] = sg * float(rd.at(y[size_t(c)], double(i) + d - extra));
            }
        });
        double lo = 1e9, hi = -1e9;
        for (auto& p : pts) { lo = std::min(lo, p.second); hi = std::max(hi, p.second); }
        say(note, g.at >= 0 ? "it was %.2f ms late" : "it was %.2f ms early", std::fabs(0.5 * (lo + hi)) * 1000 / fs);
        if (note && hi - lo > 0.0002 * fs) { char t[40]; std::snprintf(t, sizeof t, ", drifting %.1f ms", (hi - lo) * 1000 / fs); *note += t; }
        if (note && g.flip) *note += ", polarity turned";
        return true;
    };
}

// ---------------------------------------------------------------- EQ, CHANNELS, SIGNAL
// EQ a fase lineare: solo guadagni per bin, calcolati dalle curve dei filtri analogici
double equalizerDb(const EqCurve& e, double f) {
    double d = 0;
    auto shelf = [](double f, double f0, double g, bool low) { const double r = std::pow(low ? f / f0 : f0 / f, 2.0); return g / (1 + r * r * 0.7 + r * 0.6); };
    if (e.lowCut > 20.5) d -= 10 * std::log10(1 + std::pow(e.lowCut / std::max(1.0, f), 8));
    if (e.highCut < 19900) d -= 10 * std::log10(1 + std::pow(f / e.highCut, 8));
    f = std::max(1.0, f);
    d += shelf(f, e.lowHz, e.lowDb, true) + shelf(f, e.highHz, e.highDb, false);
    const double o = std::log2(f / e.midHz) / std::max(0.05, e.midOct);
    d += e.midDb * std::exp(-2.77 * o * o);
    return d;
}
Processor equalizer(const EqCurve& e) {
    return [e](Block& x, double fs, size_t, size_t, std::string&) {
        const int n = fftSizeFor(fs) * 4;
        std::vector<double> g(static_cast<size_t>(n / 2 + 1));
        for (int k = 0; k <= n / 2; ++k) g[size_t(k)] = dbToLin(std::max(-90.0, equalizerDb(e, k * fs / n)));
        parallelFor(int(x.size()), [&](int c) { stftEach(x[size_t(c)], n, [&](cplx* X, int B) { for (int k = 0; k < B; ++k) X[k] *= g[size_t(k)]; }); });
        return true;
    };
}
Processor channels(int mode, double width, double balanceDb) {
    return [=](Block& x, double, size_t, size_t, std::string& err) {
        if (x.size() != 2) { err = "this module needs a stereo file"; return false; }
        const double gl = balanceDb > 0 ? dbToLin(-balanceDb) : 1, gr = balanceDb < 0 ? dbToLin(balanceDb) : 1;
        for (size_t i = 0; i < x[0].size(); ++i) {
            const double l = x[0][i], r = x[1][i];
            double L = l, R = r;
            switch (mode) {
                case kChWidth: { const double m = 0.5 * (l + r), s = 0.5 * (l - r) * width; L = (m + s) * gl; R = (m - s) * gr; break; }
                case kChSwap: L = r; R = l; break;
                case kChLeft: R = l; break;
                case kChRight: L = r; break;
                case kChMidSide: L = 0.5 * (l + r); R = 0.5 * (l - r); break;  // due volte torna com'era, a meta' volume per parte
                default: break;
            }
            x[0][i] = float(L); x[1][i] = float(R);
        }
        return true;
    };
}
Processor signal(int kind, double hz, double levelDb, bool add, unsigned seed) {
    return [=](Block& x, double fs, size_t a, size_t b, std::string&) {
        const double g = dbToLin(levelDb);
        const size_t len = b - a;
        std::vector<float> s(len);
        if (kind == kSigNoise) {  // rosa (Kellet), al livello RMS richiesto
            std::mt19937 rng(seed);
            std::normal_distribution<double> nd;
            double p0 = 0, p1 = 0, p2 = 0, e = 0;
            for (size_t i = 0; i < len; ++i) {
                const double w = nd(rng);
                p0 = 0.99765 * p0 + w * 0.0990460; p1 = 0.96300 * p1 + w * 0.2965164; p2 = 0.57000 * p2 + w * 1.0526913;
                s[i] = float(p0 + p1 + p2 + w * 0.1848); e += double(s[i]) * s[i];
            }
            const double k = g / std::sqrt(e / double(std::max<size_t>(1, len)) + 1e-30);
            for (float& v : s) v = float(v * k);
        } else if (kind == kSigSweep) {  // logaritmico da 20 Hz a 20 kHz
            const double f0 = 20, f1 = std::min(20000.0, 0.45 * fs), T = double(len) / fs, R = std::log(f1 / f0);
            for (size_t i = 0; i < len; ++i) s[i] = float(g * std::sin(2 * kPi * f0 * T / R * (std::exp(double(i) / fs / T * R) - 1)));
        } else for (size_t i = 0; i < len; ++i) s[i] = float(g * std::sin(2 * kPi * hz * double(i) / fs));
        for (auto& c : x) for (size_t i = 0; i < len; ++i) c[a + i] = (add ? c[a + i] : 0.f) + s[i];
        return true;
    };
}

// ---------------------------------------------------------------- FIND SIMILAR
// Il suono selezionato come disegno tempo x frequenza (24 bande, in dB, con un po' di quello che c'e' intorno) fatto
// scorrere su tutto il file: somiglianza normalizzata, quindi conta la forma e non il volume.
std::vector<std::pair<double, double>> findSimilar(const Document& d, const Selection& sel, double sens, std::string& err, Progress progress) {
    std::vector<std::pair<double, double>> out;
    const double fs = d.fs();
    double t0 = sel.t0, t1 = sel.t1, f0 = sel.f0, f1 = sel.f1;
    if (!sel.shapes.empty()) {
        t0 = f0 = 1e30; t1 = f1 = -1;
        for (auto& sh : sel.shapes) for (auto& p : sh) { t0 = std::min(t0, p.first); t1 = std::max(t1, p.first); f0 = std::min(f0, p.second); f1 = std::max(f1, p.second); }
    }
    t0 = std::max(0.0, t0); t1 = std::min(double(d.frames()) / fs, t1);
    if (t1 - t0 < 0.002) { err = "select one example of the sound first"; return out; }
    if (t1 - t0 > 5) { err = "the example is too long: select up to 5 seconds"; return out; }
    const bool brief = t1 - t0 < 0.060;
    const int n = brief ? fftSizeFor(fs) / 4 : fftSizeFor(fs), H = brief ? n / 4 : std::max(n / 4, int((t1 - t0) * fs / 300));
    constexpr int K = 16;
    const double lo = std::max(f1 > f0 ? f0 : 0.0, 1.5 * fs / n), hi = std::min(f1 > f0 ? f1 : 1e9, std::min(16000.0, 0.45 * fs));
    if (hi <= lo * 1.02) { err = "the selection has too few frequencies to compare"; return out; }
    std::vector<double> edge(K + 1);
    for (int b = 0; b <= K; ++b) edge[size_t(b)] = lo * std::pow(hi / lo, double(b) / K) * n / fs;
    const size_t N = d.frames(), F = N / size_t(H) + 1;
    std::vector<float> E(F * K);
    const std::vector<float> m = monoOf(d.audio());
    const std::vector<double> w = rootHann(n);
    const int chunks = int(F / 512) + 1;
    std::atomic<int> done{0};
    std::atomic<bool> stop{false};
    parallelFor(chunks, [&](int c) {
        if (stop.load()) return;
        RealFft fft(n);
        std::vector<double> buf(static_cast<size_t>(n));
        std::vector<cplx> X(static_cast<size_t>(n / 2 + 1));
        for (size_t f = size_t(c) * 512; f < std::min(F, size_t(c + 1) * 512); ++f) {
            fotogramma(m, (long long)f * H - n / 2, w, buf);
            for (int j = 0; j < n; ++j) buf[size_t(j)] *= w[size_t(j)];
            fft.forward(buf.data(), X.data());
            for (int b = 0; b < K; ++b) {
                const int k0 = int(edge[size_t(b)]), k1 = std::max(k0 + 1, int(edge[size_t(b) + 1]));
                double s = 0;
                for (int k = k0; k < k1 && k <= n / 2; ++k) s += std::norm(X[size_t(k)]);
                E[f * K + size_t(b)] = float(powToDb(s / (k1 - k0) / n + 1e-10));
            }
        }
        done.fetch_add(1);
    });
    if (progress && !progress(0.4)) { err = "cancelled"; return out; }
    const long long core = std::max(1LL, std::llround((t1 - t0) * fs / H)), side = std::clamp(core / 6, 2LL, 8LL), T = core + 2 * side;
    const long long q0 = std::llround(t0 * fs / H) - side;
    auto cell = [&](long long f, int b) { return double(E[size_t(std::clamp(f, 0LL, (long long)F - 1)) * K + size_t(b)]); };
    std::vector<double> t(static_cast<size_t>(T) * K);
    double tm = 0, te = 0, tp = -200;
    for (long long i = 0; i < T; ++i) for (int b = 0; b < K; ++b) { const double v = cell(q0 + i, b); t[size_t(i * K + b)] = v; tm += v; if (i >= side && i < side + core) tp = std::max(tp, v); }
    tm /= double(T * K);
    for (double& v : t) { v -= tm; te += v * v; }
    if (te < 1e-6) { err = "there is nothing to recognise in the selection"; return out; }
    std::vector<float> score(F, -1.f);
    parallelFor(chunks, [&](int c) {
        if (stop.load()) return;
        for (size_t f = size_t(c) * 512; f < std::min(F, size_t(c + 1) * 512); ++f) {
            const long long a = (long long)f - side;
            double s = 0, e = 0, x = 0, pk = -200;
            // prima il volume: un posto molto piu' debole dell'esempio non e' quel suono
            for (long long i = side; i < side + core; i += std::max(1LL, core / 12)) for (int b = 0; b < K; b += 2) pk = std::max(pk, cell(a + i, b));
            if (pk < tp - 24) continue;
            for (long long i = 0; i < T; ++i) for (int b = 0; b < K; ++b) { const double v = cell(a + i, b); s += v; e += v * v; x += v * t[size_t(i * K + b)]; }
            e -= s * s / double(T * K);
            score[f] = float(e > 1e-6 ? x / std::sqrt(e * te) : -1);
        }
    });
    if (progress && !progress(0.95)) { err = "cancelled"; return out; }
    const double thr = 0.92 - 0.42 * sens;
    std::vector<size_t> idx;
    for (size_t f = 1; f + 1 < F; ++f) if (score[f] >= thr && score[f] >= score[f - 1] && score[f] > score[f + 1]) idx.push_back(f);
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return score[a] > score[b]; });
    std::vector<long long> kept{q0 + side};
    for (size_t f : idx) {
        bool ok = true;
        for (long long k : kept) if (std::llabs(k - (long long)f) < std::max(2LL, core * 7 / 10)) { ok = false; break; }
        if (ok) kept.push_back((long long)f);
        if (kept.size() > 500) break;
    }
    const double own = t0 * fs / H - double(q0 + side);  // resto dell'arrotondamento: i bordi cadono come nell'esempio
    for (size_t i = 1; i < kept.size(); ++i) {
        const double s = (double(kept[i]) + own) * H / fs;
        if (s >= 0 && s + (t1 - t0) <= double(N) / fs) out.push_back({s - t0, double(score[size_t(kept[i])])});
    }
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace edit
}  // namespace restauro
