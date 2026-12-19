// FCP RESTAURO - prove del nucleo del plugin: ordine dei canali in ingresso/uscita, stato (col profilo del rumore),
// audio senza email, assistente (ascolto, analisi, applica) dentro il plugin.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <mutex>
#include <set>
#include <thread>
#include <unistd.h>
#include <string>
#include <vector>

#include "../plugin/core/Account.h"
#include "../plugin/core/RestauroCore.h"
#include "../plugin/core/Spectrum.h"

using namespace restauro;
static int fails = 0;
static void check(bool ok, const char* what, double v = 0) {
    std::printf("%-5s %-62s %g\n", ok ? "ok" : "FAIL", what, v);
    if (!ok) ++fails;
}
static std::vector<std::vector<float>> noise(int ch, int n, unsigned seed) {
    std::vector<std::vector<float>> b(static_cast<size_t>(ch), std::vector<float>(static_cast<size_t>(n)));
    // voce finta: 200 ms di vocale (armoniche di 220 Hz), poi 90 ms di "s" forte (rumore derivato: energia in alto),
    // sempre con un fruscio a -50 dBFS e un ronzio a 50 Hz
    double prev = 0;
    for (auto& c : b) {
        for (int i = 0; i < n; ++i) {
            seed = seed * 1664525u + 1013904223u;
            const double w = (seed >> 8) / double(1 << 24) - 0.5;
            const int ph = i % 13920;  // 290 ms a 48 kHz
            double y = 0;
            if (ph < 9600) for (int h = 1; h <= 10; ++h) y += 0.04 / h * std::sin(2 * 3.141592653589793 * 220 * h * i / 48000.0);
            else y = (w - prev) * 0.6;
            prev = w;
            seed = seed * 1664525u + 1013904223u;
            y += ((seed >> 8) / double(1 << 24) - 0.5) * 0.011 + 0.003 * std::sin(2 * 3.141592653589793 * 50 * i / 48000.0);
            c[size_t(i)] = float(y);
        }
    }
    return b;
}
// valore normalizzato come nel VST3 (lineare o logaritmico), arrotondato a 32 bit come lo rimandano le DAW
static double roundTrip(int i, double v) {
    const ParamInfo& pi = paramInfo(i);
    const double n = pi.log ? std::log(v / pi.min) / std::log(pi.max / pi.min) : (v - pi.min) / (pi.max - pi.min);
    const double f = double(float(n));
    return pi.log ? pi.min * std::pow(pi.max / pi.min, f) : pi.min + f * (pi.max - pi.min);
}
static void run(RestauroCore& h, std::vector<std::vector<float>>& io, int block = 480) {
    const int ch = int(io.size()), n = int(io[0].size());
    std::vector<const float*> in(static_cast<size_t>(ch)); std::vector<float*> out(static_cast<size_t>(ch));
    for (int p = 0; p < n; p += block) {
        for (int c = 0; c < ch; ++c) { in[size_t(c)] = io[size_t(c)].data() + p; out[size_t(c)] = io[size_t(c)].data() + p; }
        h.process(in.data(), out.data(), ch, std::min(block, n - p));
    }
}
// a e' l'uscita del plugin (in ritardo di L campioni), b il riferimento allineato
static double maxDiff(const std::vector<float>& a, const std::vector<float>& b, size_t L = 0) {
    double m = 0; for (size_t i = 0; i + L < a.size(); ++i) m = std::max(m, double(std::fabs(a[i + L] - b[i]))); return m;
}

int main() {
    std::string t = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/restauro-plugin-test-XXXXXX";
    std::vector<char> tmpl(t.begin(), t.end()); tmpl.push_back(0);
    const char* dir = mkdtemp(tmpl.data());
    setenv("FCP_RESTAURO_DIR", dir, 1);
    setenv("FCP_REGISTER_URL", "http://127.0.0.1:9/exec", 1);
    std::printf("FCP RESTAURO - prove del nucleo del plugin\n");
    const int N = 3 * 48000;
    // 1. senza email: passa identico
    {
        account::refresh();
        RestauroCore h("TEST");
        h.prepare(48000, 480, 2);
        h.handle("{\"type\":\"set\",\"id\":\"noiseOn\",\"value\":1}");
        auto b = noise(2, N, 1), ref = b;
        run(h, b);
        const size_t L = size_t(h.latency());
        check(L == 16096 && maxDiff(b[0], ref[0], L) == 0 && maxDiff(b[1], ref[1], L) == 0, "senza email l'audio passa identico (con la latenza di 335 ms)");
    }
    account::Data d; d.email = "prova@example.com"; d.device = "abcd1234"; d.registered = true;
    account::save(d); account::refresh();
    // 2. con email: elabora come il motore
    {
        RestauroCore h("TEST");  // come nella DAW: parametri del progetto prima di prepare
        h.handle("{\"type\":\"set\",\"id\":\"noiseOn\",\"value\":1}");
        h.prepare(48000, 480, 2);
        auto b = noise(2, N, 2), e = b, dry = b;
        run(h, b);
        Params p; p.set("noiseOn", 1);
        render(e, 48000, p, layoutFor(2), nullptr, 480);
        const size_t L = size_t(h.latency());
        check(maxDiff(b[0], e[0], L) < 1e-6 && maxDiff(b[1], e[1], L) < 1e-6, "con email: uscita uguale al motore (stereo)", maxDiff(b[0], e[0], L));
        check(maxDiff(b[0], dry[0], L) > 1e-3, "con email: il fruscio viene tolto", maxDiff(b[0], dry[0], L));
    }
    // 2b. la DAW rimanda i parametri durante il render, arrotondati a 32 bit (REAPER lo fa): l'uscita non cambia
    {
        auto send = [](RestauroCore& h, bool rounded) {
            for (int i = 0; i < kNumParams; ++i) {
                double v = h.param(i);
                if (i == pClickOn || i == pHumOn || i == pNoiseOn) v = 1;
                if (rounded) v = roundTrip(i, v);
                h.setParamFromHost(i, v);
            }
        };
        RestauroCore a("TEST"), b("TEST");
        a.prepare(48000, 512, 2); b.prepare(48000, 512, 2);
        send(a, false); send(b, false);
        auto x = noise(2, N, 4), y = x;
        for (int p = 0; p < N; p += 512) {
            if (p == N / 2) send(b, true);  // a meta': stessi valori, rimandati come li manda la DAW
            const int k = std::min(512, N - p);
            const float* ia[2] = {x[0].data() + p, x[1].data() + p}; float* oa[2] = {x[0].data() + p, x[1].data() + p};
            const float* ib[2] = {y[0].data() + p, y[1].data() + p}; float* ob[2] = {y[0].data() + p, y[1].data() + p};
            a.process(ia, oa, 2, k); b.process(ib, ob, 2, k);
        }
        check(maxDiff(x[0], y[0]) < 1e-6, "parametri rimandati dalla DAW a 32 bit: l'uscita non cambia (DE-HUM non riaggancia)", maxDiff(x[0], y[0]));
    }
    // 2c. come REAPER: il plugin gira un po' (0,3 s), poi prepare e reset, poi il render: uguale a un'istanza nuova
    {
        auto on = [](RestauroCore& h) {
            for (const char* id : {"clickOn", "humOn", "noiseOn", "verbOn", "plosOn", "breathOn", "essOn"})
                h.handle(std::string("{\"type\":\"set\",\"id\":\"") + id + "\",\"value\":1}");
        };
        RestauroCore a("TEST"), b("TEST");
        on(a); on(b);
        a.prepare(48000, 512, 2); b.prepare(48000, 512, 2);
        auto pre = noise(2, 14400, 8);
        run(b, pre, 512);
        b.prepare(48000, 512, 2);
        b.reset();
        auto x = noise(2, N, 6), y = x;
        run(a, x, 512); run(b, y, 512);
        check(maxDiff(x[0], y[0]) == 0 && maxDiff(x[1], y[1]) == 0, "dopo prepare e reset il render e' uguale a quello di un'istanza nuova", maxDiff(x[0], y[0]));
    }
    // 3. 5.1 in ordine Film in ingresso, SMPTE in uscita
    {
        RestauroCore h("TEST");
        h.handle("{\"type\":\"set\",\"id\":\"essOn\",\"value\":1}");
        h.prepare(48000, 480, 6);
        h.handle("{\"type\":\"order\",\"in\":\"film\",\"out\":\"smpte\"}");
        auto smpte = noise(6, N, 3);
        // stesso segnale riordinato in Film: L C R Ls Rs LFE
        const int perm[6] = {0, 2, 1, 5, 3, 4};
        std::vector<std::vector<float>> film(6);
        for (int k = 0; k < 6; ++k) film[size_t(perm[k])] = smpte[size_t(k)];
        auto e = smpte;
        Params p; p.set("essOn", 1);
        render(e, 48000, p, layoutFor(6), nullptr, 480);
        run(h, film);
        const size_t L = size_t(h.latency());
        double m = 0; for (int k = 0; k < 6; ++k) m = std::max(m, maxDiff(film[size_t(k)], e[size_t(k)], L));
        check(m < 1e-6, "5.1 Film in -> SMPTE out: canali al posto giusto", m);
        // ritorno: SMPTE in, DTS out
        RestauroCore g("TEST");
        g.handle("{\"type\":\"set\",\"id\":\"essOn\",\"value\":1}");
        g.prepare(48000, 480, 6);
        g.handle("{\"type\":\"order\",\"in\":\"smpte\",\"out\":\"dts\"}");
        auto s2 = noise(6, N, 3);
        run(g, s2);
        const int dts[6] = {0, 1, 4, 5, 2, 3};
        m = 0; for (int k = 0; k < 6; ++k) m = std::max(m, maxDiff(s2[size_t(dts[k])], e[size_t(k)], L));
        check(m < 1e-6, "5.1 SMPTE in -> DTS out: canali al posto giusto", m);
        // 3. stato: salva e ricarica
        h.handle("{\"type\":\"ui\",\"data\":{\"slot\":2,\"preset\":\"Rap vocal\",\"scope\":false}}");
        const std::string st = h.saveState();
        RestauroCore k("TEST");
        check(k.loadState(st) && k.param(pEssOn) == 1 && k.inOrder() == kOrderFilm && k.saveState() == st, "stato salvato e ricaricato uguale");
    }
    // 4. 7.1.4 e 16 canali discreti: niente NaN
    for (int ch : {12, 16}) {
        RestauroCore h("TEST");
        h.prepare(96000, 256, ch);
        for (const char* id : {"clipOn", "clickOn", "crackOn", "humOn", "plosOn", "noiseOn", "verbOn", "breathOn", "essOn"})
            h.handle(std::string("{\"type\":\"set\",\"id\":\"") + id + "\",\"value\":1}");
        h.handle("{\"type\":\"order\",\"in\":\"aac\",\"out\":\"film\"}");
        auto b = noise(ch, 96000, 9);
        run(h, b, 256);
        bool ok = true; for (auto& c : b) for (float x : c) ok = ok && std::isfinite(x) && std::fabs(x) < 4;
        check(ok, ch == 12 ? "7.1.4 a 96 kHz con conversione d'ordine: uscita valida" : "16 canali discreti: uscita valida");
    }
    // 5. assistente nel plugin: ascolta 6 s, analizza in un thread a parte, applica la catena
    {
        RestauroCore h("TEST");
        std::mutex mx;
        std::string lastAssist, lastProfile;
        h.attachUi([&](const std::string& j) {
            std::lock_guard<std::mutex> g(mx);
            if (j.find("\"type\":\"assist\"") != std::string::npos) lastAssist = j;
            if (j.find("\"type\":\"profile\"") != std::string::npos) lastProfile = j;
        });
        h.prepare(48000, 512, 2);
        h.handle("{\"type\":\"assist\",\"cmd\":\"listen\",\"intent\":\"dialogue\",\"strength\":1}");
        auto b = noise(2, 6 * 48000, 5);
        run(h, b, 512);
        h.handle("{\"type\":\"assist\",\"cmd\":\"analyze\"}");
        bool ready = false;
        for (int t = 0; t < 600 && !ready; ++t) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            std::lock_guard<std::mutex> g(mx);
            ready = lastAssist.find("\"state\":\"ready\"") != std::string::npos;
        }
        check(ready, "assistente: rapporto pronto");
        int changed = 0;
        h.onParamFromUi = [&](int, double) { ++changed; };
        h.handle("{\"type\":\"assist\",\"cmd\":\"apply\"}");
        check(changed > 0 && h.param(pNoiseOn) == 1, "assistente: APPLY accende DE-NOISE e passa i parametri alla DAW", changed);
        // il profilo del rumore (se l'assistente lo ha imparato) resta nello stato del progetto
        const std::string st = h.saveState();
        RestauroCore k("TEST");
        check(k.loadState(st) && k.saveState() == st, "stato con la catena dell'assistente salvato e ricaricato uguale");
        h.detachUi();
    }
    // 6. moduli staccati: un modulo solo, gli altri restano spenti, latenza e parametri suoi
    {
        std::set<int> lats;
        for (int m = 0; m < kNumModules; ++m) {
            RestauroCore h("TEST", m);
            h.prepare(48000, 512, 2);
            auto b = noise(2, N, 2);
            run(h, b, 512);
            bool ok = h.hostParams().size() < size_t(kNumParams) && h.latency() <= 16096;
            for (auto& c : b) for (float x : c) ok = ok && std::isfinite(x) && std::fabs(x) < 4;
            RestauroCore k("TEST", m);
            ok = ok && k.loadState(h.saveState()) && k.saveState() == h.saveState();
            lats.insert(h.latency());
            if (!ok) check(false, moduleKey(m), m);
        }
        check(*lats.begin() == 0, "14 moduli staccati: uscita valida, stato uguale, latenza propria", double(lats.size()));
        RestauroCore h("TEST", mNoise);
        h.prepare(48000, 512, 2);
        // la griglia delle finestre FFT cade in punti diversi (latenze diverse): si confronta l'energia, non il campione
        auto b = noise(2, N, 2), e = b, dry = b;
        run(h, b, 512);
        Params p; p.set("noiseOn", 1);
        render(e, 48000, p, layoutFor(2), nullptr, 512);
        double d = 0, r = 0, rb = 0, re = 0; const size_t L = size_t(h.latency());
        for (size_t i = 48000; i + L < size_t(N); ++i) {
            d += std::pow(b[0][i + L] - e[0][i], 2); r += std::pow(e[0][i], 2);
            rb += std::pow(b[0][i + L] - dry[0][i], 2); re += std::pow(e[0][i] - dry[0][i], 2);
        }
        check(10 * std::log10(d / r) < -35 && std::fabs(10 * std::log10(rb / re)) < 0.5, "Noise staccato: stesso lavoro che dentro RESTAURO (differenza in dB)", 10 * std::log10(d / r));
        std::printf("      tolto: staccato/insieme %.2f dB\n", 10 * std::log10(rb / re));
    }
    // 7. lo spettro nella DAW: CAPTURE, modifica, IN TRACK allineato al campione, stato del progetto
    {
        const long long S0 = 480000;  // il progetto parte da 10 s
        auto play = [](RestauroCore& h, std::vector<std::vector<float>>& io, long long pos, bool playing, int pace) {
            const int n = int(io[0].size()), B = 512;
            for (int p = 0, k = 0; p < n; p += B, ++k) {
                const float* in[2] = {io[0].data() + p, io[1].data() + p}; float* out[2] = {io[0].data() + p, io[1].data() + p};
                h.setTransport(true, playing, playing ? pos + p : pos);
                h.process(in, out, 2, std::min(B, n - p));
                if (pace && k % pace == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        };
        auto wait = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
        RestauroCore h("TEST");
        std::mutex mx; std::string host, errs; int loads = 0;
        h.prepare(48000, 512, 2);
        h.attachEditor([&](const std::string& j) {
            std::lock_guard<std::mutex> g(mx);
            if (j.find("\"type\":\"host\"") != std::string::npos) host = j;
            if (j.find("\"type\":\"error\"") != std::string::npos) errs += j;
            if (j.find("\"type\":\"loaded\"") != std::string::npos) ++loads;
        });
        h.handleEditor("{\"cmd\":\"hello\"}");
        h.handleEditor("{\"cmd\":\"capture\",\"on\":true}");
        auto src = noise(2, N, 21), b = src;
        play(h, b, S0, true, 8);
        std::vector<std::vector<float>> still(2, std::vector<float>(4800, 0.f));
        play(h, still, S0 + N, false, 1);
        wait(400);
        auto a = h.spectrum()->service().audio();
        const size_t got = a && !a->empty() ? (*a)[0].size() : 0;
        check(got == size_t(N) && maxDiff(src[0], (*a)[0]) == 0 && maxDiff(src[1], (*a)[1]) == 0, "CAPTURE: registrata la traccia identica, campione per campione", double(got));
        { std::lock_guard<std::mutex> g(mx); check(errs.empty() && host.find("\"timeline\":true") != std::string::npos, "CAPTURE: posizione nel progetto ricordata"); if (!errs.empty()) std::printf("%s\n", errs.c_str()); }
        // IN TRACK senza modifiche: uguale alla traccia (l'ingresso ora e' silenzio: suona davvero il documento)
        auto inTrackRun = [&](RestauroCore& c, long long from) { std::vector<std::vector<float>> z(2, std::vector<float>(size_t(N), 0.f)); play(c, z, from, true, 0); return z; };
        h.reset();
        auto o = inTrackRun(h, S0 - 4800);
        const size_t L = size_t(h.latency());
        double m = 0, pre = 0;
        for (size_t i = 0; i + L < size_t(N); ++i) {
            const long long d = (long long)i - 4800;
            if (d < 0) pre = std::max(pre, double(std::fabs(o[0][i + L])));
            else if (d >= 200) m = std::max(m, double(std::fabs(o[0][i + L] - src[0][size_t(d)])));
        }
        check(m < 1e-6 && pre < 1e-9, "IN TRACK: la versione dell'editor suona al suo posto, allineata al campione", m);
        // una modifica (silenzio da 1 a 1,5 s) si sente nel progetto, il resto non cambia
        h.handleEditor("{\"cmd\":\"apply\",\"module\":\"silence\",\"params\":{},\"sel\":{\"t0\":1.0,\"t1\":1.5}}");
        wait(1500);
        h.reset();
        o = inTrackRun(h, S0);
        double in = 0, out = 0;
        for (size_t i = 400; i + L < size_t(N); ++i) {
            if (i > 49500 && i < 70500) in = std::max(in, double(std::fabs(o[0][i + L])));
            if (i < 47000 || i > 73000) out = std::max(out, double(std::fabs(o[0][i + L] - src[0][i])));
        }
        check(in < 1e-4 && out < 1e-6, "IN TRACK: la modifica fatta sullo spettro si sente, il resto e' intatto", in);
        // spento: passa la traccia
        h.handleEditor("{\"cmd\":\"inTrack\",\"on\":false}");
        h.reset();
        o = inTrackRun(h, S0);
        m = 0; for (size_t i = L + 400; i < o[0].size(); ++i) m = std::max(m, double(std::fabs(o[0][i])));  // dopo la dissolvenza di 3 ms
        check(m < 1e-6, "IN TRACK spento: passa la traccia della DAW", m);
        h.handleEditor("{\"cmd\":\"inTrack\",\"on\":true}");
        // progetto salvato e riaperto
        const std::string st = h.saveState();
        RestauroCore k("TEST");
        k.loadState(st);
        k.prepare(48000, 512, 2);
        wait(200);
        auto o2 = inTrackRun(k, S0);
        h.reset();
        o = inTrackRun(h, S0);
        check(st.size() < 8000 && maxDiff(o[0], o2[0]) < 1e-6 && k.saveState() == st, "progetto riaperto: stesso audio, il progetto resta leggero", double(st.size()));
        h.detachEditor();
    }
    // 7b. DE-BLEED fra due RESTAURO nella stessa DAW: si vedono, le posizioni nel progetto le allineano; la durata non cambia
    {
        std::mutex mx; std::string src, errs, hist;
        auto emit = [&](const std::string& j) {
            std::lock_guard<std::mutex> g(mx);
            if (j.find("\"type\":\"sources\"") != std::string::npos) src = j;
            if (j.find("\"type\":\"error\"") != std::string::npos) errs += j;
            if (j.find("\"type\":\"history\"") != std::string::npos) hist = j;
        };
        auto r = noise(1, N, 31), v = noise(1, N, 32);
        for (size_t i = 0; i < v[0].size(); ++i) v[0][i] *= float(0.5 + 0.5 * std::sin(double(i) * 0.0004));  // pause
        auto mix = v;
        for (size_t i = 24300; i < mix[0].size() + 24300 && i < r[0].size(); ++i) mix[0][i - 24000] += 0.4f * r[0][i - 300];
        auto two = std::make_unique<EditService>([](const std::string&) {}, "", EditService::kHost);
        EditService one(emit, "", EditService::kHost);
        one.handle("{\"cmd\":\"sources\"}");
        const bool none = src.find("\"list\":[]") != std::string::npos;
        auto rr = r; two->setAudio(std::move(rr), 48000, "r", 10.0);
        auto mm = mix; one.setAudio(std::move(mm), 48000, "m", 10.5);
        one.handle("{\"cmd\":\"sources\"}");
        const size_t at = src.find("\"id\":\"#");
        check(none && at != std::string::npos && src.find("\"start\":10,") == std::string::npos, "un altro RESTAURO con una cattura si vede");
        const std::string id = at == std::string::npos ? "" : src.substr(at + 6, src.find('"', at + 6) - at - 6);
        one.handle("{\"cmd\":\"apply\",\"module\":\"bleed\",\"label\":\"Bleed\",\"params\":{\"ref\":\"" + id + "\",\"amount\":100,\"red\":24},\"sel\":{}}");
        for (int i = 0; i < 400 && (one.busy() || i < 5); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        auto y = one.audio();
        double e0 = 0, e1 = 0;
        for (size_t i = 4800; i + 30000 < v[0].size(); ++i) { e0 += std::pow(mix[0][i] - v[0][i], 2); e1 += std::pow((*y)[0][i] - v[0][i], 2); }
        check(errs.empty() && 10 * std::log10(e1 / e0) < -8, "DE-BLEED dall'altra traccia: errore (dB)", 10 * std::log10(e1 / e0));
        one.handle("{\"cmd\":\"apply\",\"module\":\"timepitch\",\"params\":{\"time\":150,\"pitch\":2,\"mode\":1},\"sel\":{}}");
        for (int i = 0; i < 400 && (one.busy() || i < 5); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(20));
        check(errs.empty() && (*one.audio())[0].size() == size_t(N), "nella DAW TIME & PITCH cambia solo l'intonazione", double((*one.audio())[0].size()));
        two.reset();
        one.handle("{\"cmd\":\"sources\"}");
        one.handle("{\"cmd\":\"apply\",\"module\":\"bleed\",\"params\":{\"ref\":\"" + id + "\"},\"sel\":{}}");
        check(src.find("\"list\":[]") != std::string::npos && errs.find("not open any more") != std::string::npos, "traccia chiusa: sparisce dall'elenco e si dice");
        if (errs.find("not open any more") == std::string::npos) std::printf("%s\n%s\n", errs.c_str(), hist.c_str());
    }
    // 8. Logic, per compensare la latenza, comincia da campioni negativi: la posizione deve valere lo stesso
    {
        auto play = [](RestauroCore& h, std::vector<std::vector<float>>& io, long long pos, bool playing, int pace) {
            for (int p = 0, k = 0; p < int(io[0].size()); p += 512, ++k) {
                const float* in[2] = {io[0].data() + p, io[1].data() + p}; float* out[2] = {io[0].data() + p, io[1].data() + p};
                h.setTransport(true, playing, playing ? pos + p : pos);
                h.process(in, out, 2, std::min(512, int(io[0].size()) - p));
                if (pace && k % pace == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        };
        RestauroCore h("TEST");
        h.prepare(48000, 512, 2);
        h.attachEditor([](const std::string&) {});
        h.handleEditor("{\"cmd\":\"capture\",\"on\":true}");
        auto src = noise(2, N, 31), b = src;
        play(h, b, -16096, true, 8);
        std::vector<std::vector<float>> still(2, std::vector<float>(4800, 0.f));
        play(h, still, 0, false, 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        RestauroCore k("TEST");  // anche dopo aver riaperto il progetto
        k.loadState(h.saveState()); k.prepare(48000, 512, 2);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::vector<std::vector<float>> z(2, std::vector<float>(size_t(N), 0.f));
        play(k, z, -16096, true, 0);
        const size_t L = size_t(k.latency()); double m = 0, pk = 0;
        for (size_t i = 400; i + L < size_t(N); ++i) { m = std::max(m, double(std::fabs(z[0][i + L] - src[0][i]))); pk = std::max(pk, double(std::fabs(z[0][i + L]))); }
        check(m < 1e-6 && pk > 0.05, "IN TRACK con partenza da campioni negativi (Logic), anche a progetto riaperto", m);
        h.detachEditor();
    }
    {   // griglia della DAW: la cattura ricorda tempo, metro e battute del primo campione; l'editor li riceve, il progetto li tiene
        RestauroCore h("TEST");
        std::mutex mx; std::string host;
        h.prepare(48000, 512, 2);
        h.attachEditor([&](const std::string& j) { std::lock_guard<std::mutex> g(mx); if (j.find("\"type\":\"host\"") != std::string::npos) host = j; });
        h.handleEditor("{\"cmd\":\"hello\"}");
        h.handleEditor("{\"cmd\":\"capture\",\"on\":true}");
        const long long S0 = 480000;  // 10 s a 100 BPM: semiminima 16,667, battuta 4/4 dalla semiminima 16 (battuta 5)
        auto b = noise(2, 48000, 31);
        for (int p = 0, k = 0; p < 48000 + 4800; p += 512, ++k) {
            const bool on = p < 48000;
            std::vector<float> z(512, 0.f);
            const float* in[2] = {on ? b[0].data() + p : z.data(), on ? b[1].data() + p : z.data()};
            float* out[2] = {on ? b[0].data() + p : z.data(), on ? b[1].data() + p : z.data()};
            restauro::HostMusic mu;
            mu.tempo = 100; mu.ppq = (S0 + p) / 48000.0 * 100 / 60; mu.hasPos = true;
            mu.bar = 16; mu.hasBar = true; mu.num = 4; mu.den = 4; mu.hasSig = true;
            h.setTransport(true, on, on ? S0 + p : S0 + 48000, mu);
            h.process(in, out, 2, std::min(512, 48000 + 4800 - p));
            if (k % 8 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        std::string hs; { std::lock_guard<std::mutex> g(mx); hs = host; }
        check(hs.find("\"start\":10.000000") != std::string::npos && hs.find("\"tempo\":100.000000") != std::string::npos &&
              hs.find("\"ppq\":16.666666667") != std::string::npos && hs.find("\"bar\":16.000000000") != std::string::npos,
              "griglia della DAW: la cattura sa dove comincia nel progetto, con tempo e battute");
        if (hs.find("\"ppq\":16.666666667") == std::string::npos) std::printf("%s\n", hs.c_str());
        const std::string st = h.saveState();
        RestauroCore k("TEST");
        k.loadState(st);
        check(st.find("\"grid\":{\"tempo\":100.000000") != std::string::npos && k.saveState() == st, "griglia della DAW: resta a progetto riaperto");
        h.detachEditor();
    }
    std::printf(fails ? "\n%d prove fallite\n" : "\ntutte le prove passate\n", fails);
    return fails ? 1 : 0;
}
