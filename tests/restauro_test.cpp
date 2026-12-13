// FCP RESTAURO - prove del motore: ogni modulo su un segnale col suo difetto, misurato prima e dopo.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

#include "restauro/Assistant.h"
#include "restauro/Edit.h"
#include "restauro/Fft.h"
#include "restauro/Modules.h"
#include "restauro/Restauro.h"
#include "restauro/Separate.h"
#include "restauro/Wav.h"

using namespace restauro;

static int fails = 0, passes = 0;
#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        if (cond) { ++passes; std::printf("  ok    "); }                   \
        else { ++fails; std::printf("  FAIL  "); }                         \
        std::printf(__VA_ARGS__);                                          \
        std::printf("\n");                                                 \
    } while (0)

using Buf = std::vector<std::vector<float>>;
static const double FS = 48000;

static double rmsDb(const std::vector<float>& x, size_t a = 0, size_t b = 0) {
    if (!b || b > x.size()) b = x.size();
    double s = 0;
    for (size_t i = a; i < b; ++i) s += double(x[i]) * x[i];
    return b > a ? 10 * std::log10(s / double(b - a) + 1e-30) : -300;
}
static double diffDb(const std::vector<float>& x, const std::vector<float>& y, size_t a = 0, size_t b = 0) {
    if (!b || b > x.size()) b = x.size();
    double s = 0;
    for (size_t i = a; i < b; ++i) { const double d = double(x[i]) - y[i]; s += d * d; }
    return b > a ? 10 * std::log10(s / double(b - a) + 1e-30) : -300;
}
// voce finta: fondamentale che si muove, armoniche con formanti, sillabe di 200 ms separate da pause
static std::vector<float> fakeVoice(double secs, unsigned seed, double level = 0.3) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(-1, 1);
    const size_t n = size_t(secs * FS);
    std::vector<float> x(n, 0.f);
    double ph = 0;
    for (size_t i = 0; i < n; ++i) {
        const double t = i / FS;
        const double syl = std::fmod(t, 0.35);
        const double env = syl < 0.22 ? std::sin(kPi * syl / 0.22) : 0.0;
        const double f0 = 140 + 30 * std::sin(2 * kPi * 0.7 * t);
        ph += 2 * kPi * f0 / FS;
        double v = 0;
        for (int h = 1; h <= 30; ++h) {
            const double f = h * f0;
            if (f > 8000) break;
            const double form = std::exp(-std::pow((f - 600) / 300, 2)) + 0.6 * std::exp(-std::pow((f - 1800) / 400, 2)) +
                                0.3 * std::exp(-std::pow((f - 2800) / 500, 2)) + 0.05;
            v += form * std::sin(h * ph) / h;
        }
        x[i] = float(level * env * v);
    }
    return x;
}
// voce vera asciutta (se c'e': RESTAURO_VOICE o la voce di GEDEM nella cartella di lavoro), altrimenti quella finta
static std::vector<float> realVoice(double secs, double offset = 30) {
    const char* env = std::getenv("RESTAURO_VOICE");
    const std::string path = env ? env : "../_LAVORO/GEDEM-album/claude-mix/ref/17marzo-m1-voce.wav";
    WavData w;
    std::string err;
    if (!readWav(path, w, err) || w.sampleRate != FS || w.frames() < size_t((secs + offset) * FS)) return {};
    std::vector<float> x(size_t(secs * FS));
    for (size_t i = 0; i < x.size(); ++i) {
        double s = 0;
        for (auto& c : w.ch) s += c[size_t(offset * FS) + i];
        x[i] = float(s / double(w.ch.size()));
    }
    return x;
}
static std::vector<float> voiceFor(double secs, unsigned seed, const char** what) {
    std::vector<float> v = realVoice(secs);
    *what = v.empty() ? "voce finta" : "voce vera";
    return v.empty() ? fakeVoice(secs, seed) : v;
}
static Buf mono(const std::vector<float>& x) { return Buf{x}; }
static Buf stereo(const std::vector<float>& x) { return Buf{x, x}; }

static void nullTest() {
    std::printf("Trasparenza (tutto spento, poi stadio spettrale acceso senza effetto)\n");
    std::mt19937 rng(1);
    std::normal_distribution<double> g(0, 0.2);
    std::vector<float> x(size_t(FS * 2));
    for (auto& v : x) v = float(g(rng));
    for (int sr : {44100, 48000, 96000}) {
        Buf b = stereo(x);
        Params p;
        render(b, sr, p, layoutFor(2));
        CHECK(diffDb(x, b[0], 20000) < -140, "%d Hz, catena spenta: differenza %.1f dB", sr, diffDb(x, b[0], 20000));
    }
    // DE-NOISE acceso con Reduction 0: la ricostruzione STFT deve restare perfetta
    Buf b = stereo(x);
    Params p;
    p[pNoiseOn] = 1; p[pNoiseRed] = 0;
    render(b, FS, p, layoutFor(2));
    CHECK(diffDb(x, b[0], 20000) < -110, "STFT con guadagno 1: differenza %.1f dB", diffDb(x, b[0], 20000));
    Engine e;
    e.prepare(48000, layoutFor(2), 512);
    // riparazione 1024 + STFT 2048 + decisioni 1024 + dinamica 250 ms
    CHECK(e.latency() == 1024 + 2048 + 1024 + 12000, "latenza a 48 kHz %d campioni (%.1f ms)", e.latency(), e.latency() / 48.0);
}

static void clickTest() {
    std::printf("DE-CLICK\n");
    const char* what = "";
    std::vector<float> clean = voiceFor(6, 2, &what);
    std::vector<float> x = clean;
    std::mt19937 rng(3);
    std::uniform_int_distribution<int> pos(2000, int(x.size()) - 2000);
    std::uniform_real_distribution<double> amp(1.0, 4.0);
    // click da disco lunghi da 1 a 40 campioni (fino a 0,8 ms), da 1 a 4 volte il livello del suono intorno (10 ms),
    // mai sotto -40 dBFS: meta' raffiche di rumore che si spengono (polvere, graffi), meta' impulsi che risuonano alla
    // frequenza della puntina (12-24 kHz)
    std::vector<int> P, Lc;
    for (int k = 0; k < 40; ++k) {
        const int p0 = pos(rng), len = 1 + (k * 7) % 40;
        P.push_back(p0);
        Lc.push_back(len);
        double loc = 0;
        for (int i = -480; i < 480; ++i) loc += double(clean[size_t(p0 + i)]) * clean[size_t(p0 + i)];
        loc = std::max(0.01, std::sqrt(loc / 960) * 1.41);
        const double a = loc * amp(rng) * (k % 2 ? 1 : -1), per = 2.0 + (k % 5) * 0.5;
        std::normal_distribution<double> g(0, 1);
        for (int i = 0; i < len; ++i) {
            const double sh = k % 2 ? std::cos(2 * kPi * i / per) : (i ? g(rng) * 0.7 : 1.0);
            x[size_t(p0 + i)] += float(a * std::exp(-3.0 * i / len) * sh);
        }
    }
    std::printf("  (%s)\n", what);
    const double before = diffDb(clean, x);
    Buf b = mono(x);
    Params p;
    p[pClickOn] = 1;
    Meters m;
    render(b, FS, p, layoutFor(1), nullptr, 512, &m);
    const double after = diffDb(clean, b[0]);
    // un click resta "udibile" se l'errore intorno (60 campioni prima e dopo) e' a meno di 12 dB sotto il suono.
    // (La ricostruzione AR di un buco di ~1 ms in una voce forte arriva a 13-20 dB, come in letteratura: e' un errore
    // liscio e legato alla voce, coperto dal mascheramento; il click invece e' un impulso e si sente anche a -20 dB.)
    int audBefore = 0, audAfter = 0;
    for (size_t k = 0; k < P.size(); ++k) {
        const size_t a0 = size_t(P[k] - 60), a1 = size_t(P[k] + Lc[k] + 60);
        const double sig = rmsDb(clean, a0, a1);
        const double e0 = diffDb(clean, x, a0, a1), e1 = diffDb(clean, b[0], a0, a1);
        audBefore += e0 > sig - 12 ? 1 : 0;
        // sistemato: errore giu' di almeno 8 dB o 12 dB sotto il suono (su un fondo di rumore il buco riempito col
        // valore atteso lascia come errore il rumore mancante, che non e' un click)
        audAfter += (e1 > sig - 12 && e1 > e0 - 8) ? 1 : 0;
    }
    CHECK(after < before - 6 && audAfter <= 5, "40 click: errore %.1f -> %.1f dB, udibili %d -> %d (trovati %lld)", before, after, audBefore,
          audAfter, (long long)m.events[mClick]);
    // nessun danno su un segnale pulito
    Buf c = mono(clean);
    render(c, FS, p, layoutFor(1), nullptr, 512, &m);
    CHECK(diffDb(clean, c[0]) < rmsDb(clean) - 40 && m.events[mClick] <= 12, "voce pulita: modifiche a %.1f dB sotto il segnale (falsi click %lld)",
          rmsDb(clean) - diffDb(clean, c[0]), (long long)m.events[mClick]);
}

static void crackleTest() {
    std::printf("DE-CRACKLE\n");
    const char* what = "";
    std::vector<float> clean = voiceFor(6, 4, &what);
    std::vector<float> x = clean;
    std::printf("  (%s)\n", what);
    // crepitio di superficie: ~150 grani al secondo da 1-3 campioni, da -50 a -32 dBFS, indipendenti dal suono
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> u(0, 1);
    std::vector<size_t> G;
    std::vector<double> A;
    for (size_t i = 0; i + 4 < x.size(); ++i)
        if (u(rng) < 150.0 / FS) {
            const double a = std::pow(10.0, (-50 + 18 * u(rng)) / 20) * (u(rng) < 0.5 ? -1 : 1);
            const int len = 1 + int(u(rng) * 3);
            for (int q = 0; q < len; ++q) x[i + size_t(q)] += float(a * (q ? -0.5 : 1.0));
            G.push_back(i);
            A.push_back(a);
        }
    Buf b = mono(x), c = mono(clean);
    Params p;
    p[pCrackOn] = 1;
    Meters m;
    render(b, FS, p, layoutFor(1), nullptr, 512, &m);
    render(c, FS, p, layoutFor(1));
    // grani che si sentono: 6 dB sopra il suono intorno (5 ms). Sistemato = errore giu' di almeno 6 dB
    int aud = 0, fixed = 0;
    for (size_t k = 0; k < G.size(); ++k) {
        const size_t g = G[k];
        if (g < 4800) continue;
        if (20 * std::log10(std::fabs(A[k])) < rmsDb(clean, g - 120, g + 120) + 6) continue;
        ++aud;
        const double e0 = diffDb(clean, x, g - 2, g + 6), e1 = diffDb(clean, b[0], g - 2, g + 6);
        fixed += e1 < e0 - 6 ? 1 : 0;
    }
    CHECK(fixed >= aud * 7 / 10, "grani che si sentono: %d su %d sistemati (%lld zone riparate)", fixed, aud, (long long)m.events[mCrackle]);
    // danno: cio' che il modulo cambia alla voce pulita nei passaggi forti
    double l1 = 0, ls = 0;
    for (size_t st = 4800; st + 480 < x.size(); st += 480)
        if (rmsDb(clean, st, st + 480) > -20)
            for (size_t i = st; i < st + 480; ++i) { const double d = double(c[0][i]) - clean[i]; l1 += d * d; ls += double(clean[i]) * clean[i]; }
    CHECK(10 * std::log10(ls / l1) > 35, "passaggi forti: modifiche alla voce pulita %.1f dB sotto la voce", 10 * std::log10(ls / l1));
}

static void clipTest() {
    std::printf("DE-CLIP\n");
    const char* what = "";
    std::vector<float> clean = voiceFor(6, 6, &what);
    double pk = 0;
    for (float v : clean) pk = std::max(pk, double(std::fabs(v)));
    for (auto& v : clean) v = float(v * 0.9 / pk);
    std::printf("  (%s)\n", what);
    for (double cut : {3.0, 6.0, 10.0}) {
        std::vector<float> x = clean;
        const float cl = float(0.9 * std::pow(10.0, -cut / 20));
        size_t ncl = 0;
        for (auto& v : x) if (std::fabs(v) > cl) { v = v > 0 ? cl : -cl; ++ncl; }
        // si misura solo dove la voce era tagliata (piu' 2 ms intorno): il resto non cambia
        std::vector<char> near(x.size(), 0);
        for (size_t i = 0; i < x.size(); ++i)
            if (std::fabs(clean[i]) > cl)
                for (size_t j = i > 96 ? i - 96 : 0; j < std::min(x.size(), i + 96); ++j) near[j] = 1;
        Buf b = mono(x);
        Params p;
        p[pClipOn] = 1;
        p[pClipLevel] = 20 * std::log10(cl);
        render(b, FS, p, layoutFor(1));
        double e0 = 0, e1 = 0;
        for (size_t i = 0; i < x.size(); ++i)
            if (near[i]) { e0 += std::pow(double(x[i]) - clean[i], 2); e1 += std::pow(double(b[0][i]) - clean[i], 2); }
        const double gain = 10 * std::log10(e0 / e1);
        CHECK(gain > (cut < 5 ? 7 : cut < 8 ? 6 : 4), "creste tagliate di %.0f dB (%.2f %% dei campioni): errore giu' di %.1f dB", cut, 100.0 * ncl / x.size(), gain);
    }
}

static void humTest() {
    std::printf("DE-HUM\n");
    const char* what = "";
    std::vector<float> v = voiceFor(12, 7, &what);
    std::printf("  (%s)\n", what);
    // il modulo e' quasi lineare: ronzio e voce si lavorano a parte, cosi' si vede quanto ronzio resta e quanto la voce
    // perde (la voce che cade per caso sulle armoniche di 50 Hz entra un poco nella stima)
    for (double f : {50.03, 59.97}) {
        std::vector<float> h(v.size());
        for (size_t i = 0; i < h.size(); ++i) {
            const double t = i / FS;
            double s = 0;
            for (int k = 1; k <= 7; ++k) s += (0.02 / k) * std::sin(2 * kPi * k * f * t + k);
            h[i] = float(s);
        }
        Params p;
        p[pHumOn] = 1; p[pHumFreq] = f < 55 ? 50 : 60; p[pHumHarm] = 8;
        Buf bh = mono(h), bv = mono(v);
        Meters m;
        render(bh, FS, p, layoutFor(1), nullptr, 512, &m);
        render(bv, FS, p, layoutFor(1));
        // a regime, da 5 s: la stima parte da zero e sale piano (cosi' nei primi secondi non prende la voce)
        const size_t a0 = size_t(FS * 5);
        const double removed = rmsDb(h, a0) - rmsDb(bh[0], a0), damage = rmsDb(v, a0) - diffDb(v, bv[0], a0);
        CHECK(removed > 25 && damage > 20 && std::fabs(m.humHz - f) < 0.02,
              "ronzio a %.2f Hz + 6 armoniche: giu' di %.1f dB, aggancio %.3f Hz, modifiche alla voce %.1f dB sotto", f, removed, m.humHz, damage);
    }
}

static void noiseTest() {
    std::printf("DE-NOISE\n");
    std::vector<float> clean = fakeVoice(14, 8);
    std::vector<float> x = clean;
    std::mt19937 rng(9);
    std::normal_distribution<double> g(0, 1);
    const double nl = 0.01;  // -40 dBFS di fruscio
    std::vector<float> noise(x.size());
    for (size_t i = 0; i < x.size(); ++i) { noise[i] = float(nl * g(rng)); x[i] += noise[i]; }
    for (double red : {12.0, 24.0}) {
        Buf b = mono(x);
        Params p;
        p[pNoiseOn] = 1; p[pNoiseRed] = red;
        Meters m;
        render(b, FS, p, layoutFor(1), nullptr, 512, &m);
        // pause fra le sillabe (dopo i primi 2 s per l'adattamento): solo rumore
        double sIn = 0, sOut = 0, sv = 0, svo = 0;
        for (size_t i = size_t(FS * 2); i < x.size(); ++i) {
            const double syl = std::fmod(i / FS, 0.35);
            if (syl > 0.26 && syl < 0.33) { sIn += double(x[i]) * x[i]; sOut += double(b[0][i]) * b[0][i]; }
            if (syl > 0.06 && syl < 0.16) { sv += double(clean[i]) * clean[i]; svo += double(b[0][i]) * b[0][i]; }
        }
        const double drop = 10 * std::log10(sIn / sOut), voice = 10 * std::log10(svo / sv);
        CHECK(drop > red - 4 && drop < red + 3, "Reduction %.0f dB: il rumore nelle pause scende di %.1f dB (stima del rumore %.1f dBFS)",
              red, drop, m.noiseDb);
        CHECK(std::fabs(voice) < 1.0, "Reduction %.0f dB: la voce cambia di %+.2f dB", red, voice);
    }
}

static void reverbTest() {
    std::printf("DE-REVERB\n");
    std::vector<float> dry = fakeVoice(6, 10);
    // stanza finta: rumore che decade con T60 = 1 s, 20 ms dopo il diretto
    std::mt19937 rng(11);
    std::normal_distribution<double> g(0, 1);
    const size_t ir = size_t(FS * 1.2);
    std::vector<double> h(ir);
    for (size_t i = 0; i < ir; ++i) h[i] = i < 960 ? 0 : 0.05 * g(rng) * std::exp(-6.9 * (i / FS) / 1.0);
    std::vector<float> wet(dry.size(), 0.f);
    // convoluzione diretta a blocchi rada (la voce ha pause): solo per la prova
    std::vector<double> acc(dry.size() + ir, 0.0);
    for (size_t i = 0; i < dry.size(); ++i) {
        if (dry[i] == 0.f) continue;
        for (size_t k = 0; k < ir; k += 1) acc[i + k] += dry[i] * h[k];
    }
    std::vector<float> x(dry.size());
    for (size_t i = 0; i < x.size(); ++i) x[i] = float(dry[i] + acc[i]);
    Buf b = mono(x);
    Params p;
    p[pVerbOn] = 1; p[pVerbTime] = 1.0; p[pVerbRed] = 15;
    render(b, FS, p, layoutFor(1));
    // energia nelle pause (coda) e nelle sillabe
    double tIn = 0, tOut = 0, vIn = 0, vOut = 0;
    for (size_t i = size_t(FS); i < x.size(); ++i) {
        const double syl = std::fmod(i / FS, 0.35);
        if (syl > 0.25 && syl < 0.34) { tIn += double(x[i]) * x[i]; tOut += double(b[0][i]) * b[0][i]; }
        if (syl > 0.05 && syl < 0.17) { vIn += double(dry[i]) * dry[i]; vOut += double(b[0][i]) * b[0][i]; }
    }
    const double tail = 10 * std::log10(tIn / tOut), voice = 10 * std::log10(vOut / vIn);
    // stanza piu' forte della voce (+5,7 dB): da 8 a 6,9 dB da quando le note tenute sono protette
    CHECK(tail > 6.5, "coda nelle pause giu' di %.1f dB", tail);
    CHECK(voice > -2.0, "voce nelle sillabe %+.2f dB rispetto al diretto", voice);
    // note tenute senza stanza: non devono calare (la nota di 50 ms prima non e' una coda)
    std::vector<float> sing(size_t(6 * FS));
    for (size_t i = 0; i < sing.size(); ++i) {
        const double t = i / FS, n = std::floor(t / 1.5), q = std::fmod(t, 1.5), f = 220 * std::exp2(std::fmod(n * 5, 12) / 12), e = std::min({1.0, q / 0.08, (1.5 - q) / 0.1});
        for (int k = 1; k < 12; ++k) sing[i] += float(0.06 * e / k * std::sin(2 * kPi * f * k * t));
    }
    Buf c = mono(sing);
    render(c, FS, p, layoutFor(1));
    double a0 = 0, a1 = 0;
    for (size_t i = size_t(FS); i < sing.size(); ++i) { const double q = std::fmod(i / FS, 1.5); if (q > 0.2 && q < 1.3) { a0 += double(sing[i]) * sing[i]; a1 += double(c[0][i]) * c[0][i]; } }
    CHECK(10 * std::log10(a1 / a0) > -1.0, "note tenute: %+.2f dB", 10 * std::log10(a1 / a0));
}

static void essBreathPlosTest() {
    std::printf("DE-ESS, BREATH, DE-PLOSIVE\n");
    std::vector<float> v = fakeVoice(6, 12);
    std::mt19937 rng(13);
    std::normal_distribution<double> g(0, 1);
    // esse: fruscio acuto (passa-alto) forte dentro alcune sillabe; respiri: fruscio medio debole nelle pause;
    // scoppi: colpo basso a 60 Hz all'inizio di alcune sillabe
    Biquad hp, bp;
    hp.setHighpass(FS, 5000, 0.7);
    bp.setBandpass(FS, 1500, 0.6);
    // ogni quarta sillaba e' una pausa fra due frasi, con un respiro dentro; sotto tutto, rumore di stanza a -70 dBFS
    std::vector<float> x = v;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = i / FS, syl = std::fmod(t, 0.35);
        const int k = int(t / 0.35);
        const double n = g(rng);
        if (k % 4 == 1) x[i] = 0;
        x[i] += float(0.0003 * g(rng));
        if (k % 4 == 3 && syl > 0.08 && syl < 0.16) x[i] += float(0.25 * hp.process(n));
        else hp.process(0);
        if (k % 4 == 1 && syl > 0.05 && syl < 0.30) x[i] += float(0.012 * std::sin(kPi * (syl - 0.05) / 0.25) * bp.process(n));
        else bp.process(0);
        if (k % 4 == 2 && k % 3 == 0 && syl < 0.05) x[i] += float(0.5 * std::sin(2 * kPi * 60 * syl) * std::exp(-syl / 0.015));
    }
    auto bandDb = [&](const std::vector<float>& y, double f0, double f1, int every, int modv, double s0, double s1) {
        Biquad h1, l1;
        h1.setHighpass(FS, f0, 0.7); l1.setLowpass(FS, f1, 0.7);
        double s = 0;
        size_t n = 0;
        for (size_t i = 0; i < y.size(); ++i) {
            const double yy = l1.process(h1.process(y[i]));
            const double t = i / FS, syl = std::fmod(t, 0.35);
            const int k = int(t / 0.35);
            if (t > 1.5 && k % every == modv && syl > s0 && syl < s1) { s += yy * yy; ++n; }
        }
        return 10 * std::log10(s / std::max<size_t>(1, n) + 1e-30);
    };
    Buf b = mono(x);
    Params p;
    p[pEssOn] = 1; p[pBreathOn] = 1; p[pPlosOn] = 1;
    Meters m;
    render(b, FS, p, layoutFor(1), nullptr, 512, &m);
    const double es = bandDb(x, 5000, 16000, 4, 3, 0.09, 0.15) - bandDb(b[0], 5000, 16000, 4, 3, 0.09, 0.15);
    const double br = bandDb(x, 500, 4000, 4, 1, 0.10, 0.25) - bandDb(b[0], 500, 4000, 4, 1, 0.10, 0.25);
    const double pl = bandDb(x, 20, 150, 12, 6, 0.0, 0.04) - bandDb(b[0], 20, 150, 12, 6, 0.0, 0.04);
    const double vo = bandDb(x, 200, 3000, 4, 0, 0.05, 0.17) - bandDb(b[0], 200, 3000, 4, 0, 0.05, 0.17);
    CHECK(es > 2, "esse giu' di %.1f dB (%lld trovate)", es, (long long)m.events[mEss]);
    CHECK(br > 4, "respiri giu' di %.1f dB (%lld trovati)", br, (long long)m.events[mBreath]);
    CHECK(pl > 4, "scoppi giu' di %.1f dB (%lld trovati)", pl, (long long)m.events[mPlosive]);
    CHECK(std::fabs(vo) < 1.0, "corpo della voce %+.2f dB", -vo);
}

// ---------------------------------------------------------------- moduli dalla 1.0.0 (come VoiceAssist, in tempo reale)
static void mouthTest() {
    std::printf("MOUTH\n");
    // schiocchi (coda acuta smorzata 3-5 kHz, ~0,6 ms, 25-35 dB sotto i picchi della voce) nelle pause fra le frasi,
    // con la stanza a -60 dBFS: li' si sentono di piu'
    const char* what = "";
    std::vector<float> rv = voiceFor(10, 21, &what);
    std::mt19937 rng(22);
    std::uniform_real_distribution<double> u(0, 1);
    std::normal_distribution<double> g(0, 1);
    const size_t n = size_t(8 * FS);
    std::vector<float> v(n), x(n);
    for (size_t i = 0; i < n; ++i) v[i] = float(0.001 * g(rng));
    for (size_t i = 0; i < n; ++i) if (std::fmod(i / FS, 2.0) < 1.2) v[i] += rv[i] * 0.8f;  // frasi di 1,2 s
    x = v;
    std::vector<size_t> at;
    for (int c = 0; c < 20; ++c) {
        const size_t p0 = size_t((2.0 * (c / 5) + 1.25 + 0.14 * (c % 5) + 0.02 * u(rng)) * FS);
        const double f = 3000 + 2000 * u(rng), a = 0.5 * std::pow(10.0, -(25 + 10 * u(rng)) / 20) * (u(rng) < 0.5 ? -1 : 1);
        for (int i = 0; i < int(0.0015 * FS); ++i) x[p0 + i] += float(a * std::exp(-i / (0.0003 * FS)) * std::cos(2 * kPi * f * i / FS));
        at.push_back(p0);
    }
    Buf b = mono(x);
    Params p;
    p[pMouthOn] = 1;
    Meters m;
    render(b, FS, p, layoutFor(1), nullptr, 512, &m);
    double e0 = 0, e1 = 0;
    for (size_t p0 : at)
        for (size_t i = p0 - 48; i < p0 + size_t(0.002 * FS); ++i) {
            e0 += std::pow(double(x[i]) - v[i], 2);
            e1 += std::pow(double(b[0][i]) - v[i], 2);
        }
    // (il rumore di stanza dentro il tratto ricostruito si perde anche lui: il guadagno massimo qui e' ~12 dB)
    CHECK(10 * std::log10(e0 / e1) > 5, "schiocchi nelle pause giu' di %.1f dB (%lld trovati su %zu)", 10 * std::log10(e0 / e1),
          (long long)m.events[mMouth], at.size());
    // voce vera senza schiocchi aggiunti (rap: ha i suoi, e consonanti acute): pochi interventi, piccoli
    Buf bv = mono(rv);
    Meters mv;
    render(bv, FS, p, layoutFor(1), nullptr, 512, &mv);
    CHECK(mv.events[mMouth] / 10.0 < 1.5 && rmsDb(rv) - diffDb(rv, bv[0]) > 30, "%s: %.1f interventi al secondo, modifiche %.1f dB sotto la voce",
          what, mv.events[mMouth] / 10.0, rmsDb(rv) - diffDb(rv, bv[0]));
}

// filtro di prova a fase zero (FFT di tutto il segnale): moltiplica lo spettro per g(f)
template <class G>
static std::vector<float> fftFilter(const std::vector<float>& x, G g) {
    int n = 1;
    while (n < int(x.size())) n <<= 1;
    RealFft f(n);
    std::vector<double> buf(size_t(n), 0.0);
    std::vector<cplx> X(size_t(n / 2 + 1));
    for (size_t i = 0; i < x.size(); ++i) buf[i] = x[i];
    f.forward(buf.data(), X.data());
    for (int k = 0; k <= n / 2; ++k) X[size_t(k)] *= g(k * FS / n);
    f.inverse(X.data(), buf.data());
    std::vector<float> y(x.size());
    for (size_t i = 0; i < y.size(); ++i) y[i] = float(buf[i]);
    return y;
}
static double bandRms(const std::vector<float>& x, double f0, double f1, size_t a = 0) {
    std::vector<float> y = fftFilter(x, [&](double f) { return f >= f0 && f < f1 ? 1.0 : 0.0; });
    return rmsDb(y, a);
}

static void toneTest() {
    std::printf("TONE\n");
    const char* what = "";
    std::vector<float> v = voiceFor(14, 23, &what);
    std::printf("  (%s)\n", what);
    const size_t a0 = size_t(6 * FS);
    Params p;
    p[pToneOn] = 1;
    // voce naturale: quasi niente
    {
        Buf b = mono(v);
        Meters m;
        render(b, FS, p, layoutFor(1), nullptr, 512, &m);
        CHECK(std::fabs(m.lowsDb) < 3 && m.highsDb < 3 && m.bandHz == 0,
              "voce naturale: basse %+.1f dB, alte %+.1f dB, banda piena (%s); intonazione bassa %.0f Hz, low cut %.0f Hz",
              m.lowsDb, m.highsDb, m.bandHz == 0 ? "si'" : "no", m.voiceHz, m.cutHz);
        CHECK(m.voiceHz > 70 && m.voiceHz < 300 && m.cutHz > 45 && m.cutHz < 0.8 * m.voiceHz, "low cut sotto la voce: %.0f Hz con la voce da %.0f Hz",
              m.cutHz, m.voiceHz);
    }
    // voce sottile (basse -12 dB sotto 250 Hz) e voce spenta (alte -12 dB sopra 3 kHz): TONE le avvicina all'originale
    auto shelf = [](double f, double fc, bool low) {
        const double r = low ? fc / std::max(f, 1.0) : f / fc;
        return std::pow(10.0, -12.0 / 20.0 * std::min(1.0, std::pow(r, 2) / (1 + std::pow(r, 2)) * 2));
    };
    {
        std::vector<float> thin = fftFilter(v, [&](double f) { return shelf(f, 250, true); });
        Buf b = mono(thin);
        Meters m;
        Params q = p; q[pToneLows] = 100;
        render(b, FS, q, layoutFor(1), nullptr, 512, &m);
        const double before = bandRms(v, 100, 250, a0) - bandRms(thin, 100, 250, a0);
        const double after = bandRms(v, 100, 250, a0) - bandRms(b[0], 100, 250, a0);
        CHECK(m.lowsDb > 3 && after < before - 3, "voce sottile: basse %+.1f dB, mancavano %.1f dB, ora %.1f", m.lowsDb, before, after);
    }
    {
        std::vector<float> dull = fftFilter(v, [&](double f) { return shelf(f, 3000, false); });
        Buf b = mono(dull);
        Meters m;
        Params q = p; q[pToneHighs] = 100;
        render(b, FS, q, layoutFor(1), nullptr, 512, &m);
        const double before = bandRms(v, 4000, 8000, a0) - bandRms(dull, 4000, 8000, a0);
        const double after = bandRms(v, 4000, 8000, a0) - bandRms(b[0], 4000, 8000, a0);
        CHECK(m.highsDb > 3 && after < before - 3, "voce spenta: alte %+.1f dB, mancavano %.1f dB, ora %.1f", m.highsDb, before, after);
    }
    // taglio a 7 kHz (come un vecchio MP3): trovato e ricostruito sopra
    {
        std::vector<float> cut = fftFilter(v, [&](double f) { return f < 7000 ? 1.0 : 0.0; });
        Buf b = mono(cut);
        Meters m;
        render(b, FS, p, layoutFor(1), nullptr, 512, &m);
        const double up = bandRms(b[0], 7500, 12000, a0) - bandRms(cut, 7500, 12000, a0);
        const double ref = bandRms(v, 7500, 12000, a0) - bandRms(b[0], 7500, 12000, a0);
        CHECK(m.bandHz > 6000 && m.bandHz < 7500 && up > 20 && ref > -6,
              "banda tagliata a %.0f Hz: sopra il taglio %+.1f dB (resta %.1f dB sotto l'originale)", m.bandHz, up, ref);
    }
    // rombo a 30 Hz sotto la voce: il low cut lo toglie
    {
        std::vector<float> x = v;
        for (size_t i = 0; i < x.size(); ++i) x[i] += float(0.03 * std::sin(2 * kPi * 30 * i / FS));
        Buf b = mono(x);
        render(b, FS, p, layoutFor(1));
        const double r = bandRms(x, 20, 40, a0) - bandRms(b[0], 20, 40, a0);
        CHECK(r > 15, "rombo a 30 Hz giu' di %.1f dB", r);
    }
}

// volume integrato di BS.1770 (pesatura K, blocchi di 400 ms con passo 100 ms, soglie -70 LUFS e -10 LU)
static double integratedLufs(const std::vector<float>& x, size_t a = 0) {
    Biquad s1, s2;
    designKWeighting(FS, s1, s2);
    std::vector<double> y(x.size());
    for (size_t i = 0; i < x.size(); ++i) { const double v = s2.process(s1.process(x[i])); y[i] = v * v; }
    std::vector<double> bl;
    const size_t B = size_t(0.4 * FS), S = size_t(0.1 * FS);
    for (size_t p = a; p + B <= y.size(); p += S) {
        double t = 0;
        for (size_t i = p; i < p + B; ++i) t += y[i];
        bl.push_back(t / B);
    }
    auto gated = [&](double thr) {
        double t = 0; size_t n = 0;
        for (double b : bl) if (-0.691 + 10 * std::log10(b + 1e-30) > thr) { t += b; ++n; }
        return n ? -0.691 + 10 * std::log10(t / n) : -200.0;
    };
    return gated(gated(-70) - 10);
}

static void levelTest() {
    std::printf("LEVEL\n");
    const char* what = "";
    std::vector<float> v = voiceFor(24, 25, &what);
    std::printf("  (%s, a tratti di 3 s alternati a -14 dB, fruscio a -65 dBFS)\n", what);
    std::mt19937 rng(26);
    std::normal_distribution<double> g(0, 1);
    std::vector<float> x(v.size());
    for (size_t i = 0; i < x.size(); ++i) {
        const int seg = int(i / (3 * FS));
        x[i] = float(v[i] * (seg % 2 ? 0.2 : 1.0) + 0.00056 * g(rng));
    }
    // volume dei tratti a regime (seconda meta' di ogni tratto: la prima e' il tempo di reazione, Speed)
    auto segDb = [&](const std::vector<float>& y, int par) {
        double s = 0; size_t n = 0;
        for (size_t i = size_t(6 * FS); i < y.size(); ++i)
            if (int(i / (3 * FS)) % 2 == par && std::fmod(i / FS, 3.0) > 1.5 && std::fabs(v[i]) > 0.01) { s += double(y[i]) * y[i]; ++n; }
        return 10 * std::log10(s / std::max<size_t>(n, 1) + 1e-30);
    };
    {
        Buf b = mono(x);
        Params p;
        p[pLevelOn] = 1; p[pLevelStrength] = 100; p[pLevelSpeed] = 0.5; p[pLevelPeaks] = 0;
        Meters m;
        render(b, FS, p, layoutFor(1), nullptr, 512, &m);
        const double d0 = segDb(x, 0) - segDb(x, 1), d1 = segDb(b[0], 0) - segDb(b[0], 1);
        CHECK(d1 < 4 && d1 > -2, "tratti forti e piano: da %.1f a %.1f dB di differenza", d0, d1);
        // le pause non salgono: rumore dove la voce tace, prima e dopo
        double n0 = 0, n1 = 0;
        for (size_t i = size_t(6 * FS); i < x.size(); ++i) {
            bool quiet = true;
            for (size_t j = i > 4800 ? i - 4800 : 0; j < std::min(x.size(), i + 4800); j += 240) if (std::fabs(v[j]) > 0.002) { quiet = false; break; }
            if (quiet) { n0 += double(x[i]) * x[i]; n1 += double(b[0][i]) * b[0][i]; }
        }
        CHECK(n0 == 0 || 10 * std::log10(n1 / n0) < 1.5, "rumore nelle pause %+.1f dB", n0 > 0 ? 10 * std::log10(n1 / n0) : 0.0);
    }
    {
        Buf b = mono(x);
        Params p;
        p[pLevelOn] = 1; p[pLevelStrength] = 100; p[pLevelTarget] = 1; p[pLevelLufs] = -20; p[pLevelPeaks] = 0;
        Meters m;
        render(b, FS, p, layoutFor(1), nullptr, 512, &m);
        const double il = integratedLufs(b[0], size_t(6 * FS));
        CHECK(std::fabs(il + 20) < 2, "obiettivo -20 LUFS: uscita a %.1f LUFS integrati (ingresso %.1f)", il, integratedLufs(x, size_t(6 * FS)));
    }
    // picchi: un grido breve 12 dB sopra la voce
    {
        std::vector<float> y = v;
        for (size_t i = size_t(10 * FS); i < size_t(10.08 * FS); ++i) y[i] *= 4.0f;
        Buf b0 = mono(y), b1 = mono(y);
        Params p;
        p[pLevelOn] = 1; p[pLevelStrength] = 0; p[pLevelPeaks] = 0;
        render(b0, FS, p, layoutFor(1));
        p[pLevelPeaks] = 100;
        render(b1, FS, p, layoutFor(1));
        double k0 = 0, k1 = 0;
        for (size_t i = size_t(10 * FS); i < size_t(10.08 * FS); ++i) { k0 = std::max(k0, double(std::fabs(b0[0][i]))); k1 = std::max(k1, double(std::fabs(b1[0][i]))); }
        CHECK(20 * std::log10(k0 / k1) > 4, "picco giu' di %.1f dB con Catch Peaks", 20 * std::log10(k0 / k1));
    }
    {
        // voce vera portata vicino a 0 dBFS, LEVEL al massimo e senza Catch Peaks: alzando le parole piano nessun
        // campione supera -1,5 dBFS o il suo livello d'ingresso
        std::vector<float> x = voiceFor(20, 27, &what);
        double pk = 0;
        for (float s : x) pk = std::max(pk, double(std::fabs(s)));
        for (float& s : x) s = float(s * 0.98 / pk);
        Buf b = mono(x);
        Params p;
        p[pLevelOn] = 1; p[pLevelStrength] = 100; p[pLevelPeaks] = 0; p[pLevelSpeed] = 0.2;
        render(b, FS, p, layoutFor(1));
        double over = -100;
        const double ceil = std::pow(10.0, -1.5 / 20);
        for (size_t i = 0; i < x.size(); ++i) {
            const double lim = std::max(ceil, double(std::fabs(x[i])));
            over = std::max(over, 20 * std::log10((std::fabs(b[0][i]) + 1e-12) / lim));
        }
        CHECK(over < 0.2, "tetto: il campione piu' alto sta %.2f dB sopra il tetto (o sopra l'ingresso)", over);
    }
}

static void pauseTest() {
    std::printf("PAUSES\n");
    // frasi di 1,5 s (sillabe con pause corte fra le parole), pause di 1 s; fruscio di stanza a -50 dBFS
    std::vector<float> fv = fakeVoice(15, 27);
    std::mt19937 rng(28);
    std::normal_distribution<double> g(0, 1);
    std::vector<float> clean(fv.size()), x(fv.size());
    for (size_t i = 0; i < fv.size(); ++i) {
        const double t = std::fmod(i / FS, 2.5);
        clean[i] = t < 1.4 ? fv[i] : 0.f;
        x[i] = float(clean[i] + 0.0032 * g(rng));
    }
    Buf b = mono(x);
    Params p;
    p[pPauseOn] = 1; p[pPauseDepth] = -20;
    Meters m;
    render(b, FS, p, layoutFor(1), nullptr, 512, &m);
    double pIn = 0, pOut = 0, vIn = 0, vOut = 0, gIn = 0, gOut = 0;
    for (size_t i = size_t(2.5 * FS); i < x.size(); ++i) {
        const double t = std::fmod(i / FS, 2.5);
        if (t > 1.8 && t < 2.3) { pIn += double(x[i]) * x[i]; pOut += double(b[0][i]) * b[0][i]; }  // centro della pausa
        if (t < 1.4) { vIn += double(x[i]) * x[i]; vOut += double(b[0][i]) * b[0][i]; }               // frase intera
        const double syl = std::fmod(i / FS, 0.35);
        if (t < 1.3 && syl > 0.24 && syl < 0.33) { gIn += double(x[i]) * x[i]; gOut += double(b[0][i]) * b[0][i]; }  // fra le parole
    }
    CHECK(10 * std::log10(pIn / pOut) > 17, "pause giu' di %.1f dB (%lld pause)", 10 * std::log10(pIn / pOut), (long long)m.events[mPause]);
    CHECK(std::fabs(10 * std::log10(vOut / vIn)) < 0.3, "frasi %+.2f dB", 10 * std::log10(vOut / vIn));
    CHECK(std::fabs(10 * std::log10(gOut / gIn)) < 0.5, "pause corte fra le parole (sotto Shortest Pause) %+.2f dB", 10 * std::log10(gOut / gIn));
}

static void breathBelowTest() {
    std::printf("BREATH sotto la voce\n");
    std::vector<float> v = fakeVoice(8, 29);
    std::mt19937 rng(30);
    std::normal_distribution<double> g(0, 1);
    Biquad bp;
    bp.setBandpass(FS, 1500, 0.6);
    std::vector<float> x = v;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = i / FS, syl = std::fmod(t, 0.35);
        const int k = int(t / 0.35);
        const double n = g(rng);
        if (k % 4 == 1) x[i] = 0;
        x[i] += float(0.0003 * g(rng));
        if (k % 4 == 1 && syl > 0.05 && syl < 0.30) x[i] += float(0.1 * std::sin(kPi * (syl - 0.05) / 0.25) * bp.process(n));
        else bp.process(0);
    }
    auto brDb = [&](const std::vector<float>& y) {
        double s = 0; size_t n = 0;
        for (size_t i = size_t(2 * FS); i < y.size(); ++i) {
            const double t = i / FS, syl = std::fmod(t, 0.35);
            if (int(t / 0.35) % 4 == 1 && syl > 0.12 && syl < 0.23) { s += double(y[i]) * y[i]; ++n; }
        }
        return 10 * std::log10(s / std::max<size_t>(n, 1) + 1e-30);
    };
    double prev = 0;
    // respiri forti (~15 dB sotto la voce): con Below 24 scendono un poco, con Below 40 molto
    for (double below : {24.0, 40.0}) {
        Buf b = mono(x);
        Params p;
        p[pBreathOn] = 1; p[pBreathMode] = 1; p[pBreathBelow] = below;
        render(b, FS, p, layoutFor(1));
        const double r = brDb(x) - brDb(b[0]);
        // (la media dell'energia e' limitata dai fotogrammi ai bordi del respiro, che non si toccano)
        CHECK(r > 2 && r > prev + 2, "Below %.0f dB: respiri giu' di %.1f dB", below, r);
        prev = r;
    }
}

static void assistTest() {
    std::printf("ASSISTENTE\n");
    const char* what = "";
    std::vector<float> clean = voiceFor(10, 14, &what);
    std::printf("  (%s con ronzio a 60 Hz, fruscio a -44 dBFS e 30 click)\n", what);
    std::vector<float> x = clean;
    std::mt19937 rng(15);
    std::normal_distribution<double> g(0, 1);
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = i / FS;
        double h = 0;
        for (int k = 1; k <= 5; ++k) h += (0.01 / k) * std::sin(2 * kPi * k * 60.0 * t);
        x[i] += float(h + 0.0063 * g(rng));
    }
    for (int k = 0; k < 30; ++k) x[size_t(5000 + k * 15000)] += 0.6f;
    Assistant::Request rq;
    rq.audio = stereo(x);
    rq.fs = FS;
    rq.intent = Assistant::kAuto;
    rq.strength = 1;
    Assistant::Report r = Assistant::analyse(rq);
    CHECK(r.ok, "analisi riuscita (%s)", r.error.c_str());
    CHECK(r.params[pHumOn] > 0.5 && std::fabs(r.params[pHumFreq] - 60) < 0.3, "ronzio trovato a %.2f Hz (%d armoniche)", r.params[pHumFreq], int(r.params[pHumHarm]));
    CHECK(r.params[pNoiseOn] > 0.5, "rumore trovato: SNR %.1f dB, Reduction %.1f dB", r.snrDb, r.params[pNoiseRed]);
    CHECK(r.params[pClickOn] > 0.5, "click trovati: %.2f al secondo", r.clicksPerSec);
    CHECK(r.params[pClipOn] < 0.5, "nessun taglio segnalato");
    CHECK(r.params[pWindOn] < 0.5, "nessun vento segnalato (%.0f dB)", r.windDb);
    std::printf("        catena:");
    for (int mm = 0; mm < kNumModules; ++mm) if (r.params[moduleOnParam(mm)] > 0.5) std::printf(" %s", moduleKey(mm));
    std::printf("\n");
    // il restauro proposto: difetti giu' nelle pause, corpo della voce intatto nei passaggi forti (la voce non cala)
    Buf b = mono(x);
    render(b, FS, r.params, layoutFor(1), r.profile.valid() ? &r.profile : nullptr);
    double pin = 0, pout = 0;
    for (size_t st = size_t(FS * 2); st + 480 < clean.size(); st += 480)
        if (rmsDb(clean, st, st + 480) < -50)
            for (size_t i = st; i < st + 480; ++i) { pin += double(x[i]) * x[i]; pout += double(b[0][i]) * b[0][i]; }
    CHECK(10 * std::log10(pin / pout) > 6, "nelle pause ronzio e fruscio giu' di %.1f dB", 10 * std::log10(pin / pout));
    double worst = 0, mean = 0;
    for (double fc : {250.0, 500.0, 1000.0, 2000.0, 4000.0}) {
        Biquad h1, l1, h2, l2;
        h1.setHighpass(FS, fc / 1.414, 0.7); l1.setLowpass(FS, fc * 1.414, 0.7);
        h2.setHighpass(FS, fc / 1.414, 0.7); l2.setLowpass(FS, fc * 1.414, 0.7);
        double ec = 0, eo = 0;
        for (size_t st = 0; st + 480 < clean.size(); st += 480) {
            const bool loud = st >= size_t(FS * 2) && rmsDb(clean, st, st + 480) > -25;
            for (size_t i = st; i < st + 480; ++i) {
                const double c = l1.process(h1.process(clean[i])), o = l2.process(h2.process(b[0][i]));
                if (loud) { ec += c * c; eo += o * o; }
            }
        }
        const double d = 10 * std::log10(eo / ec);
        worst = std::min(worst, d);
        mean += d / 5;
    }
    CHECK(mean > -0.6 && worst > -1.5, "voce nei passaggi forti (250 Hz - 4 kHz): media %+.2f dB, ottava peggiore %+.2f dB", mean, worst);
    std::printf("        (errore sulla forma d'onda rispetto alla voce pulita: %.1f -> %.1f dB)\n", diffDb(clean, x, size_t(FS * 2)),
                diffDb(clean, b[0], size_t(FS * 2)));
}


// EDITOR: le selezioni toccano solo quello che c'e' dentro; annulla torna identico
static void editTest() {
    std::printf("EDITOR\n");
    std::mt19937 rng(7);
    std::normal_distribution<double> g(0, 0.1);
    std::vector<float> x(size_t(6 * FS));
    for (auto& v : x) v = float(g(rng));
    edit::Document d;
    d.set(Buf{x, x}, FS);
    const size_t a = size_t(2 * FS), b = size_t(4 * FS);
    // rettangolo 2-4 s, 1-4 kHz: silenzio
    edit::Selection s;
    s.t0 = 2; s.t1 = 4; s.f0 = 1000; s.f1 = 4000;
    std::string err;
    CHECK(d.apply("silence", s, edit::silence(), 0, 0, err), "si applica (%s)", err.c_str());
    const std::vector<float>& y = d.audio()[0];
    std::vector<float> mid(y.begin() + long(a + 4800), y.begin() + long(b - 4800)), ref(x.begin() + long(a + 4800), x.begin() + long(b - 4800));
    const double in0 = bandRms(ref, 1400, 2800), in1 = bandRms(mid, 1400, 2800);
    const double lo0 = bandRms(ref, 100, 500), lo1 = bandRms(mid, 100, 500);
    const double hi0 = bandRms(ref, 9000, 16000), hi1 = bandRms(mid, 9000, 16000);
    CHECK(in0 - in1 > 30, "dentro la banda: giu' di %.1f dB (> 30)", in0 - in1);
    CHECK(std::fabs(lo1 - lo0) < 0.3 && std::fabs(hi1 - hi0) < 0.3, "fuori dalla banda: basse %+.2f dB, alte %+.2f dB", lo1 - lo0, hi1 - hi0);
    std::vector<float> pre(y.begin(), y.begin() + long(a - 4096)), pre0(x.begin(), x.begin() + long(a - 4096));
    CHECK(diffDb(pre, pre0) < -200, "prima della selezione: identico (%.0f dB)", diffDb(pre, pre0));
    // forma libera (lazo) a triangolo
    edit::Selection l;
    l.shapes.push_back({{4.5, 6000}, {5.5, 6000}, {5.0, 12000}});
    CHECK(d.apply("lasso", l, edit::gain(-20), 0, 0, err), "lazo si applica");
    d.undo(); d.undo();
    CHECK(diffDb(d.audio()[0], x) < -200, "annulla due volte: identico all'originale");
    d.redo();
    CHECK(d.pos() == 1 && d.history().size() == 2, "ripeti: passo 1 di 2");
    // SPECTRAL REPAIR: un colpo di 3 kHz dentro il rumore sparisce
    std::vector<float> z = x;
    for (size_t i = size_t(3 * FS); i < size_t(3.1 * FS); ++i) z[i] += float(0.5 * std::sin(2 * kPi * 3000 * i / FS));
    edit::Document e;
    e.set(Buf{z}, FS);
    edit::Selection r;
    r.t0 = 2.98; r.t1 = 3.12; r.f0 = 2500; r.f1 = 3600;
    CHECK(e.apply("repair", r, edit::spectralRepair(edit::kAttenuate, 1.0), 0.5, 0.5, err), "SPECTRAL REPAIR si applica (%s)", err.c_str());
    std::vector<float> hit(e.audio()[0].begin() + long(3 * FS), e.audio()[0].begin() + long(3.1 * FS));
    std::vector<float> clean(x.begin() + long(3 * FS), x.begin() + long(3.1 * FS));
    std::vector<float> dirty(z.begin() + long(3 * FS), z.begin() + long(3.1 * FS));
    const double before = rmsDb(dirty), after = rmsDb(hit), base = rmsDb(clean);
    CHECK(after - base < 1.5, "colpo tolto: %.1f dBFS -> %.1f dBFS (rumore %.1f)", before, after, base);
    // profilo del rumore dal tratto
    edit::Selection nsel;
    nsel.t0 = 0; nsel.t1 = 1;
    NoiseProfile np = edit::learnProfile(d, nsel);
    double avg = 0;
    for (float v : np.db) avg += v;
    avg /= double(np.db.size());
    CHECK(np.valid() && std::fabs(avg - (20 * std::log10(0.1))) < 3, "LEARN: %.1f dB per bin (rumore bianco -20 dB)", avg);
}

// ---------------------------------------------------------------- seconda serie (1.2.0)
static double bandE(const std::vector<float>& x, double lo, double hi, size_t a, size_t b) {
    Biquad h1, h2, l1, l2;
    h1.setHighpass(FS, lo, 0.707); h2 = h1; l1.setLowpass(FS, hi, 0.707); l2 = l1;
    double s = 0;
    for (size_t i = 0; i < b; ++i) { const double y = l2.process(l1.process(h2.process(h1.process(x[i])))); if (i >= a) s += y * y; }
    return 10 * std::log10(s / double(b - a) + 1e-20);
}
static void windTest() {
    std::printf("DE-WIND\n");
    const char* what;
    std::vector<float> v = voiceFor(8, 31, &what);
    const size_t N = v.size();
    for (size_t i = size_t(5.2 * FS); i < size_t(7.2 * FS); ++i) v[i] = 0;  // una pausa vera
    std::mt19937 rng(5);
    std::normal_distribution<double> g;
    std::vector<float> w(N);
    double l1 = 0, l2 = 0, h = 0, env = 0.5, tg = 0.5, pw = 0, pv = 0;
    for (size_t i = 0; i < N; ++i) {
        if (i % 9600 == 0) tg = std::pow(std::fabs(g(rng)), 1.5);
        env += (tg - env) * 1.5e-4;
        l1 += (g(rng) - l1) * 0.006; l2 += (l1 - l2) * 0.02; h += (l2 - h) * 0.0015;
        w[i] = float((l2 - h) * (0.3 + env));
        pw += double(w[i]) * w[i]; pv += double(v[i]) * v[i];
    }
    const float k = float(std::sqrt(pv / pw));  // forte come la voce
    std::vector<float> in(N);
    for (size_t i = 0; i < N; ++i) in[i] = v[i] + k * w[i];
    Params p;
    p[pWindOn] = 1;
    Buf clean = mono(v), b = mono(in);
    render(clean, FS, p, layoutFor(1));
    render(b, FS, p, layoutFor(1));
    const size_t a0 = size_t(1.5 * FS), a1 = size_t(5 * FS), q0 = size_t(5.6 * FS), q1 = size_t(7 * FS);
    std::vector<float> ei(N), eo(N), ec(N);
    for (size_t i = 0; i < N; ++i) { ei[i] = in[i] - v[i]; eo[i] = b[0][i] - v[i]; ec[i] = clean[0][i] - v[i]; }
    const double vv = bandE(v, 20, 1000, a0, a1);
    CHECK(bandE(ec, 20, 20000, a0, a1) < vv - 25, "%s senza vento: cambia di %.1f dB rispetto alla voce", what, bandE(ec, 20, 20000, a0, a1) - vv);
    const double dp = bandE(in, 20, 1000, q0, q1) - bandE(b[0], 20, 1000, q0, q1);
    CHECK(dp > 14, "nelle pause il vento scende di %.1f dB", dp);
    const double dw = bandE(ei, 20, 1000, a0, a1) - bandE(eo, 20, 1000, a0, a1);
    CHECK(dw > 6, "dentro le parole l'errore scende di %.1f dB", dw);
    const double lo = bandE(b[0], 110, 500, a0, a1) - bandE(v, 110, 500, a0, a1);
    CHECK(lo > -1.5, "basse della voce %+.2f dB", lo);
    CHECK(bandE(eo, 2000, 20000, a0, a1) < bandE(v, 2000, 20000, a0, a1) - 20, "sopra 2 kHz non si tocca");
    Assistant::Request rq;
    rq.audio = {in}; rq.fs = FS; rq.intent = Assistant::kDialogue;
    const Assistant::Report r = Assistant::analyse(rq);
    rq.audio = {v};
    const Assistant::Report c = Assistant::analyse(rq);
    CHECK(r.params[pWindOn] > 0.5 && c.params[pWindOn] < 0.5, "l'assistente trova il vento (%.0f dB) e non lo inventa (%.0f dB)", r.windDb, c.windDb);
}

static void moreTest() {
    std::printf("EDITOR, seconda serie\n");
    std::string err;
    const char* what;
    std::mt19937 rng(8);
    std::normal_distribution<double> g;
    const std::vector<float> v = voiceFor(8, 41, &what);
    const size_t N = v.size();
    auto note = std::make_shared<std::string>();
    {  // INTERPOLATE: 5 ms mancanti dentro la voce
        edit::Document d;
        std::vector<float> x = v;
        double best = 0; size_t at = size_t(2 * FS);
        for (size_t i = size_t(FS); i + 4800 < N - size_t(FS); i += 480) { double e = 0; for (int j = 0; j < 2400; ++j) e += double(v[i + size_t(j)]) * v[i + size_t(j)]; if (e > best) { best = e; at = i + 1000; } }
        for (size_t i = at; i < at + 240; ++i) x[i] = 0.9f;
        d.set({x}, FS);
        edit::Selection s; s.fade = 0; s.t0 = (double(at) - 5) / FS; s.t1 = (double(at) + 245) / FS;
        CHECK(d.apply("int", s, edit::interpolate(), 0.15, 0.15, err), "INTERPOLATE si applica %s", err.c_str());
        double e = 0, r = 0;
        for (size_t i = at; i < at + 240; ++i) { const double q = d.audio()[0][i] - v[i]; e += q * q; r += double(v[i]) * v[i]; }
        CHECK(10 * std::log10(e / r) < -12, "5 ms ricostruiti nella %s: errore %.1f dB", what, 10 * std::log10(e / r));
        s.t1 = s.t0 + 0.2;
        CHECK(!d.apply("int", s, edit::interpolate(), 0.15, 0.15, err), "buco troppo lungo rifiutato");
        err.clear();
    }
    {  // AMBIENCE: buco in un rumore di stanza stereo
        std::vector<float> l(size_t(6 * FS)), r(l.size());
        double a = 0, b = 0;
        for (size_t i = 0; i < l.size(); ++i) { const double c = g(rng); a += (c + 0.5 * g(rng) - a) * 0.1; b += (c + 0.5 * g(rng) - b) * 0.1; l[i] = float(0.01 * a); r[i] = float(0.02 * b); }
        const size_t h0 = size_t(3 * FS), h1 = size_t(4 * FS);
        auto L = l, R = r;
        for (size_t i = h0; i < h1; ++i) L[i] = R[i] = 0;
        edit::Document d;
        d.set({L, R}, FS);
        edit::Selection s; s.t0 = 3; s.t1 = 4;
        CHECK(d.apply("amb", s, edit::ambience(false, 0), 3, 3, err), "AMBIENCE si applica %s", err.c_str());
        double worst = 0;
        for (int c = 0; c < 2; ++c) {
            const std::vector<float>& y = d.audio()[size_t(c)];
            for (auto f : {std::pair<double, double>{60, 300}, {300, 2000}, {2000, 12000}})
                worst = std::max(worst, std::fabs(bandE(y, f.first, f.second, h0 + 1000, h1 - 1000) - bandE(y, f.first, f.second, size_t(FS), h0 - 1000)));
        }
        CHECK(worst < 1.5, "il buco suona come la stanza: scarto massimo %.2f dB per banda", worst);
        double lr = 0, ll = 0, rr = 0;
        for (size_t i = h0 + 1000; i < h1 - 1000; ++i) { const double p = d.audio()[0][i], q = d.audio()[1][i]; lr += p * q; ll += p * p; rr += q * q; }
        CHECK(std::fabs(lr / std::sqrt(ll * rr) - 0.8) < 0.1, "larghezza stereo: correlazione %.2f (vera 0,80)", lr / std::sqrt(ll * rr));
    }
    {  // EQ MATCH: voce filtrata da riportare all'originale
        Biquad q; q.setHighpass(FS, 300, 0.7);
        Biquad t; t.setLowpass(FS, 3500, 0.7);
        std::vector<float> x(N);
        for (size_t i = 0; i < N; ++i) x[i] = float(0.5 * (0.3 * v[i] + 0.7 * t.process(q.process(v[i]))));
        edit::Document good, bad;
        good.set({v}, FS); bad.set({x}, FS);
        edit::Selection all;
        const auto ref = edit::eqSpectrum(good, all), before = edit::eqSpectrum(bad, all);
        auto dist = [&](const std::vector<double>& z) { auto c = edit::eqCurve(z, ref, 1, 60); double m = 0; int n = 0; for (int b = 10; b < 47; ++b) { m += std::fabs(c[size_t(b)]); ++n; } return m / n; };
        CHECK(bad.apply("eq", all, edit::eqMatch(ref, 1, 24, note), 0, 0, err), "EQ MATCH si applica %s (%s)", err.c_str(), note->c_str());
        CHECK(dist(edit::eqSpectrum(bad, all)) < 0.35 * dist(before), "distanza dal timbro voluto %.2f -> %.2f dB", dist(before), dist(edit::eqSpectrum(bad, all)));
    }
    {  // LOUDNESS
        edit::Document d;
        d.set({v, v}, FS);
        edit::Selection all;
        CHECK(d.apply("loud", all, edit::loudnessTo(-16, -1, note), 0, 0, err), "LOUDNESS si applica %s (%s)", err.c_str(), note->c_str());
        const double l = edit::loudness(d.audio(), FS, 0, N), p = edit::truePeakDb(d.audio(), 0, N);
        CHECK(std::fabs(l + 16) < 0.3 && p <= -0.95, "%.2f LUFS, %.2f dBTP (voluti -16 e -1)", l, p);
        std::vector<float> sine(size_t(5 * FS));
        for (size_t i = 0; i < sine.size(); ++i) sine[i] = float(std::sin(2 * kPi * 997 * double(i) / FS));
        CHECK(std::fabs(edit::loudness({sine}, FS, 0, sine.size()) + 3.01) < 0.05, "seno a 997 Hz a fondo scala: %.2f LUFS (BS.1770: -3,01)", edit::loudness({sine}, FS, 0, sine.size()));
    }
    {  // AZIMUTH: destro in ritardo di 7,3 campioni e 2 dB piu' basso
        std::vector<float> x(N, 0.f), n(N);
        for (auto& q : n) q = float(0.02 * g(rng));
        Biquad lp; lp.setLowpass(FS, 9000, 0.7);
        std::vector<float> m(N);
        for (size_t i = 0; i < N; ++i) m[i] = float(lp.process(v[i] + n[i]));
        for (size_t i = 64; i + 64 < N; ++i) { double s = 0; for (int j = -31; j <= 32; ++j) { const double t = j + 0.3; s += m[size_t(long(i) - 7 + j)] * std::sin(kPi * t) / (kPi * t) * (0.5 + 0.5 * std::cos(kPi * t / 33)); } x[i] = float(s * 0.7943); }
        edit::Document d;
        d.set({m, x}, FS);
        edit::Selection all;
        CHECK(d.apply("az", all, edit::azimuth(true, 0, 0, note), 0, 0, err), "AZIMUTH si applica %s (%s, veri +0,152 ms e -2 dB)", err.c_str(), note->c_str());
        double e0 = 0, e1 = 0, r = 0;
        for (size_t i = 4800; i + 4800 < N; ++i) { const double p = d.audio()[0][i], q = d.audio()[1][i]; e1 += (p - q) * (p - q); r += p * p; e0 += (double(m[i]) - x[i]) * (double(m[i]) - x[i]); }
        CHECK(10 * std::log10(e1 / r) < -35, "differenza fra i lati %.1f -> %.1f dB", 10 * std::log10(e0 / r), 10 * std::log10(e1 / r));
    }
    {  // PHASE: andata e ritorno, e AUTO che abbassa il picco di una voce asimmetrica
        edit::Document d;
        d.set({v}, FS);
        edit::Selection all;
        CHECK(d.apply("ph", all, edit::phaseRotate(false, 60), 0, 0, err) && d.apply("ph", all, edit::phaseRotate(false, -60), 0, 0, err), "PHASE si applica");
        CHECK(diffDb(v, d.audio()[0], 20000) < -30, "+60 e -60 gradi: differenza %.1f dB", diffDb(v, d.audio()[0], 20000));
        std::vector<float> x(N);
        for (size_t i = 0; i < N; ++i) { double s = 0; for (int h = 1; h < 12; ++h) s += std::cos(2 * kPi * 150 * h * double(i) / FS) / h; x[i] = float(0.2 * s); }
        d.set({x}, FS);
        CHECK(d.apply("ph", all, edit::phaseRotate(true, 0, note), 0, 0, err), "PHASE AUTO: %s", note->c_str());
        double p0 = 0, p1 = 0;
        for (size_t i = 4800; i + 4800 < N; ++i) { p0 = std::max(p0, double(std::fabs(x[i]))); p1 = std::max(p1, double(std::fabs(d.audio()[0][i]))); }
        CHECK(linToDb(p1) < linToDb(p0) - 2, "picco %.1f -> %.1f dB", linToDb(p0), linToDb(p1));
    }
    if (!findDemucsModel("").empty()) {  // VOICE ISOLATE
        std::vector<float> m(N), x(N);
        double pm = 0, pv = 0;
        for (size_t i = 0; i < N; ++i) {
            const double t = double(i) / FS, c = int(t * 2) % 4, f = c == 0 ? 130.8 : c == 1 ? 174.6 : c == 2 ? 196 : 164.8, e = std::exp(-4 * std::fmod(t, 0.5));
            m[i] = float(e * (std::sin(2 * kPi * f * t) + 0.6 * std::sin(2 * kPi * f * 1.26 * t) + 0.5 * std::sin(2 * kPi * f * 1.5 * t) + 0.4 * std::sin(2 * kPi * 2 * f * t)) + 0.3 * std::exp(-60 * std::fmod(t, 0.25)) * g(rng));
            pm += double(m[i]) * m[i]; pv += double(v[i]) * v[i];
        }
        for (size_t i = 0; i < N; ++i) { m[i] *= float(std::sqrt(pv / pm)); x[i] = v[i] + m[i]; }
        edit::Document d;
        d.set({x}, FS);
        edit::Selection all;
        auto cache = std::make_shared<edit::VoiceCache>();
        CHECK(d.apply("iso", all, edit::voiceIsolate("", 0, 0, cache), 0, 0, err), "VOICE ISOLATE si applica %s", err.c_str());
        CHECK(diffDb(x, d.audio()[0], 100) < -120, "voce e resto a 0 dB: identico (%.0f dB)", diffDb(x, d.audio()[0], 100));
        CHECK(d.undo() && d.apply("iso", all, edit::voiceIsolate("", 0, -60, cache), 0, 0, err), "solo la voce");
        double e0 = 0, e1 = 0;
        for (size_t i = 0; i < N; ++i) { const double q = d.audio()[0][i] - v[i]; e1 += q * q; e0 += double(m[i]) * m[i]; }
        CHECK(10 * std::log10(pv / e1) > 8, "%s e musica alla pari: la voce esce %.1f dB sopra l'errore (prima %.1f)", what, 10 * std::log10(pv / e1), 10 * std::log10(pv / e0));
        bool stopped = !edit::voiceIsolate("", 0, -60, nullptr, [](double) { return false; })(*std::make_unique<Buf>(Buf{x}), FS, 0, N, err);
        CHECK(stopped && err == "cancelled", "si puo' interrompere");
    } else std::printf("  (VOICE ISOLATE: modello non trovato, prova saltata)\n");
}

// energia (dB) per fotogrammi di 10 ms in una banda
static std::vector<double> frames10(const std::vector<float>& x, double f0, double f1) {
    Biquad h, l, h2, l2;
    h.setHighpass(FS, f0, 0.7); l.setLowpass(FS, std::min(f1, 0.49 * FS), 0.7); h2 = h; l2 = l;
    std::vector<double> e(x.size() / 480, 0.0);
    for (size_t i = 0; i < e.size() * 480; ++i) { const double y = l2.process(l.process(h2.process(h.process(x[i])))); e[i / 480] += y * y / 480; }
    return e;
}
static double sdr(const std::vector<float>& ref, const std::vector<float>& x, size_t a = 0) {
    double r = 0, e = 0;
    for (size_t i = a; i < std::min(ref.size(), x.size()); ++i) { r += double(ref[i]) * ref[i]; e += (double(x[i]) - ref[i]) * (double(x[i]) - ref[i]); }
    return 10 * std::log10(r / (e + 1e-30));
}
static void dump(const char* name, const Buf& x) {  // RESTAURO_DUMP=cartella: per riascoltare
    const char* d = std::getenv("RESTAURO_DUMP");
    if (!d) return;
    WavData w; w.sampleRate = FS; w.ch = x;
    std::string e;
    writeWav(std::string(d) + "/" + name + ".wav", w, 24, e);
}
static std::vector<float> fakeMusic(double secs, std::vector<float>* right = nullptr) {
    std::mt19937 rng(77);
    std::normal_distribution<double> g;
    const size_t N = size_t(secs * FS);
    std::vector<float> m(N);
    if (right) right->assign(N, 0.f);
    const double ch[4][4] = {{130.81, 164.81, 196.0, 261.63}, {110, 146.83, 174.61, 220}, {98, 123.47, 146.83, 196}, {130.81, 155.56, 196, 233.08}};
    for (size_t i = 0; i < N; ++i) {
        const double t = double(i) / FS, u = std::fmod(t, 1.5), e = std::min(1.0, u * 60) * std::exp(-0.9 * u);
        double l = 0, r = 0;
        for (int k = 0; k < 4; ++k) for (int h = 1; h < 7; ++h) { const double v = std::sin(2 * kPi * ch[int(t / 1.5) % 4][k] * h * t + k) / h / h; l += v * (k % 2 ? 0.8 : 0.3); r += v * (k % 2 ? 0.3 : 0.8); }
        const double d = 0.5 * std::exp(-50 * std::fmod(t, 0.375)) * g(rng);
        m[i] = float(0.12 * (l * e + d));
        if (right) (*right)[i] = float(0.12 * (r * e + 0.5 * std::exp(-50 * std::fmod(t, 0.375)) * g(rng)));
    }
    return m;
}

// ondeggiamento vero, dal pilota a 15 kHz nel secondo canale: fase contro il tempo
static std::pair<double,double> pilota(const std::vector<float>& x, double fs) {
    const int H = 96; std::vector<double> ph; double last = 0, acc = 0;
    for (size_t s = 0; s + 960 <= x.size(); s += H) { std::complex<double> z = 0; for (int j = 0; j < 960; ++j) z += double(x[s + size_t(j)]) * (0.5 - 0.5 * std::cos(2 * kPi * j / 960)) * std::polar(1.0, -2 * kPi * 15000 * double(s + size_t(j)) / fs); double a = std::arg(z), d = a - last; d -= 2 * kPi * std::round(d / (2 * kPi)); acc += d; last = a; ph.push_back(acc / (2 * kPi * 15000)); }
    // velocita' relativa, parte lenta (media 0,15 s) e svelta, senza i bordi
    std::vector<double> v; for (size_t i = 1; i < ph.size(); ++i) v.push_back((ph[i] - ph[i - 1]) * fs / H);
    double m = 0, sl = 0, ft = 0; size_t n = 0; for (double q : v) m += q / double(v.size());
    for (size_t i = 200; i + 200 < v.size(); ++i) { double s = 0; for (size_t j = i - 36; j <= i + 36; ++j) s += v[j] / 73; sl += (s - m) * (s - m); ft += (v[i] - s) * (v[i] - s); ++n; }
    return {100 * std::sqrt(sl / double(n)), 100 * std::sqrt(ft / double(n))};
}

static void thirdTest() {
    std::printf("EDITOR, terza serie\n");
    std::string err;
    const char* what;
    std::mt19937 rng(9);
    std::normal_distribution<double> g;
    std::uniform_real_distribution<double> un;
    const std::vector<float> v = voiceFor(12, 41, &what);
    const size_t N = v.size();
    const edit::Selection all;
    auto note = std::make_shared<std::string>();
    double pv = 0;
    for (float q : v) pv += double(q) * q;
    if (!findDemucsModel("").empty()) {  // DE-RUSTLE: folate di fruscio largo (200 Hz - 5 kHz) sulla voce e nelle pause
        std::vector<float> r(N, 0.f);
        Biquad hp, lp; hp.setHighpass(FS, 250, 0.7); lp.setLowpass(FS, 3500, 0.5);
        double env = 0, tgt = 0;
        for (size_t i = 0; i < N; ++i) {
            if (i % 480 == 0) tgt = std::fmod(double(i) / FS, 1.7) < 0.55 && un(rng) < 0.7 ? 0.3 + un(rng) : 0;
            env += (tgt - env) * 0.004;
            r[i] = float(lp.process(hp.process(env * g(rng) * (un(rng) < 0.3 ? 2.5 : 0.6))));
        }
        double pr = 0;
        for (float q : r) pr += double(q) * q;
        std::vector<float> x(N), room(N);
        Biquad rl; rl.setLowpass(FS, 1500, 0.7);
        for (size_t i = 0; i < N; ++i) { r[i] *= float(std::sqrt(pv / pr) * 0.5); room[i] = float(0.0012 * rl.process(g(rng)) * 3); x[i] = v[i] + r[i] + room[i]; }
        std::vector<float> good(N);
        for (size_t i = 0; i < N; ++i) good[i] = v[i] + room[i];
        edit::Document d;
        d.set({x}, FS);
        auto cache = std::make_shared<edit::VoiceCache>();
        CHECK(d.apply("rustle", all, edit::deRustle("", 0.5, 24, 6000, cache, {}, note), 0, 0, err), "DE-RUSTLE si applica %s (%s)", err.c_str(), note->c_str());
        const std::vector<float>& y = d.audio()[0];
        dump("rustle-in", {x}); dump("rustle-out", {y});
        const auto ev = frames10(v, 100, 12000), er = frames10(r, 100, 12000), ey = frames10(y, 100, 12000), ex = frames10(x, 100, 12000);
        double vm = 0, a = 0, b = 0; for (double q : ev) vm = std::max(vm, q);
        for (size_t i = 0; i < ev.size(); ++i) if (ev[i] < vm * 3e-4 && er[i] > 20 * ev[i]) { a += ex[i]; b += ey[i]; }
        CHECK(sdr(good, y) > sdr(good, x) + 4, "%s: errore da %.1f a %.1f dB sotto la voce", what, sdr(good, x), sdr(good, y));
        if (a > 0) CHECK(10 * std::log10(b / a) < -12, "fruscio nelle pause: %.1f dB", 10 * std::log10(b / a));
        edit::Document c;
        c.set({v}, FS);
        CHECK(c.apply("rustle", all, edit::deRustle("", 0.5, 24, 6000), 0, 0, err) && sdr(v, c.audio()[0]) > 22, "voce senza fruscio: cambia di %.1f dB", -sdr(v, c.audio()[0]));
    } else std::printf("  (DE-RUSTLE: modello non trovato, prova saltata)\n");
    {  // DE-BLEED: la musica entra nel microfono della voce con ritardo, stanza e filtro; nel riferimento c'e' un po' di voce
        std::vector<float> mr, ml = fakeMusic(12, &mr), bl(N, 0.f), x(N), rl(N), rr(N);
        std::vector<float> ir(size_t(0.12 * FS), 0.f);
        for (size_t i = size_t(0.011 * FS); i < ir.size(); ++i) ir[i] = float((i == size_t(0.011 * FS) ? 1.0 : 0.09 * g(rng)) * std::exp(-double(i) / FS / 0.025));
        for (size_t k = 0; k < ir.size(); ++k) if (ir[k] != 0) for (size_t i = k; i < N; ++i) bl[i] += ir[k] * (0.7f * ml[i - k] + 0.4f * mr[i - k]);
        double pb = 0, pm = 0;
        for (float q : bl) pb += double(q) * q;
        for (float q : ml) pm += double(q) * q;
        const float back = float(0.06 * std::sqrt(pm / pv));  // la voce nel microfono della musica: -24 dB
        for (size_t i = 0; i < N; ++i) {
            bl[i] *= float(std::sqrt(pv / pb) * 0.5);
            x[i] = v[i] + bl[i];
            rl[i] = ml[i] + (i > 500 ? back * v[i - 500] : 0.f); rr[i] = mr[i] + (i > 500 ? back * v[i - 500] : 0.f);
        }
        auto ref = std::make_shared<edit::Reference>();
        ref->audio = {rl, rr}; ref->fs = FS;
        edit::Document d;
        d.set({x}, FS);
        CHECK(d.apply("bleed", all, edit::deBleed(ref, 1, 24, 0, {}, note), 0, 0, err), "DE-BLEED si applica %s (%s)", err.c_str(), note->c_str());
        const std::vector<float>& y = d.audio()[0];
        dump("bleed-in", {x}); dump("bleed-out", {y});
        CHECK(sdr(v, y) > sdr(v, x) + 7, "%s: errore da %.1f a %.1f dB sotto la voce", what, sdr(v, x), sdr(v, y));
        const auto ev = frames10(v, 80, 12000), eb = frames10(bl, 80, 12000), ey = frames10(y, 80, 12000);
        double vm = 0, a = 0, b = 0; for (double q : ev) vm = std::max(vm, q);
        for (size_t i = 0; i < ev.size(); ++i) if (ev[i] < vm * 3e-4 && ev[i] < 0.05 * eb[i]) { a += eb[i]; b += ey[i]; }
        if (a > 0) CHECK(10 * std::log10(b / a) < -10, "rientro nelle pause: %.1f dB", 10 * std::log10(b / a));
        // a 44,1 kHz e spostato di 1 s nel progetto
        auto off = std::make_shared<edit::Reference>(*ref);
        for (auto& c : off->audio) c.insert(c.begin(), size_t(FS), 0.f);
        off->start = 1;
        d.undo();
        CHECK(d.apply("bleed", all, edit::deBleed(off, 1, 24, 0, {}, note), 0, 0, err) && sdr(v, d.audio()[0]) > sdr(v, x) + 7, "traccia che comincia prima: %.1f dB", sdr(v, d.audio()[0]));
        // tracce sfasate di 120 ms (registratori diversi): le rimette insieme da solo; una traccia che non c'entra non fa danni
        auto late = std::make_shared<edit::Reference>(*ref);
        for (auto& c : late->audio) c.erase(c.begin(), c.begin() + long(0.12 * FS));
        d.undo();
        CHECK(d.apply("bleed", all, edit::deBleed(late, 1, 24, 0, {}, note), 0, 0, err) && sdr(v, d.audio()[0]) > sdr(v, x) + 7, "tracce sfasate di 120 ms: %.1f dB (%s)", sdr(v, d.audio()[0]), note->c_str());
        auto other = std::make_shared<edit::Reference>();
        std::vector<float> un2(N);
        for (float& q : un2) q = float(0.1 * g(rng));
        other->audio = {un2}; other->fs = FS;
        d.undo();
        CHECK(d.apply("bleed", all, edit::deBleed(other, 1, 24, 0, {}, note), 0, 0, err) && sdr(x, d.audio()[0]) > 20, "traccia che non c'entra: cambia di %.1f dB (%s)", -sdr(x, d.audio()[0]), note->c_str());
    }
    {  // CENTER EXTRACT: voce al centro, musica larga
        std::vector<float> r, l = fakeMusic(12, &r), L(N), R(N);
        std::vector<float> n1(N), n2(N);
        for (size_t i = 0; i < N; ++i) { n1[i] = l[i] - 0.5f * r[i]; n2[i] = r[i] - 0.5f * l[i]; L[i] = v[i] + n1[i]; R[i] = v[i] + n2[i]; }
        edit::Document d;
        d.set({L, R}, FS);
        CHECK(d.apply("c", all, edit::centerExtract(0, 0, 0.5), 0, 0, err) && diffDb(L, d.audio()[0], 1000) < -100, "CENTER EXTRACT a 0 dB: identico (%.0f dB)", diffDb(L, d.audio()[0], 1000));
        d.undo();
        d.apply("c", all, edit::centerExtract(0, -60, 0.5), 0, 0, err);
        CHECK(sdr(v, d.audio()[0]) > sdr(v, L) + 4, "centro da solo: errore da %.1f a %.1f dB sotto la voce", sdr(v, L), sdr(v, d.audio()[0]));
        dump("centro", d.audio());
        d.undo();
        d.apply("c", all, edit::centerExtract(-60, 0, 0.5), 0, 0, err);
        double e = 0;
        for (size_t i = 0; i < N; ++i) e += std::pow(double(d.audio()[0][i]) - n1[i], 2);
        CHECK(10 * std::log10(e / pv) < -6, "centro spento: della voce resta %.1f dB", 10 * std::log10(e / pv));
    }
    {  // DECONSTRUCT: accordo, soffio, colpi
        std::vector<float> t(N), n(N), h(N), x(N);
        Biquad hp; hp.setHighpass(FS, 800, 0.7);
        for (size_t i = 0; i < N; ++i) {
            const double s = double(i) / FS;
            t[i] = float(0.08 * (std::sin(2 * kPi * 220 * s) + std::sin(2 * kPi * 277.2 * s) + std::sin(2 * kPi * 1318.5 * s)));
            n[i] = float(0.01 * g(rng));
            h[i] = float(hp.process(0.6 * std::exp(-900 * std::fmod(s, 0.5)) * g(rng)));
            x[i] = t[i] + n[i] + h[i];
        }
        edit::Document d;
        d.set({x}, FS);
        CHECK(d.apply("d", all, edit::deconstruct(0, 0.0001, 0), 0, 0, err) && diffDb(x, d.audio()[0], 1000) < -70, "DECONSTRUCT a zero: identico (%.0f dB)", diffDb(x, d.audio()[0], 1000));
        auto only = [&](double a, double b, double c) { d.undo(); d.apply("d", all, edit::deconstruct(a, b, c), 0, 0, err); return d.audio()[0]; };
        const auto yt = only(0, -60, -60), yn = only(-60, 0, -60), yh = only(-60, -60, 0);
        CHECK(sdr(t, yt, 9600) > 18, "note da sole: %.1f dB sopra l'errore (erano %.1f)", sdr(t, yt, 9600), sdr(t, x, 9600));
        CHECK(sdr(h, yh, 9600) > 8, "colpi da soli: %.1f dB (erano %.1f)", sdr(h, yh, 9600), sdr(h, x, 9600));
        CHECK(std::fabs(bandE(yn, 3000, 15000, 9600, N - 9600) - bandE(n, 3000, 15000, 9600, N - 9600)) < 3, "soffio da solo: livello %+.1f dB rispetto al vero", bandE(yn, 3000, 15000, 9600, N - 9600) - bandE(n, 3000, 15000, 9600, N - 9600));
    }
    {  // WOW & FLUTTER: musica letta a velocita' che ondeggia
        const std::vector<float> m = fakeMusic(14);
        auto warp = [&](double wow, double flut) {
            std::vector<float> y(N);
            double p = 100;
            for (size_t i = 0; i < N; ++i) {
                const double t = double(i) / FS;
                const size_t k = size_t(p); const double f = p - double(k);
                double s = 0;
                for (int j = -15; j <= 16; ++j) { const double q = j - f; s += m[std::min(m.size() - 1, k + size_t(std::max(0L, long(j) + 0L + (long(k) + j < 0 ? -long(k) : 0))) - (j < 0 ? size_t(-j) : 0))] * (std::fabs(q) < 1e-9 ? 1 : std::sin(kPi * q) / (kPi * q)) * (0.5 + 0.5 * std::cos(kPi * q / 17)); }
                y[i] = float(s);
                p += 1 + wow * std::sin(2 * kPi * 0.9 * t) + flut * std::sin(2 * kPi * 7 * t);
            }
            return y;
        };
        // ondeggiamento vero: un pilota a 15 kHz nel secondo canale (la ricerca si ferma a 6 kHz e non lo vede)
        std::vector<float> still = warp(0, 0), x = warp(0.006, 0.0015), pil(N);
        double pp = 0;
        for (size_t i = 0; i < N; ++i) { const double t = double(i) / FS; pil[i] = float(0.001 * std::sin(2 * kPi * 15000 * pp / FS)); pp += 1 + 0.006 * std::sin(2 * kPi * 0.9 * t) + 0.0015 * std::sin(2 * kPi * 7 * t); }
        edit::Document d;
        d.set({x, pil}, FS);
        const auto m0 = pilota(d.audio()[1], FS);
        CHECK(d.apply("w", all, edit::wowFlutter(0, 1, note), 0, 0, err), "WOW & FLUTTER si applica %s (%s)", err.c_str(), note->c_str());
        const auto m1 = pilota(d.audio()[1], FS);
        CHECK(m1.first < m0.first * 0.4 && m1.second < m0.second * 0.75, "ondeggiamento vero: wow da %.2f a %.2f %%, flutter da %.2f a %.2f %%", m0.first, m1.first, m0.second, m1.second);
        edit::Document q;
        q.set({still}, FS);
        CHECK(q.apply("w", all, edit::wowFlutter(0, 1, note), 0, 0, err) && q.audio()[0] == still, "musica ferma: non si tocca (%s)", note->c_str());
        dump("wow-in", {x}); dump("wow-out", d.audio());
    }
    for (double cut : {3400.0, 8000.0}) {  // SPECTRAL RECOVERY: voce tagliata di netto
        std::vector<float> x(v);
        Biquad q[6];
        for (int k = 0; k < 6; ++k) q[k].setLowpass(FS, cut, 1 / (2 * std::cos(kPi * (2 * k + 1) / 24)));
        for (int pass = 0; pass < 2; ++pass) { for (auto& b : q) b.reset(); for (float& s : x) { double y = s; for (auto& b : q) y = b.process(y); s = float(y); } std::reverse(x.begin(), x.end()); }
        edit::Document d;
        d.set({x}, FS);
        const double f = edit::findCutoff({x}, FS, 0, N);
        CHECK(std::fabs(f / cut - 1) < 0.12, "taglio a %.0f Hz trovato: %.0f", cut, f);
        CHECK(d.apply("r", all, edit::spectralRecovery(0, 16000, 0, note), 0, 0, err), "SPECTRAL RECOVERY si applica %s (%s)", err.c_str(), note->c_str());
        const std::vector<float>& y = d.audio()[0];
        char nm[32]; std::snprintf(nm, sizeof nm, "recovery-%d", int(cut)); dump(nm, {y});
        for (auto bd : {std::pair<double, double>{cut * 1.15, cut * 1.6}, {cut * 1.6, std::min(16000.0, cut * 2.3)}}) {
            const auto et = frames10(v, bd.first, bd.second), ey = frames10(y, bd.first, bd.second), all0 = frames10(v, 100, 16000);
            double mx = 0, dv = 0, ab = 0; int c = 0;
            for (double e : all0) mx = std::max(mx, e);
            for (size_t i = 0; i < et.size(); ++i) if (all0[i] > mx * 1e-4) { const double z = 10 * std::log10((ey[i] + 1e-12) / (et[i] + 1e-12)); dv += z; ab += std::fabs(z); ++c; }
            CHECK(std::fabs(dv / c) < 5 && ab / c < 9, "%.1f-%.1f kHz: in media %+.1f dB dal vero, scarto medio %.1f dB", bd.first / 1000, bd.second / 1000, dv / c, ab / c);
        }
    }
    CHECK(edit::findCutoff({v}, FS, 0, N) == 0, "voce intera: nessun taglio inventato (%.0f)", edit::findCutoff({v}, FS, 0, N));
    {  // note tenute: le armoniche finiscono di colpo a 4.4 kHz, ma sopra c'e' l'aria della stanza fino in cima
        std::vector<float> s(size_t(6 * FS));
        std::mt19937 r(9); std::normal_distribution<double> g;
        for (size_t i = 0; i < s.size(); ++i) { double y = 4e-4 * g(r); for (int h = 1; h <= 14; ++h) y += 0.1 / h * std::sin(2 * kPi * 311 * h * double(i) / FS); s[i] = float(y); }
        CHECK(edit::findCutoff({s}, FS, 0, s.size()) == 0, "note tenute: nessun taglio inventato (%.0f)", edit::findCutoff({s}, FS, 0, s.size()));
    }
    {  // TIME & PITCH
        std::vector<float> s(size_t(4 * FS));
        for (size_t i = 0; i < s.size(); ++i) s[i] = float(0.2 * std::sin(2 * kPi * 440 * double(i) / FS));
        auto freq = [&](const std::vector<float>& y, size_t a, size_t b) { double z0 = -1, z1 = 0; int n = 0; for (size_t i = a + 1; i < b; ++i) if (y[i - 1] < 0 && y[i] >= 0) { const double t = double(i) - y[i] / (y[i] - y[i - 1]); if (z0 < 0) z0 = t; else ++n; z1 = t; } return n * FS / (z1 - z0); };
        edit::Document d;
        for (bool voice : {false, true}) {
            d.set({s}, FS);
            edit::Selection q; q.stretch = 1.3;
            CHECK(d.apply("t", q, edit::timePitch(1.3, 0, voice), 0, 0, err) && d.frames() == size_t(std::llround(1.3 * double(s.size()))), "TIME 130%%: %zu campioni %s", d.frames(), err.c_str());
            const double f = freq(d.audio()[0], 20000, d.frames() - 20000), lv = bandE(d.audio()[0], 300, 600, 20000, d.frames() - 20000) - bandE(s, 300, 600, 20000, s.size() - 20000);
            CHECK(std::fabs(f - 440) < 0.05 && std::fabs(lv) < 0.3, "la nota resta a %.2f Hz, livello %+.2f dB", f, lv);
            CHECK(d.undo() && d.frames() == s.size() && d.audio()[0] == s && d.redo() && d.frames() > s.size() && d.undo(), "annulla e ripeti con la durata che cambia");
            CHECK(d.apply("p", all, edit::timePitch(1, 3, voice), 0, 0, err) && d.frames() == s.size(), "PITCH +3");
            const double f3 = freq(d.audio()[0], 20000, s.size() - 20000), w3 = 440 * std::exp2(0.25);
            CHECK(std::fabs(1200 * std::log2(f3 / w3)) < 1, "%.2f Hz (voluti %.2f)", f3, w3);
        }
        // un tratto in mezzo: prima e dopo restano identici
        d.set({v}, FS);
        edit::Selection q; q.t0 = 3; q.t1 = 5; q.stretch = 0.8;
        CHECK(d.apply("t", q, edit::timePitch(0.8, 0, true), 0.3, 0.3, err), "TIME 80%% su due secondi %s", err.c_str());
        const std::vector<float>& y = d.audio()[0];
        const size_t sh = size_t(std::llround(0.4 * FS));
        bool same = y.size() == N - sh;
        for (size_t i = 0; same && i < size_t(3 * FS); ++i) same = y[i] == v[i];
        for (size_t i = size_t(5 * FS); same && i < N; ++i) same = y[i - sh] == v[i];
        CHECK(same, "il resto del file non cambia, solo si sposta");
        dump("tempo", {y});
        // timbro: +5 semitoni con VOICE, le formanti restano
        auto tilt = [&](const std::vector<float>& z) { edit::Document q2; q2.set({z}, FS); const auto a = edit::eqSpectrum(q2, all); return std::vector<double>(a.begin() + 24, a.begin() + 46); };  // 640 Hz - 8 kHz, sesti d'ottava
        auto dist = [&](const std::vector<float>& z) { const auto p = tilt(v), r = tilt(z); double m = 0, e = 0; for (size_t i = 0; i < p.size(); ++i) m += (r[i] - p[i]) / double(p.size()); for (size_t i = 0; i < p.size(); ++i) e += std::fabs(r[i] - p[i] - m) / double(p.size()); return e; };
        d.set({v}, FS); d.apply("p", all, edit::timePitch(1, 5, true), 0, 0, err);
        const double dv = dist(d.audio()[0]), lv = bandE(d.audio()[0], 100, 10000, 4800, N - 4800) - bandE(v, 100, 10000, 4800, N - 4800);
        dump("pitch5-voce", d.audio());
        d.undo(); d.apply("p", all, edit::timePitch(1, 5, false), 0, 0, err);
        CHECK(dv < 0.6 * dist(d.audio()[0]) && std::fabs(lv) < 1.5, "+5 semitoni: timbro spostato di %.1f dB con VOICE, %.1f senza (livello %+.1f dB)", dv, dist(d.audio()[0]), lv);
        bool stop = !edit::timePitch(1.5, 0, true, [](double) { return false; })(*std::make_unique<Buf>(Buf{v}), FS, 0, N, err);
        CHECK(stop && err == "cancelled", "si puo' interrompere");
    }
}

// nota di chitarra: corda di Karplus e Strong
static void pluck(std::vector<float>& x, double at, double hz, double len, double amp, std::mt19937& rng) {
    std::uniform_real_distribution<double> un(-1, 1);
    const size_t a = size_t(at * FS), n = std::min(size_t(len * FS), x.size() - a);
    const double T = FS / hz - 0.5;
    const size_t Ti = size_t(T);
    const double fr = T - double(Ti);
    std::vector<double> b(Ti + 2, 0.0), y(n + Ti + 3, 0.0);
    double lp = 0;
    for (size_t i = 0; i < Ti; ++i) { lp += 0.5 * (un(rng) - lp); y[i] = lp; }
    for (size_t i = Ti + 2; i < y.size(); ++i) { auto rd = [&](size_t k) { return y[k] * (1 - fr) + y[k - 1] * fr; }; y[i] = 0.4985 * (rd(i - Ti) + rd(i - Ti - (i > Ti + 2 ? 1 : 0))); }
    for (size_t i = 0; i < n; ++i) x[a + i] += float(amp * y[i + 2] * std::min(1.0, double(n - i) / 960));
}

static void fourthTest() {
    std::printf("EDITOR, quarta serie\n");
    std::string err;
    const char* what;
    std::mt19937 rng(17);
    std::normal_distribution<double> g;
    std::uniform_real_distribution<double> un;
    const std::vector<float> v = voiceFor(12, 43, &what);
    const size_t N = v.size();
    const edit::Selection all;
    auto note = std::make_shared<std::string>();
    auto tone = [&](double hz, double a, double b, double grow, double lev) {  // un innesco: parte da niente, cresce, resta, si spegne
        std::vector<float> x(N, 0.f);
        for (size_t i = size_t(a * FS); i < size_t(b * FS); ++i) {
            const double t = double(i) / FS;
            x[i] = float(lev * std::min(1.0, std::pow(10.0, -2 + 2 * (t - a) / grow)) * std::min(1.0, (b - t) / 0.05) * std::sin(2 * kPi * hz * t));
        }
        return x;
    };
    {  // DE-FEEDBACK
        std::vector<float> x = v;
        const double hz[3] = {2350, 780.5, 5210};
        const double lv = dbToLin(rmsDb(v)) * 1.4;
        const std::vector<float> h[3] = {tone(hz[0], 2, 4.5, 1.0, lv * 1.5), tone(hz[1], 6, 8, 0.7, lv), tone(hz[2], 7, 11, 1.5, lv * 0.6)};
        for (auto& q : h) for (size_t i = 0; i < N; ++i) x[i] += q[i];
        edit::Document d;
        d.set({x}, FS);
        CHECK(d.apply("f", all, edit::deFeedback(0.5, 40, note), 0, 0, err), "DE-FEEDBACK si applica %s (%s)", err.c_str(), note->c_str());
        const std::vector<float>& y = d.audio()[0];
        dump("feedback-in", {x}); dump("feedback-out", {y});
        const auto r = edit::findRings({x}, FS, 0.5);
        int ok = 0;
        for (double f : hz) for (auto& q : r) if (std::fabs(q.hz - f) < 2) { ++ok; break; }
        CHECK(ok == 3, "inneschi trovati %d su 3 (in tutto %zu)", ok, r.size());
        CHECK(sdr(v, y) > sdr(v, x) + 14, "%s: errore da %.1f a %.1f dB sotto la voce", what, sdr(v, x), sdr(v, y));
        std::vector<float> df(N);
        for (size_t i = 0; i < N; ++i) df[i] = y[i] - v[i];
        const double a = bandE(h[0], 2330, 2370, size_t(3 * FS), size_t(4.4 * FS)), b = bandE(df, 2330, 2370, size_t(3 * FS), size_t(4.4 * FS));
        CHECK(b - a < -22, "il fischio a 2350 Hz scende di %.1f dB", a - b);
        // niente falsi allarmi: voce, musica, canto tenuto
        std::vector<float> sing(N, 0.f), mr, ml = fakeMusic(12, &mr);
        for (size_t i = 0; i < N; ++i) { const double t = double(i) / FS, n3 = std::floor(t / 1.5), f = 220 * std::exp2(std::fmod(n3 * 5, 12) / 12), e = std::min({1.0, std::fmod(t, 1.5) / 0.08, (1.5 - std::fmod(t, 1.5)) / 0.1}); for (int k = 1; k < 12; ++k) sing[i] += float(0.1 * e / k * std::sin(2 * kPi * f * k * t)); }
        auto same = [&](const std::vector<float>& z, const char* w) { edit::Document q; q.set({z}, FS); q.apply("f", all, edit::deFeedback(0.5, 40, note), 0, 0, err); CHECK(sdr(z, q.audio()[0]) > 25, "%s senza inneschi: cambia di %.1f dB (%s)", w, -sdr(z, q.audio()[0]), note->c_str()); };
        same(v, what); same(ml, "musica"); same(sing, "note tenute");
        std::mt19937 r2(5);
        std::vector<float> pad(N, 0.f);  // accordi di sinusoidi tenute: niente armoniche, ferme, ma non crescono a lungo
        for (size_t i = 0; i < N; ++i) { const double t = double(i) / FS, p = std::fmod(t, 2.0), e = std::min({1.0, p / 0.15, (2.0 - p) / 0.2}); for (int k : {0, 3, 7, 10}) pad[i] += float(0.05 * e * std::sin(2 * kPi * 311.13 * std::exp2((k + 2 * std::fmod(std::floor(t / 2), 3)) / 12) * t)); pad[i] += 0.0005f * float(g(r2)); }
        same(pad, "accordi di sinusoidi");
        {  // un fischio gia' fermo, dentro una selezione: lo ha scelto chi lavora
            std::vector<float> s = v, w = tone(1830, 3, 6, 0.01, lv);
            for (size_t i = 0; i < N; ++i) s[i] += w[i];
            edit::Document q; q.set({s}, FS);
            edit::Selection z; z.t0 = 3.2; z.t1 = 5.8;
            q.apply("f", z, edit::deFeedback(0.5, 40, note, {}, true), 1, 1, err);
            std::vector<float> o(N); for (size_t i = 0; i < N; ++i) o[i] = q.audio()[0][i] - v[i];
            CHECK(bandE(w, 1810, 1850, size_t(3.6 * FS), size_t(5.4 * FS)) - bandE(o, 1810, 1850, size_t(3.6 * FS), size_t(5.4 * FS)) > 18, "fischio gia' fermo in una selezione: tolto (%s)", note->c_str());
        }
    }
    {  // DROPOUTS: buchi da 1 a 40 ms, dove la voce c'e'
        std::vector<float> x = v;
        std::vector<std::pair<size_t, size_t>> holes;
        const double ms[8] = {1, 2, 4, 8, 12, 20, 30, 40};
        size_t k = 0;
        for (size_t i = size_t(0.5 * FS); i + size_t(0.3 * FS) < N && k < 24; i += size_t(0.02 * FS)) {
            const size_t len = size_t(ms[k % 8] * 0.001 * FS), m = size_t(0.045 * FS);
            if (rmsDb(v, i - m, i) < rmsDb(v) - 4 || rmsDb(v, i + len, i + len + m) < rmsDb(v) - 4) continue;
            holes.push_back({i, i + len});
            for (size_t j = i; j < i + len; ++j) x[j] = k % 3 == 2 ? x[i - 1] : 0.f;  // un terzo: l'ultimo campione ripetuto
            ++k; i += size_t(0.3 * FS);
        }
        const auto f = edit::findDropouts(x, FS, 0.5, 60);
        size_t hit = 0;
        for (auto& h : holes) for (auto& q : f) if (q.first < h.second && q.second > h.first) { ++hit; break; }
        CHECK(hit + 1 >= holes.size() && f.size() <= hit + 1, "buchi trovati %zu su %zu, inventati %zu", hit, holes.size(), f.size() - std::min(f.size(), hit));
        edit::Document d;
        d.set({x}, FS);
        CHECK(d.apply("d", all, edit::dropouts(0.5, 60, note), 0.2, 0.2, err), "DROPOUTS si applica %s (%s)", err.c_str(), note->c_str());
        const std::vector<float>& y = d.audio()[0];
        dump("dropouts-in", {x}); dump("dropouts-out", {y});
        double lost = 0, sh = 0, ss = 0, lg = 0, ls = 0;
        for (auto& h : holes) {
            const double lv = rmsDb(y, h.first, h.second) - rmsDb(v, h.first, h.second);
            lost += std::fabs(lv) / double(holes.size());
            const bool brief = h.second - h.first <= size_t(0.0085 * FS);
            for (size_t i = h.first; i < h.second; ++i) { const double e = double(y[i]) - v[i]; (brief ? sh : lg) += e * e; (brief ? ss : ls) += double(v[i]) * v[i]; }
        }
        CHECK(lost < 3, "nei buchi il livello torna entro %.1f dB", lost);
        CHECK(10 * std::log10(ss / sh) > 4, "buchi fino a 8 ms: errore %.1f dB sotto la voce", 10 * std::log10(ss / sh));
        std::printf("       (buchi da 12 a 40 ms: errore %.1f dB sotto la voce)\n", 10 * std::log10(ls / lg));
        size_t out = 0;
        for (size_t i = 0, j = 0; i < N; ++i) { while (j < f.size() && i > f[j].second + 96) ++j; if (y[i] != x[i] && !(j < f.size() && i + 96 >= f[j].first)) ++out; }
        CHECK(out == 0, "fuori dai buchi non cambia niente (%zu campioni)", out);
        std::vector<float> ml = fakeMusic(12);
        CHECK(edit::findDropouts(v, FS, 0.5, 60).size() == 0 && edit::findDropouts(ml, FS, 0.5, 60).size() == 0, "voce e musica intere: buchi inventati %zu e %zu", edit::findDropouts(v, FS, 0.5, 60).size(), edit::findDropouts(ml, FS, 0.5, 60).size());
    }
    {  // GUITAR DE-NOISE: arpeggio, strisci fra una nota e l'altra, scatto del plettro, ronzio e soffio dell'amplificatore
        std::vector<float> c(N, 0.f), sq(N, 0.f), pk(N, 0.f), am(N, 0.f);
        const double nt[6] = {110, 164.8, 220, 277.2, 329.6, 440};
        for (int i = 0; i < 18; ++i) {
            const double t = 0.3 + i * 0.62;
            pluck(c, t, nt[i % 6], 1.6, 0.5, rng);
            if (i % 3 == 1) {  // striscio: fischio rumoroso che sale, 160 ms, prima della nota dopo
                double ph = 0;
                Biquad hp; hp.setHighpass(FS, 1800, 0.7);
                for (size_t j = 0; j < size_t(0.16 * FS); ++j) { const double u = double(j) / (0.16 * FS), e = std::sin(kPi * u); ph += 2 * kPi * (2300 + 1500 * u + 60 * g(rng)) / FS; sq[size_t((t + 0.36) * FS) + j] += float(e * (0.05 * std::sin(ph) + 0.025 * hp.process(g(rng)))); }
            }
            Biquad hp; hp.setHighpass(FS, 3000, 0.7);
            for (size_t j = 0; j < size_t(0.008 * FS); ++j) pk[size_t(t * FS) + j] += float(0.25 * hp.process(g(rng)) * std::exp(-double(j) / FS / 0.002));
        }
        for (size_t i = 0; i < N; ++i) { const double t = double(i) / FS; am[i] = float(0.004 * std::sin(2 * kPi * 50 * t) + 0.003 * std::sin(2 * kPi * 150 * t + 1) + 0.002 * std::sin(2 * kPi * 250 * t) + 0.001 * g(rng)); }
        auto mix = [&](bool s, bool p, bool a) { std::vector<float> x = c; for (size_t i = 0; i < N; ++i) x[i] += (s ? sq[i] : 0) + (p ? pk[i] : 0) + (a ? am[i] : 0); return x; };
        auto run = [&](const std::vector<float>& x, double s, double p, double a) { edit::Document d; d.set({x}, FS); CHECK(d.apply("g", all, edit::guitarDenoise(s, p, a, 0.5, note), 1, 1, err), "GUITAR DE-NOISE si applica %s (%s)", err.c_str(), note->c_str()); return d.audio()[0]; };
        std::vector<float> x = mix(true, false, false), y = run(x, 24, 0, 0);
        dump("guitar-in", {mix(true, true, true)}); dump("guitar-out", {run(mix(true, true, true), 24, 12, 12)});
        double a = 0, b = 0;
        for (size_t i = 0; i < N; ++i) if (sq[i] != 0) { a += double(sq[i]) * sq[i]; b += double(y[i] - c[i]) * (y[i] - c[i]); }
        CHECK(10 * std::log10(b / a) < -9, "strisci: %.1f dB (%s)", 10 * std::log10(b / a), note->c_str());
        y = run(c, 24, 0, 0);
        CHECK(sdr(c, y) > 28, "chitarra senza strisci: cambia di %.1f dB (%s)", -sdr(c, y), note->c_str());
        x = mix(false, true, false); y = run(x, 0, 18, 0);
        auto hit = [&](const std::vector<float>& z) { double e = 0; for (int i = 0; i < 18; ++i) { const size_t q = size_t((0.3 + i * 0.62) * FS); e += std::pow(10, bandE(z, 3000, 14000, q, q + size_t(0.010 * FS)) / 10); } return 10 * std::log10(e); };
        CHECK(hit(y) < hit(x) - 5, "plettro sopra i 3 kHz: %.1f dB (nota senza plettro %.1f) (%s)", hit(y) - hit(x), hit(c) - hit(x), note->c_str());
        CHECK(std::fabs(bandE(y, 80, 1200, 0, N) - bandE(c, 80, 1200, 0, N)) < 0.3, "il corpo della nota resta: %+.2f dB", bandE(y, 80, 1200, 0, N) - bandE(c, 80, 1200, 0, N));
        x = mix(false, false, true); y = run(x, 0, 0, 12);
        CHECK(sdr(c, y) > sdr(c, x) + 1 && rmsDb(y, 4800, size_t(0.28 * FS)) < rmsDb(x, 4800, size_t(0.28 * FS)) - 8, "amplificatore: errore da %.1f a %.1f dB, prima delle note %.1f dB", sdr(c, x), sdr(c, y), rmsDb(y, 4800, size_t(0.28 * FS)) - rmsDb(x, 4800, size_t(0.28 * FS)));
    }
    {  // PITCH CONTOUR
        std::vector<float> s(size_t(4 * FS));
        for (int vib = 0; vib < 2; ++vib) {
            double ph = 0;
            for (size_t i = 0; i < s.size(); ++i) { const double t = double(i) / FS; ph += 2 * kPi * 180 * std::exp2(vib * 1.5 * std::sin(2 * kPi * 2 * t) / 12) / FS; double q = 0; for (int k = 1; k < 18; ++k) q += std::sin(k * ph) / (1 + std::pow(k * 180.0 / 900, 2)); s[i] = float(0.1 * q); }
            auto st = [&](const std::vector<float>& z) { std::vector<double> p = edit::voicePitch(z, FS); for (double& q : p) q = q > 0 ? 12 * std::log2(q / 180) : -99; return p; };
            auto dev = [&](const std::vector<double>& p, size_t a, size_t b) { double m = 0, e = 0; for (size_t i = a; i < b; ++i) m += p[i] / double(b - a); for (size_t i = a; i < b; ++i) e += (p[i] - m) * (p[i] - m) / double(b - a); return std::sqrt(e); };
            edit::Document d;
            d.set({s}, FS);
            edit::Selection q; q.t0 = 1; q.t1 = 3;
            if (!vib) {
                CHECK(d.apply("c", q, edit::pitchContour(0, 3, -2, 1, note), 0.5, 0.5, err), "PITCH CONTOUR si applica %s", err.c_str());
                const auto p = st(d.audio()[0]);
                CHECK(std::fabs(p[60]) < 0.05 && std::fabs(p[200] - 3) < 0.12 && std::fabs(p[150] - 1.5) < 0.15 && std::fabs(p[285] + 1.73) < 0.2, "curva 0, +3, -2: prima %.2f, a un quarto %.2f, a meta' %.2f, in fondo %.2f semitoni", p[60], p[150], p[200], p[285]);
                bool same = d.frames() == s.size();
                for (size_t i = 0; same && i < size_t(0.99 * FS); ++i) same = d.audio()[0][i] == s[i];
                CHECK(same, "durata uguale, fuori dalla selezione non cambia niente");
            } else {
                const double d0 = dev(st(s), 120, 280);
                d.apply("c", q, edit::pitchContour(0, 0, 0, 0, note), 0.5, 0.5, err);
                const double d1 = dev(st(d.audio()[0]), 120, 280);
                d.undo(); d.apply("c", q, edit::pitchContour(0, 0, 0, 1.6, note), 0.5, 0.5, err);
                const double d2 = dev(st(d.audio()[0]), 120, 280);
                CHECK(d1 < 0.25 * d0 && std::fabs(d2 / d0 - 1.6) < 0.2, "espressione: %.2f semitoni, a zero %.2f, al 160%% %.2f (%s)", d0, d1, d2, note->c_str());
            }
        }
    }
    {  // ALIGN: la stessa voce in un altro microfono: in ritardo di 7,23 ms, filtrata, con rumore, a rovescio, con l'orologio che scappa
        auto mic = [&](double late, double ppm, double sign) {
            std::vector<float> y(N);
            Biquad lp; lp.setLowpass(FS, 7000, 0.6);
            for (size_t i = 0; i < N; ++i) {
                const double p = double(i) * (1 + ppm * 1e-6) - late;
                double s = 0;
                const long long c = (long long)std::floor(p);
                for (long long k = c - 23; k <= c + 24; ++k) if (k >= 0 && k < (long long)N) { const double d = p - double(k), w = std::fabs(d) < 24 ? 0.5 + 0.5 * std::cos(kPi * d / 24) : 0; s += v[size_t(k)] * w * (std::fabs(d) < 1e-9 ? 1 : std::sin(kPi * d) / (kPi * d)); }
                y[i] = float(sign * lp.process(s) + 0.0008 * g(rng));
            }
            return y;
        };
        auto ref = std::make_shared<edit::Reference>();
        ref->audio = {mic(0, 0, 1)}; ref->fs = FS;
        struct { double ms, ppm, sign; bool follow; } cs[] = {{7.23, 0, 1, false}, {-31.4, 0, -1, false}, {420.02, 0, 1, true}, {3, 80, 1, true}};
        const std::vector<float> base = mic(0, 0, 1);
        for (auto& c : cs) {
            const std::vector<float> x = mic(c.ms * 0.001 * FS, c.ppm, c.sign);
            edit::Document d;
            d.set({x}, FS);
            CHECK(d.apply("a", all, edit::alignTo(ref, c.follow, 0, 0, note), 0, 0, err), "ALIGN %.2f ms, %g ppm, segno %+g: %s %s", c.ms, c.ppm, c.sign, note->c_str(), err.c_str());
            std::vector<float> y = d.audio()[0], bs = base;
            const size_t cut = size_t(0.5 * FS);
            for (auto* z : {&y, &bs}) { std::fill(z->begin(), z->begin() + long(cut), 0.f); std::fill(z->end() - long(cut), z->end(), 0.f); }
            CHECK(sdr(bs, y) > 14, "due microfoni: prima %.1f dB, allineati %.1f dB", sdr(base, x), sdr(bs, y));
        }
        edit::Document d;
        d.set({fakeMusic(12)}, FS);
        CHECK(!d.apply("a", all, edit::alignTo(ref, false, 0, 0, note), 0, 0, err), "tracce che non c'entrano: %s", err.c_str());
    }
    {  // EQ, CHANNELS, SIGNAL
        std::vector<float> w(N);
        for (float& q : w) q = float(0.05 * g(rng));
        edit::EqCurve e; e.lowCut = 80; e.lowDb = 4; e.lowHz = 200; e.midHz = 2500; e.midDb = -9; e.midOct = 1; e.highDb = 6; e.highHz = 8000;
        edit::Document d;
        d.set({w}, FS); d.apply("e", all, edit::equalizer(e), 0, 0, err);
        double worst = 0;
        for (double f : {40.0, 160.0, 500.0, 2500.0, 5000.0, 12000.0}) {
            std::vector<float> z(N);
            for (size_t i = 0; i < N; ++i) z[i] = float(0.1 * std::sin(2 * kPi * f * double(i) / FS));
            edit::Document q; q.set({z}, FS); q.apply("e", all, edit::equalizer(e), 0, 0, err);
            worst = std::max(worst, std::fabs(rmsDb(q.audio()[0], 48000, N - 48000) - rmsDb(z, 48000, N - 48000) - edit::equalizerDb(e, f)));
        }
        CHECK(worst < 0.4, "EQ: la curva torna entro %.2f dB", worst);
        d.set({w}, FS); d.apply("e", all, edit::equalizer(edit::EqCurve{}), 0, 0, err);
        CHECK(sdr(w, d.audio()[0]) > 100, "EQ piatto: cambia di %.0f dB", -sdr(w, d.audio()[0]));
        std::vector<float> r, l = fakeMusic(3, &r);
        auto ch = [&](int m, double wd, double bal) { edit::Document q; q.set({l, r}, FS); q.apply("c", all, edit::channels(m, wd, bal), 0, 0, err); return q.audio(); };
        const Buf s = ch(edit::kChSwap, 1, 0), mo = ch(edit::kChWidth, 0, 0), un1 = ch(edit::kChWidth, 1, 0), le = ch(edit::kChLeft, 1, 0);
        double md = 0, ud = 0;
        for (size_t i = 0; i < l.size(); ++i) { md = std::max(md, std::fabs(double(mo[0][i]) - mo[1][i])); ud = std::max(ud, std::fabs(double(un1[0][i]) - l[i])); }
        CHECK(s[0] == r && s[1] == l && md < 1e-6 && ud < 1e-6 && le[1] == l, "CHANNELS: scambio, mono, sinistro su tutti e due");
        d.set({w, w}, FS);
        edit::Selection q; q.t0 = 2; q.t1 = 3;
        d.apply("s", q, edit::signal(edit::kSigTone, 1000, -18, false), 0, 0, err);
        CHECK(std::fabs(rmsDb(d.audio()[0], size_t(2.1 * FS), size_t(2.9 * FS)) + 21.01) < 0.1 && d.audio()[0][size_t(1.9 * FS)] == w[size_t(1.9 * FS)], "SIGNAL: bip a -18 dB di picco (%.2f RMS), solo nella selezione", rmsDb(d.audio()[0], size_t(2.1 * FS), size_t(2.9 * FS)));
        d.apply("s", q, edit::signal(edit::kSigNoise, 0, -30, false), 0, 0, err);
        CHECK(std::fabs(rmsDb(d.audio()[0], size_t(2.02 * FS), size_t(2.98 * FS)) + 30) < 1, "rumore rosa %.1f dB RMS", rmsDb(d.audio()[0], size_t(2.02 * FS), size_t(2.98 * FS)));
    }
    {  // FIND SIMILAR: dieci colpi di tosse uguali nel tipo, non nei campioni, sotto la voce; piu' un clic
        std::vector<float> x = v;
        std::vector<double> at;
        for (int k = 0; k < 10; ++k) {
            const double t = 0.5 + 1.13 * k, a = 0.6 * (0.6 + 0.8 * un(rng));
            at.push_back(t);
            Biquad b1, b2; b1.setHighpass(FS, 3500, 0.7); b2.setLowpass(FS, 9000, 0.7);
            for (size_t j = 0; j < size_t(0.15 * FS); ++j) { const double u = double(j) / FS; x[size_t(t * FS) + j] += float(a * b2.process(b1.process(g(rng))) * (std::exp(-u / 0.02) + (u > 0.07 ? 0.8 * std::exp(-(u - 0.07) / 0.025) : 0))); }
        }
        edit::Document d;
        d.set({x}, FS);
        edit::Selection q; q.t0 = at[3] - 0.01; q.t1 = at[3] + 0.15; q.f0 = 3000; q.f1 = 10000;
        err.clear();
        const auto f = edit::findSimilar(d, q, 0.5, err);
        int hit = 0;
        for (size_t k = 0; k < at.size(); ++k) if (k != 3) for (auto& s : f) if (std::fabs(s.first + at[3] - at[k]) < 0.012) { ++hit; break; }
        CHECK(hit >= 6 && int(f.size()) <= hit + 1, "FIND SIMILAR: %d su 9, di troppo %d %s", hit, int(f.size()) - hit, err.c_str());
    }
}

int main(int argc, char** argv) {
    const std::string only = argc > 1 ? argv[1] : "";
    auto run = [&](const char* k, void (*f)()) { if (only.empty() || only == k) f(); };
    run("null", nullTest);
    run("click", clickTest);
    run("crackle", crackleTest);
    run("clip", clipTest);
    run("hum", humTest);
    run("noise", noiseTest);
    run("reverb", reverbTest);
    run("voice", essBreathPlosTest);
    run("mouth", mouthTest);
    run("tone", toneTest);
    run("level", levelTest);
    run("pause", pauseTest);
    run("breath", breathBelowTest);
    run("assist", assistTest);
    run("edit", editTest);
    run("wind", windTest);
    run("more", moreTest);
    run("third", thirdTest);
    run("fourth", fourthTest);
    std::printf("\n%d prove riuscite, %d fallite\n", passes, fails);
    return fails ? 1 : 0;
}
