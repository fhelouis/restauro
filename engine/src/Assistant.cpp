// FCP RESTAURO - ASSISTENTE (vedi Assistant.h)
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "restauro/Assistant.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

#include "restauro/Modules.h"
#include "restauro/Yamnet.h"

namespace restauro {
namespace Assistant {

const char* intentKey(int i) {
    static const char* k[kNumIntents] = {"auto", "dialogue", "vocals", "music", "archive"};
    return k[i >= 0 && i < kNumIntents ? i : 0];
}

namespace {

double dbp(double p) { return p > 1e-30 ? 10.0 * std::log10(p) : -300.0; }
double pct(std::vector<double> v, double q) {
    if (v.empty()) return 0;
    const size_t k = std::min(v.size() - 1, size_t(std::max(0.0, q) * double(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + long(k), v.end());
    return v[k];
}

// Spettri a breve termine con la stessa finestra e la stessa scala dello stadio spettrale del motore
struct Stft {
    int N = 2048, H = 512, B = 1025;
    double fs = 48000;
    std::vector<std::vector<float>> P;  // fotogrammi x bin (potenza per bin, il rumore bianco s^2 vale s^2)
    std::vector<double> L;              // livello 60 Hz - 16 kHz (dBFS)
    int bin(double f) const { return std::clamp(int(std::lround(f * N / fs)), 1, B - 1); }
    double band(size_t t, double f0, double f1) const {
        double s = 0;
        for (int k = bin(f0); k <= bin(f1); ++k) s += P[t][size_t(k)];
        return s;
    }
};

Stft stft(const std::vector<float>& x, double fs) {
    Stft S;
    S.fs = fs;
    S.N = fs >= 176400 ? 8192 : fs >= 88200 ? 4096 : 2048;
    S.H = S.N / 4;
    S.B = S.N / 2 + 1;
    RealFft f(S.N);
    std::vector<double> w(static_cast<size_t>(S.N)), buf(size_t(S.N));
    std::vector<cplx> X(static_cast<size_t>(S.B));
    for (int i = 0; i < S.N; ++i) w[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * i / S.N));
    const double norm = 2.0 / S.N;
    const int k0 = S.bin(60), k1 = S.bin(std::min(16000.0, 0.48 * fs));
    for (size_t st = 0; st + size_t(S.N) <= x.size(); st += size_t(S.H)) {
        for (int i = 0; i < S.N; ++i) buf[size_t(i)] = x[st + size_t(i)] * w[size_t(i)];
        f.forward(buf.data(), X.data());
        std::vector<float> p(static_cast<size_t>(S.B));
        double all = 0;
        for (int k = 0; k < S.B; ++k) {
            p[size_t(k)] = float(norm * std::norm(X[size_t(k)]));
            if (k >= k0 && k <= k1) all += p[size_t(k)];
        }
        S.P.push_back(std::move(p));
        S.L.push_back(dbp(all * norm));
    }
    return S;
}

// ottave 125 Hz - 8 kHz per misurare quanto la catena toglie al suono pieno
constexpr int kOct = 7;
const double kOctF[kOct] = {125, 250, 500, 1000, 2000, 4000, 8000};
void octaves(const Stft& S, const std::vector<size_t>& frames, double* e) {
    for (int b = 0; b < kOct; ++b) {
        const int a = S.bin(kOctF[b] / 1.414), z = S.bin(std::min(kOctF[b] * 1.414, 0.48 * S.fs));
        double s = 0;
        for (size_t t : frames)
            if (t < S.P.size())
                for (int k = a; k <= z; ++k) s += S.P[t][size_t(k)];
        e[b] = s;
    }
}

struct Hum {
    bool found = false;
    double f0 = 50, maxProm = 0, db = -300;
    int harm = 0;
};

// Ronzio: spettro di Welch con ~0,7 Hz di risoluzione; armoniche di 50 o 60 Hz che sporgono sul vicinato in tutti
// i segmenti (una nota musicale non resta ferma su 50 x k per tutta la cattura).
Hum findHum(const std::vector<float>& x, double fs) {
    Hum h;
    int Nw = 1;
    while (Nw < int(fs * 1.3)) Nw <<= 1;
    while (Nw > 4096 && size_t(Nw) * 2 > x.size()) Nw >>= 1;
    if (x.size() < size_t(Nw)) return h;
    const int B = Nw / 2 + 1;
    RealFft f(Nw);
    std::vector<double> w(static_cast<size_t>(Nw)), buf(static_cast<size_t>(Nw));
    std::vector<cplx> X(static_cast<size_t>(B));
    for (int i = 0; i < Nw; ++i) w[size_t(i)] = 0.5 - 0.5 * std::cos(2 * kPi * i / Nw);
    std::vector<std::vector<float>> seg;
    std::vector<double> avg(size_t(B), 0.0);
    for (size_t st = 0; st + size_t(Nw) <= x.size(); st += size_t(Nw / 2)) {
        for (int i = 0; i < Nw; ++i) buf[size_t(i)] = x[st + size_t(i)] * w[size_t(i)];
        f.forward(buf.data(), X.data());
        std::vector<float> p(static_cast<size_t>(B));
        for (int k = 0; k < B; ++k) { p[size_t(k)] = float(std::norm(X[size_t(k)])); avg[size_t(k)] += p[size_t(k)]; }
        seg.push_back(std::move(p));
    }
    for (auto& v : avg) v /= double(seg.size());
    const double bw = fs / Nw;
    auto prom = [&](const auto& P, double fc, int* peakBin) {
        const int c0 = std::max(1, int(std::floor((fc - 1.2) / bw))), c1 = std::min(B - 2, int(std::ceil((fc + 1.2) / bw)));
        int pk = c0;
        for (int k = c0; k <= c1; ++k) if (P[size_t(k)] > P[size_t(pk)]) pk = k;
        std::vector<double> ref;
        for (int k = int((fc - 14) / bw); k <= int((fc + 14) / bw); ++k) {
            if (k < 1 || k >= B) continue;
            const double fk = k * bw;
            if (std::fabs(fk - fc) >= 3) ref.push_back(P[size_t(k)]);
        }
        if (peakBin) *peakBin = pk;
        const double r = pct(ref, 0.5);
        return r > 0 ? dbp(double(P[size_t(pk)]) / r) : 0.0;
    };
    double best = 0, bestScore = 0;
    for (double base : {50.0, 60.0}) {
        double score = 0;
        for (int k = 1; k <= 24 && k * base < std::min(4000.0, 0.45 * fs); ++k) score += std::max(0.0, prom(avg, k * base, nullptr) - 6);
        if (score > bestScore) { bestScore = score; best = base; }
    }
    if (best == 0) return h;
    std::vector<double> pr;
    int strong = 0, last = 0;
    double num = 0, den = 0, pw = 0;
    const double A = 3.0 / Nw;  // potenza di un seno dal picco (finestra di Hann)
    for (int k = 1; k <= 32 && k * best < 0.45 * fs; ++k) {
        int pk = 0;
        const double p = prom(avg, k * best, &pk);
        pr.push_back(p);
        if (p > 6) last = k;
        if (p > 10) {
            ++strong;
            // frequenza fine: interpolazione parabolica sul logaritmo del picco
            const double a = std::log(avg[size_t(pk - 1)] + 1e-30), b = std::log(avg[size_t(pk)] + 1e-30), c = std::log(avg[size_t(pk + 1)] + 1e-30);
            const double d = (a - 2 * b + c) != 0 ? 0.5 * (a - c) / (a - 2 * b + c) : 0;
            const double fk = (pk + std::clamp(d, -0.5, 0.5)) * bw;
            num += p * k * (fk / k);
            den += p * k;
            pw += A * avg[size_t(pk)];
        }
        h.maxProm = std::max(h.maxProm, p);
    }
    const bool present = strong >= 2 || (pr.size() > 0 && pr[0] > 15) || (pr.size() > 1 && pr[1] > 15);
    if (!present || den <= 0) return h;
    // fermo in tutti i segmenti: le due armoniche piu' forti sporgono in almeno il 60 % dei segmenti
    std::vector<int> order(pr.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return pr[size_t(a)] > pr[size_t(b)]; });
    int ok = 0;
    for (int q = 0; q < 2 && q < int(order.size()); ++q) {
        int hits = 0;
        for (const auto& s : seg) hits += prom(s, (order[size_t(q)] + 1) * best, nullptr) > 6 ? 1 : 0;
        if (hits >= int(0.6 * double(seg.size()) + 0.5)) ++ok;
    }
    if (ok < 2 && !(pr[size_t(order[0])] > 20 && ok >= 1)) return h;
    h.found = true;
    h.f0 = std::clamp(num / den, best - 1.0, best + 1.0);
    h.harm = std::clamp(std::max(last + 1, 6), 2, 32);  // le armoniche alte spesso sono coperte dalla voce ma ci sono
    h.db = dbp(pw);
    return h;
}

constexpr double kMinBias = 5.93;  // rumore bianco a -44 dBFS stimato a -44,0

struct Eval {
    double quietDrop = 0, meanLoss = 0, maxLoss = 0;
};

}  // namespace

Report analyse(const Request& rq) {
    Report r;
    auto step = [&](double p) { return !rq.progress || rq.progress(p); };
    const double fs = rq.fs > 0 ? rq.fs : 48000;
    if (rq.audio.empty() || rq.audio[0].size() < size_t(fs * 2)) { r.error = "too short"; return r; }
    const size_t n = rq.audio[0].size();
    const int nch = int(rq.audio.size());
    r.seconds = double(n) / fs;
    std::vector<float> mono(n, 0.f);
    for (const auto& c : rq.audio)
        for (size_t i = 0; i < n && i < c.size(); ++i) mono[i] += c[i] / float(nch);
    const int st = std::clamp(rq.strength, 0, 2);
    if (!step(0.02)) { r.error = "cancelled"; return r; }

    // ---------------------------------------------------------------- 1. cosa suona
    double crackleCls = 0, humCls = 0, reverbCls = 0, staticCls = 0, rapCls = 0;
    if (rq.yamnet && rq.yamnet->ok()) {
        AudioBuffer ab;
        ab.sampleRate = fs;
        ab.l = mono; ab.r = mono;
        const Yamnet::Result res = rq.yamnet->classify(ab, 40, 0);
        if (res.patches > 0) {
            r.neural = true;
            auto sc = [&](std::initializer_list<const char*> names) {
                double m = 0;
                for (const char* nm : names) { const int i = rq.yamnet->index(nm); if (i >= 0) m = std::max(m, double(res.mean[size_t(i)])); }
                return m;
            };
            r.speech = sc({"Speech", "Conversation", "Narration, monologue", "Child speech, kid speaking", "Whispering"});
            r.singing = sc({"Singing", "Choir", "Rapping", "Humming"});
            r.music = sc({"Music"});
            rapCls = sc({"Rapping", "Hip hop music"});
            crackleCls = sc({"Crackle", "Scratch"});
            staticCls = sc({"Static", "White noise", "Pink noise", "Hiss", "Noise"});
            humCls = sc({"Hum", "Mains hum", "Buzz"});
            reverbCls = sc({"Reverberation", "Echo", "Inside, large room or hall"});
            std::vector<int> idx(static_cast<size_t>(Yamnet::kClasses));
            std::iota(idx.begin(), idx.end(), 0);
            std::partial_sort(idx.begin(), idx.begin() + 6, idx.end(), [&](int a, int b) { return res.mean[size_t(a)] > res.mean[size_t(b)]; });
            for (int q = 0; q < 6; ++q) r.classes.push_back({rq.yamnet->names()[size_t(idx[size_t(q)])], res.mean[size_t(idx[size_t(q)])]});
        }
    }
    if (!step(0.15)) { r.error = "cancelled"; return r; }

    // vento sulla voce: YAMNet lo sente poco, ma si misura quanto toglierebbe DE-WIND (da una voce pulita non toglie niente).
    // Se c'e', tutto il resto si misura senza vento: se no sembrerebbe rumore, scoppi di p e bassi della voce.
    bool wind = false;
    const double windRed[3] = {18, 24, 30};
    if (rq.intent == kDialogue || rq.intent == kVocals || (rq.intent <= kAuto && r.speech >= 0.3 && r.music < 0.1)) {
        Params w;
        w[pWindOn] = 1;
        w[pWindRed] = windRed[st];
        std::vector<std::vector<float>> b{mono};
        render(b, fs, w, layoutFor(1), nullptr, 1024);
        double in = 0, rem = 0;
        for (size_t i = 0; i < n; ++i) { const double d = double(mono[i]) - b[0][i]; in += double(mono[i]) * mono[i]; rem += d * d; }
        r.windDb = in > 1e-9 ? std::max(-120.0, dbp(rem) - dbp(in)) : -120;
        wind = r.windDb > -18;
        if (wind) mono = std::move(b[0]);
    }

    // ---------------------------------------------------------------- 2. misure
    const Stft S = stft(mono, fs);
    const size_t T = S.P.size();
    if (T < 20) { r.error = "too short"; return r; }
    r.signalDb = pct(S.L, 0.95);
    const double p10 = pct(S.L, 0.10);
    // rumore: dalle pause se ci sono (S - 20 dB), altrimenti dal minimo di ogni bin (media 5 fotogrammi x 3 bin) su tutta
    // la cattura, corretto per lo scarto del minimo (misurato su rumore bianco)
    std::vector<size_t> quiet, loud;
    const double loudThr = pct(S.L, 0.70);
    for (size_t t = 0; t < T; ++t) {
        if (S.L[t] <= p10) quiet.push_back(t);
        if (S.L[t] >= loudThr) loud.push_back(t);
    }
    const bool pauses = p10 < r.signalDb - 20 && double(quiet.size()) * S.H / fs >= 0.3;
    std::vector<double> prof(size_t(S.B), 0.0);
    if (pauses) {
        for (size_t t : quiet)
            for (int k = 0; k < S.B; ++k) prof[size_t(k)] += S.P[t][size_t(k)];
        for (auto& v : prof) v /= double(quiet.size());
    } else {
        std::vector<double> col(T);
        for (int k = 0; k < S.B; ++k) {
            for (size_t t = 0; t < T; ++t) {
                double s = 0;
                int c = 0;
                for (size_t u = (t >= 2 ? t - 2 : 0); u <= std::min(T - 1, t + 2); ++u)
                    for (int j = std::max(0, k - 1); j <= std::min(S.B - 1, k + 1); ++j) { s += S.P[u][size_t(j)]; ++c; }
                col[t] = s / c;
            }
            prof[size_t(k)] = kMinBias * *std::min_element(col.begin(), col.end());
        }
    }
    double ntot = 0;
    for (double v : prof) ntot += v;
    r.noiseDb = dbp(ntot * 2.0 / S.N);
    r.snrDb = r.signalDb - r.noiseDb;
    r.profile.fs = fs;
    r.profile.n = S.N;
    r.profile.db.resize(size_t(S.B));
    for (int k = 0; k < S.B; ++k) r.profile.db[size_t(k)] = float(dbp(prof[size_t(k)]));
    if (!step(0.25)) { r.error = "cancelled"; return r; }

    // creste tagliate: almeno 3 campioni fermi alla stessa altezza vicino al picco del canale
    long long clipSamples = 0, clipRuns = 0;
    double ceilDb = 0;
    for (const auto& c : rq.audio) {
        double pk = 0;
        for (float v : c) pk = std::max(pk, double(std::fabs(v)));
        if (pk <= 1e-6) continue;
        long long runs = 0, smp = 0;
        size_t i = 1;
        while (i < c.size()) {
            if (std::fabs(c[i]) >= 0.98 * pk && std::fabs(double(c[i]) - c[i - 1]) <= 1e-6 * pk) {
                size_t j = i;
                while (j + 1 < c.size() && std::fabs(double(c[j + 1]) - c[j]) <= 1e-6 * pk) ++j;
                if (j - i + 2 >= 3) { ++runs; smp += long(j - i + 2); }
                i = j + 1;
            } else ++i;
        }
        if (runs > clipRuns) { clipRuns = runs; ceilDb = 20 * std::log10(pk); }
        clipSamples += smp;
    }
    r.clipPct = 100.0 * double(clipSamples) / (double(n) * nch);
    const bool clipFound = double(clipRuns) / r.seconds >= 1.0 && r.clipPct >= 0.005;

    // click e grani: lo stadio di riparazione in sola misura
    {
        Repair rep;
        rep.prepare(fs, 1);
        Params p;
        // sensibilita' bassa: i difetti veri sono forti; a 50 un materiale pulito da' gia' ~1 click e ~30 grani al secondo
        p[pClickOn] = 1; p[pClickSens] = 25; p[pCrackOn] = 1; p[pCrackSens] = 20;
        p[pClickWidth] = 1.0;
        rep.setParams(p);
        std::vector<double> buf(mono.begin(), mono.end());
        double* ptr[1];
        for (size_t pos = 0; pos < n; pos += 4096) {
            ptr[0] = buf.data() + pos;
            rep.process(ptr, int(std::min<size_t>(4096, n - pos)));
        }
        r.clicksPerSec = double(rep.count(mClick)) / r.seconds;
        r.cracklesPerSec = double(rep.count(mCrackle)) / r.seconds;
    }
    if (!step(0.4)) { r.error = "cancelled"; return r; }
    const Hum hum = findHum(mono, fs);
    r.humHz = hum.found ? hum.f0 : 0;
    r.humDb = hum.db;
    if (!step(0.5)) { r.error = "cancelled"; return r; }

    // riverbero: pendenza dei decadimenti liberi nella banda 300 Hz - 4 kHz (il 30 % piu' lento dei veloci)
    {
        std::vector<double> Lb(T);
        double nb = 0;
        for (int k = S.bin(300); k <= S.bin(4000); ++k) nb += prof[size_t(k)];
        const double nbDb = dbp(nb * 2.0 / S.N);
        for (size_t t = 0; t < T; ++t) Lb[t] = dbp(S.band(t, 300, 4000) * 2.0 / S.N);
        std::vector<double> rts;
        const double fr = double(S.H) / fs;
        for (size_t t = 3; t + 3 < T; ++t) {
            bool mx = Lb[t] > nbDb + 25;
            for (size_t u = t - 3; u <= t + 3 && mx; ++u) if (Lb[u] > Lb[t]) mx = false;
            if (!mx) continue;
            size_t j = t;
            while (j + 1 < T && Lb[j + 1] < Lb[j] + 1.0 && Lb[j + 1] > nbDb + 8) ++j;
            if (j - t >= 8 && Lb[t] - Lb[j] >= 15) {
                // retta dei minimi quadrati da t+2 a j
                double sx = 0, sy = 0, sxx = 0, sxy = 0;
                int m = 0;
                for (size_t u = t + 2; u <= j; ++u) { const double xx = double(u - t) * fr; sx += xx; sy += Lb[u]; sxx += xx * xx; sxy += xx * Lb[u]; ++m; }
                const double den = m * sxx - sx * sx;
                if (den > 0) {
                    const double slope = (m * sxy - sx * sy) / den;
                    if (slope < -1) { const double rt = -60.0 / slope; if (rt > 0.05 && rt < 12) rts.push_back(rt); }
                }
            }
            t = j;
        }
        r.rt60 = rts.size() >= 4 ? pct(rts, 0.3) : 0;
    }
    // esse: quanto la banda alta sporge sul corpo nei fotogrammi forti (95 percentile)
    {
        std::vector<double> ex;
        for (size_t t = 0; t < T; ++t)
            if (S.L[t] > r.signalDb - 30) ex.push_back(dbp(S.band(t, 4500, std::min(16000.0, 0.45 * fs))) - dbp(S.band(t, 200, 3000)));
        r.essDb = ex.empty() ? -30 : pct(ex, 0.95);
    }
    // scoppi e respiri: lo stadio spettrale in sola misura
    {
        std::vector<std::vector<float>> b{mono};
        Params p;
        p[pPlosOn] = 1; p[pBreathOn] = 1; p[pMouthOn] = 1;
        // TONE a 100 %: le correzioni che misura sono quanto la voce si scosta dall'equilibrio naturale
        p[pToneOn] = 1; p[pToneLows] = 100; p[pToneHighs] = 100; p[pToneBoom] = 100;
        Meters m;
        render(b, fs, p, layoutFor(1), nullptr, 1024, &m);
        r.plosPerMin = double(m.events[mPlosive]) * 60.0 / r.seconds;
        r.breathPerMin = double(m.events[mBreath]) * 60.0 / r.seconds;
        r.mouthPerSec = double(m.events[mMouth]) / r.seconds;
        r.lowsDb = m.lowsDb;
        r.highsDb = m.highsDb;
        r.bandHz = m.bandHz;
        r.voiceHz = m.voiceHz;
    }
    // volume della voce secondo per secondo (solo i secondi con voce): quanto va su e giu' (90 - 10 percentile)
    {
        std::vector<double> sec;
        const size_t per = std::max<size_t>(1, size_t(fs / S.H));
        for (size_t t0 = 0; t0 + per <= T; t0 += per) {
            double e = 0; size_t n = 0;
            for (size_t t = t0; t < t0 + per; ++t)
                if (S.L[t] > r.signalDb - 25) { e += std::pow(10.0, S.L[t] / 10.0); ++n; }
            if (n > per / 4) sec.push_back(dbp(e / double(n)));
        }
        r.spreadDb = sec.size() >= 3 ? pct(sec, 0.9) - pct(sec, 0.1) : 0;
        size_t gaps = 0;
        for (double l : S.L) gaps += l < r.signalDb - 25 ? 1 : 0;
        r.gapPct = 100.0 * double(gaps) / double(std::max<size_t>(T, 1));
    }
    if (!step(0.6)) { r.error = "cancelled"; return r; }

    // ---------------------------------------------------------------- 3. scopo e catena
    int intent = rq.intent;
    if (intent <= kAuto || intent >= kNumIntents) {
        if (r.neural) {
            const double rap = rapCls;
            if (crackleCls > 0.08 || (r.cracklesPerSec > 150 && r.clicksPerSec > 2)) intent = kArchive;
            else if (r.music >= 0.4 && r.singing < 0.3) intent = kMusic;  // un mix con la voce dentro e' musica
            else if (r.speech >= 0.3 && r.singing < 0.25 && rap < 0.02 && r.music < 0.1) intent = kDialogue;
            else if (r.singing >= 0.15 || rap >= 0.02 || (r.speech >= 0.2 && r.music >= 0.1)) intent = kVocals;
            else if (r.music >= 0.2) intent = kMusic;
            else intent = r.speech > 0.15 ? kDialogue : kMusic;
        } else {
            size_t gaps = 0;
            for (double l : S.L) gaps += l < r.signalDb - 25 ? 1 : 0;
            const double gf = double(gaps) / double(T);
            intent = r.cracklesPerSec > 150 && r.clicksPerSec > 2 ? kArchive : gf > 0.12 ? kDialogue : kMusic;
        }
    }
    r.intent = intent;
    const bool voice = intent == kDialogue || intent == kVocals;
    Params p;
    if (clipFound) {
        p[pClipOn] = 1;
        p[pClipLevel] = std::clamp(ceilDb - 0.1, -24.0, 0.0);
        if (ceilDb > -1.0) p[pOutput] = -1.5;  // le creste ricostruite salgono sopra il taglio
    }
    const double clickThr = intent == kArchive ? 0.1 : intent == kMusic ? 0.5 : 0.3;
    if (r.clicksPerSec > clickThr || (intent == kArchive && crackleCls > 0.1)) {
        p[pClickOn] = 1;
        p[pClickSens] = std::clamp(40.0 + 10 * st + (intent == kArchive ? 10 : 0), 0.0, 100.0);
        p[pClickWidth] = intent == kDialogue ? 0.7 : intent == kVocals ? 0.8 : intent == kArchive ? 1.5 : 1.0;
    }
    const double crThr = intent == kArchive ? 15 : 60;
    if (r.cracklesPerSec > crThr) {
        p[pCrackOn] = 1;
        p[pCrackSens] = 40.0 + 10 * st;
    }
    if (wind && voice) {
        p[pWindOn] = 1;
        p[pWindRed] = windRed[st];
    }
    if (hum.found) {
        p[pHumOn] = 1;
        p[pHumFreq] = std::round(hum.f0 * 100) / 100;
        p[pHumHarm] = hum.harm;
        p[pHumAmount] = 100;
    }
    const double snrLimit = (intent == kDialogue ? 45 : intent == kVocals ? 40 : intent == kArchive ? 50 : 32) + 4 * (st - 1);
    const double maxRedTab[3] = {8, 14, 22};
    const double maxRed = maxRedTab[st] * (intent == kMusic ? 0.7 : 1.0);
    if (r.snrDb < snrLimit && r.noiseDb > -95) {
        p[pNoiseOn] = 1;
        p[pNoiseRed] = std::clamp(4.0 + 0.6 * (snrLimit - r.snrDb), 4.0, maxRed);
        p[pNoiseThresh] = 0;
        p[pNoiseSmooth] = 50;
        p[pNoiseMode] = pauses ? 1 : 0;
    }
    const double verbTab[3] = {6, 10, 14};
    const bool verbOk = intent == kDialogue || (intent == kVocals && st >= 1) || (intent == kArchive && r.speech > 0.3);
    if (verbOk && r.rt60 > 0.45 - 0.05 * st) {
        p[pVerbOn] = 1;
        p[pVerbTime] = std::clamp(r.rt60, 0.1, 6.0);
        p[pVerbRed] = verbTab[st];
    }
    if ((intent == kDialogue && r.plosPerMin > 4) || (intent == kVocals && r.plosPerMin > 12)) {
        p[pPlosOn] = 1;
        p[pPlosRange] = 8.0 + 4 * st;
    }
    if ((intent == kDialogue && st >= 1 && r.breathPerMin > 2) || (intent == kVocals && st == 2 && r.breathPerMin > 2)) {
        p[pBreathOn] = 1;
        p[pBreathRed] = intent == kVocals ? 6 : st == 2 ? 15 : 10;
    }
    if ((intent == kDialogue && r.essDb > 8) || (intent == kVocals && st == 2 && r.essDb > 10)) {
        p[pEssOn] = 1;
        p[pEssThresh] = std::clamp(r.essDb - (3.0 + 2 * st), -20.0, 20.0);
        p[pEssRange] = 3.0 + 2 * st;
    }
    // schiocchi di bocca: parlato e voci, se ce ne sono
    if (voice && r.mouthPerSec > 0.5) {
        p[pMouthOn] = 1;
        p[pMouthSens] = 40.0 + 10 * st;
    }
    // timbro: low cut che segue la voce per il parlato; basse e alte solo se mancano (o il rimbombo se c'e'); banda
    // tagliata (telefono, vecchi MP3) da ricostruire anche per l'archivio
    const bool toneNeed = std::fabs(r.lowsDb) > 3 || r.highsDb > 3 || r.bandHz > 0;
    if ((intent == kDialogue && st >= 1) || (voice && toneNeed) || (intent == kArchive && r.bandHz > 0 && r.speech > 0.3)) {
        p[pToneOn] = 1;
        p[pToneLows] = r.lowsDb > 3 ? 40.0 + 15 * st : 30;
        p[pToneHighs] = r.highsDb > 3 || r.bandHz > 0 ? 40.0 + 15 * st : 30;
        p[pToneBoom] = r.lowsDb < -3 ? 30.0 + 15 * st : 20;
        p[pToneCut] = 0;
    }
    // volume che va su e giu' (parlato, podcast): LEVEL sulla voce, volume dell'originale
    if ((intent == kDialogue && r.spreadDb > 6) || (intent == kVocals && st == 2 && r.spreadDb > 10)) {
        p[pLevelOn] = 1;
        p[pLevelStrength] = intent == kVocals ? 40 : 40.0 + 15 * st;
        p[pLevelSpeed] = intent == kVocals ? 1.5 : 0.75;
        p[pLevelPeaks] = 50;
        p[pLevelTarget] = 0;
    }
    // stanza fra le frasi: parlato con pause e un fondo che si sente
    if (intent == kDialogue && st >= 1 && r.gapPct > 10 && r.snrDb < 60) {
        p[pPauseOn] = 1;
        p[pPauseDepth] = st == 2 ? -24 : -15;
        p[pPauseMin] = 0.3;
    }

    // ---------------------------------------------------------------- 4. regolazione sull'audio
    // riferimento del suono pieno: l'ingresso meno il rumore stimato nelle stesse bande (togliere rumore non e' perdita)
    double inOct[kOct], quietIn = 0;
    octaves(S, loud, inOct);
    for (int b = 0; b < kOct; ++b) {
        const int a = S.bin(kOctF[b] / 1.414), z = S.bin(std::min(kOctF[b] * 1.414, 0.48 * S.fs));
        double nb = 0;
        for (int k = a; k <= z; ++k) nb += prof[size_t(k)];
        inOct[b] = std::max(inOct[b] - nb * double(loud.size()), 0.1 * inOct[b]);
    }
    for (size_t t : quiet) quietIn += std::pow(10.0, S.L[t] / 10.0);
    const double lim1[3] = {0.4, 0.6, 1.0}, lim2[3] = {1.0, 1.5, 2.5};
    const NoiseProfile* np = r.profile.valid() ? &r.profile : nullptr;
    auto evalChain = [&](const Params& c0) {
        // si misura cio' che toglie il restauro: timbro, volume e pause cambiano il suono di proposito e restano fuori
        Params cand = c0;
        cand[pToneOn] = 0; cand[pLevelOn] = 0; cand[pPauseOn] = 0; cand[pWindOn] = 0;  // il vento da mono e' gia' tolto
        std::vector<std::vector<float>> b{mono};
        render(b, fs, cand, layoutFor(1), np, 1024);
        const Stft O = stft(b[0], fs);
        double outOct[kOct], quietOut = 0;
        octaves(O, loud, outOct);
        for (size_t t : quiet) if (t < O.L.size()) quietOut += std::pow(10.0, O.L[t] / 10.0);
        Eval e;
        e.quietDrop = quietOut > 0 ? dbp(quietIn) - dbp(quietOut) : 0;
        double sw = 0, sl = 0;
        for (int q = 0; q <= 5; ++q) {  // 125 Hz - 4 kHz: il corpo della voce e degli strumenti
            const double loss = dbp(inOct[q]) - dbp(outOct[q]);
            sw += inOct[q]; sl += inOct[q] * loss;
            e.maxLoss = std::max(e.maxLoss, loss);
        }
        e.meanLoss = sw > 0 ? sl / sw : 0;
        ++r.tried;
        return e;
    };
    auto fits = [&](const Eval& e) { return e.meanLoss <= lim1[st] && e.maxLoss <= lim2[st]; };
    double prog = 0.62;
    if (p[pNoiseOn] > 0.5) {
        const double r0 = p[pNoiseRed];
        std::vector<double> cands;
        // vicino a quanto serve (non oltre +25 %): il piu' forte che non tocca il corpo del suono
        for (double f : {0.5, 0.75, 1.0, 1.25}) cands.push_back(std::clamp(r0 * f, 3.0, maxRed));
        std::sort(cands.begin(), cands.end());
        cands.erase(std::unique(cands.begin(), cands.end(), [](double a, double b) { return std::fabs(a - b) < 0.5; }), cands.end());
        double best = cands.front();
        for (double c : cands) {
            Params q = p;
            q[pNoiseRed] = c;
            if (fits(evalChain(q))) best = c;
            prog += 0.04;
            if (!step(std::min(prog, 0.85))) { r.error = "cancelled"; return r; }
        }
        p[pNoiseRed] = std::round(best * 2) / 2;
        // soglia piu' alta se il suono pieno lo regge (piu' rumore via fra le parole)
        Params q = p;
        q[pNoiseThresh] = 3;
        if (fits(evalChain(q))) p[pNoiseThresh] = 3;
        if (p[pNoiseRed] >= 18) p[pNoiseSmooth] = 70;
    }
    if (p[pPlosOn] > 0.5) {
        // gli scoppi si tolgono dai bassi: se la voce perde corpo anche a 125 Hz, meno Range o niente
        double keep = 0;
        for (double c : {12.0, 8.0, 5.0}) {
            if (c > p[pPlosRange] + 0.1) continue;
            Params q = p;
            q[pPlosRange] = c;
            if (fits(evalChain(q))) { keep = c; break; }
        }
        if (keep > 0) p[pPlosRange] = keep;
        else p[pPlosOn] = 0;
        if (!step(std::min(prog += 0.05, 0.9))) { r.error = "cancelled"; return r; }
    }
    if (p[pVerbOn] > 0.5) {
        const double maxV = verbTab[st] + 4;
        double best = 4;
        for (double c : {4.0, 6.0, 9.0, 12.0, 15.0, 18.0}) {
            if (c > maxV) break;
            Params q = p;
            q[pVerbRed] = c;
            if (fits(evalChain(q))) best = c;
            prog += 0.03;
            if (!step(std::min(prog, 0.95))) { r.error = "cancelled"; return r; }
        }
        p[pVerbRed] = best;
    }
    {
        const Eval e = evalChain(p);
        r.lossDb = e.meanLoss;
    }
    r.params = p;

    // ---------------------------------------------------------------- 5. cosa e' stato trovato
    auto add = [&](int m, double sev, double val) {
        Finding f;
        f.module = m;
        f.severity = std::clamp(sev, 0.0, 1.0);
        f.value = val;
        r.findings.push_back(f);
    };
    add(mClip, r.clipPct / 0.5, r.clipPct);
    add(mClick, r.clicksPerSec / 3.0, r.clicksPerSec);
    add(mCrackle, r.cracklesPerSec / 200.0, r.cracklesPerSec);
    add(mHum, hum.found ? std::max(0.2, hum.maxProm / 30.0) : std::max(0.0, humCls - 0.05), hum.found ? hum.f0 : 0);
    add(mPlosive, voice ? r.plosPerMin / 10.0 : 0, r.plosPerMin);
    add(mWind, wind && voice ? (r.windDb + 24) / 24.0 : 0, r.windDb);
    add(mNoise, (60.0 - r.snrDb) / 40.0 + 0.3 * staticCls, r.snrDb);
    add(mReverb, (r.rt60 - 0.3) / 1.5 + 0.3 * reverbCls, r.rt60);
    add(mBreath, voice ? r.breathPerMin / 12.0 : 0, r.breathPerMin);
    add(mEss, voice ? (r.essDb - 2) / 12.0 : 0, r.essDb);
    add(mMouth, voice ? r.mouthPerSec / 3.0 : 0, r.mouthPerSec);
    add(mTone, voice || r.bandHz > 0 ? std::max({std::fabs(r.lowsDb), r.highsDb, r.bandHz > 0 ? 6.0 : 0.0}) / 9.0 : 0, r.bandHz > 0 ? r.bandHz : r.highsDb);
    add(mLevel, voice ? (r.spreadDb - 3) / 12.0 : 0, r.spreadDb);
    add(mPause, intent == kDialogue ? r.gapPct / 40.0 * std::clamp((60 - r.snrDb) / 30, 0.0, 1.0) : 0, r.gapPct);
    step(1.0);
    r.ok = true;
    return r;
}

std::string Report::json() const {
    char b[256];
    std::string s = "{";
    std::snprintf(b, sizeof b, "\"ok\":%s,\"intent\":\"%s\",\"seconds\":%.2f,\"neural\":%s,", ok ? "true" : "false", intentKey(intent), seconds,
                  neural ? "true" : "false");
    s += b;
    s += "\"classes\":[";
    for (size_t i = 0; i < classes.size(); ++i) {
        std::string nm;
        for (char c : classes[i].first) { if (c == '"' || c == '\\') nm += '\\'; nm += c; }
        std::snprintf(b, sizeof b, "%s[\"%s\",%.3f]", i ? "," : "", nm.c_str(), classes[i].second);
        s += b;
    }
    std::snprintf(b, sizeof b, "],\"speech\":%.3f,\"singing\":%.3f,\"music\":%.3f,\"signalDb\":%.1f,\"noiseDb\":%.1f,\"snrDb\":%.1f,", speech, singing,
                  music, signalDb, noiseDb, snrDb);
    s += b;
    std::snprintf(b, sizeof b, "\"rt60\":%.2f,\"humHz\":%.2f,\"humDb\":%.1f,\"clipPct\":%.4f,\"clicksPerSec\":%.2f,\"cracklesPerSec\":%.1f,", rt60,
                  humHz, humDb, clipPct, clicksPerSec, cracklesPerSec);
    s += b;
    std::snprintf(b, sizeof b, "\"plosPerMin\":%.1f,\"breathPerMin\":%.1f,\"essDb\":%.1f,\"tried\":%d,\"lossDb\":%.2f,\"profile\":%s,", plosPerMin,
                  breathPerMin, essDb, tried, lossDb, params[pNoiseMode] > 0.5 && profile.valid() ? "true" : "false");
    s += b;
    std::snprintf(b, sizeof b, "\"mouthPerSec\":%.2f,\"lowsDb\":%.1f,\"highsDb\":%.1f,\"bandHz\":%.0f,\"voiceHz\":%.0f,\"spreadDb\":%.1f,\"gapPct\":%.1f,",
                  mouthPerSec, lowsDb, highsDb, bandHz, voiceHz, spreadDb, gapPct);
    s += b;
    s += "\"params\":{";
    for (int i = 0; i < kNumParams; ++i) {
        std::snprintf(b, sizeof b, "%s\"%s\":%.6g", i ? "," : "", paramInfo(i).id, params[i]);
        s += b;
    }
    s += "},\"findings\":[";
    for (size_t i = 0; i < findings.size(); ++i) {
        std::snprintf(b, sizeof b, "%s{\"m\":\"%s\",\"s\":%.3f,\"v\":%.4g,\"on\":%s}", i ? "," : "", moduleKey(findings[i].module), findings[i].severity,
                      findings[i].value, params[moduleOnParam(findings[i].module)] > 0.5 ? "true" : "false");
        s += b;
    }
    return s + "]}";
}

}  // namespace Assistant
}  // namespace restauro
