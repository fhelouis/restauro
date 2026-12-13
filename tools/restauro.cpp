// FCP RESTAURO - riga di comando
//   restauro render IN.wav OUT.wav [--preset NOME] [--<id> valore ...] [--bits 16|24|32] [--layout chiave]
//   restauro assist IN.wav [OUT.wav] [--intent auto|dialogue|vocals|music|archive] [--strength 0|1|2]
//                                    [--seconds 20] [--json]
//           l'assistente ascolta (i primi --seconds secondi dal punto piu' ricco del file), dice cosa ha trovato,
//           costruisce la catena; con OUT.wav la applica a tutto il file
//   restauro params              elenco dei parametri (id, intervallo, partenza)
//   restauro presets             elenco dei preset
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "restauro/Assistant.h"
#include "restauro/Presets.h"
#include "restauro/Restauro.h"
#include "restauro/Wav.h"
#include "restauro/Yamnet.h"

using namespace restauro;

namespace {

double peakDb(const WavData& w) {
    double pk = 0;
    for (auto& c : w.ch) for (float v : c) pk = std::max(pk, double(std::fabs(v)));
    return linToDb(pk);
}

void printParams(const Params& p) {
    for (int m = 0; m < kNumModules; ++m) {
        if (p[moduleOnParam(m)] < 0.5) continue;
        std::printf("  %-8s", moduleKey(m));
        for (int i = 0; i < kNumParams; ++i) {
            const ParamInfo& in = paramInfo(i);
            if (i == moduleOnParam(m)) continue;
            const std::string id = in.id;
            static const char* pre[kNumModules] = {"clip", "click", "crack", "hum", "plos", "noise", "verb", "breath", "ess", "mouth", "tone", "level", "pause", "wind"};
            if (id.rfind(pre[m], 0) != 0) continue;
            std::printf("  %s %g%s", in.name, p[i], in.unit);
        }
        std::printf("\n");
    }
    if (std::fabs(p[pOutput]) > 0.01) std::printf("  output   %+.1f dB\n", p[pOutput]);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "uso: restauro render IN.wav OUT.wav [--preset NOME] [--id valore ...] [--bits 24]\n"
                             "     restauro assist IN.wav [OUT.wav] [--intent auto|dialogue|vocals|music|archive] [--strength 0|1|2] [--json]\n"
                             "     restauro params | presets\n");
        return 2;
    }
    const std::string cmd = argv[1];
    if (cmd == "params") {
        for (int i = 0; i < kNumParams; ++i) {
            const ParamInfo& p = paramInfo(i);
            std::printf("%-12s %-18s %8g .. %-8g partenza %-6g %s\n", p.id, p.name, p.min, p.max, p.def, p.unit);
        }
        return 0;
    }
    if (cmd == "presets") {
        size_t n = 0;
        const Preset* ps = presets(n);
        for (size_t i = 0; i < n; ++i) std::printf("%-22s %s\n", ps[i].name, ps[i].description);
        return 0;
    }
    if (cmd == "assist" && argc >= 3) {
        std::string out;
        int a0 = 3;
        if (argc > 3 && std::string(argv[3]).rfind("--", 0) != 0) { out = argv[3]; a0 = 4; }
        Assistant::Request rq;
        double seconds = 20;
        bool json = false;
        int bits = 0;
        for (int i = a0; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--json") { json = true; continue; }
            if (i + 1 >= argc) { std::fprintf(stderr, "argomento non valido: %s\n", a.c_str()); return 2; }
            const std::string v = argv[++i];
            if (a == "--intent") {
                rq.intent = -1;
                for (int k = 0; k < Assistant::kNumIntents; ++k) if (v == Assistant::intentKey(k)) rq.intent = k;
                if (rq.intent < 0) { std::fprintf(stderr, "intent sconosciuto: %s\n", v.c_str()); return 2; }
            } else if (a == "--strength") rq.strength = std::atoi(v.c_str());
            else if (a == "--seconds") seconds = std::atof(v.c_str());
            else if (a == "--bits") bits = std::atoi(v.c_str());
            else { std::fprintf(stderr, "argomento non valido: %s\n", a.c_str()); return 2; }
        }
        WavData w;
        std::string err;
        if (!readWav(argv[2], w, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        // il pezzo da ascoltare: quello di --seconds secondi con piu' energia (come se l'utente premesse LISTEN li')
        const size_t len = std::min(w.frames(), size_t(seconds * w.sampleRate));
        size_t best = 0;
        if (len < w.frames()) {
            const size_t hop = size_t(w.sampleRate);
            double be = -1;
            for (size_t st = 0; st + len <= w.frames(); st += hop) {
                double e = 0;
                for (auto& c : w.ch) for (size_t i = st; i < st + len; i += 16) e += double(c[i]) * c[i];
                if (e > be) { be = e; best = st; }
            }
        }
        rq.fs = w.sampleRate;
        for (auto& c : w.ch) rq.audio.emplace_back(c.begin() + long(best), c.begin() + long(best + len));
        Yamnet ym;
        const std::string model = findYamnetModel(argv[0]);
        if (!model.empty()) {
            std::string e2;
            if (ym.load(model, e2)) rq.yamnet = &ym;
            else if (!json) std::fprintf(stderr, "modello YAMNet non caricato: %s\n", e2.c_str());
        }
        const Assistant::Report r = Assistant::analyse(rq);
        if (!r.ok) { std::fprintf(stderr, "analisi non riuscita: %s\n", r.error.c_str()); return 1; }
        if (json) std::printf("%s\n", r.json().c_str());
        else {
            std::printf("ascoltati %.1f s da %.1f s; %s\n", r.seconds, double(best) / w.sampleRate,
                        r.neural ? "riconoscimento con YAMNet" : "senza YAMNet (solo misure)");
            if (!r.classes.empty()) {
                std::printf("cosa suona:");
                for (auto& c : r.classes) std::printf("  %s %.0f%%", c.first.c_str(), c.second * 100);
                std::printf("\n");
            }
            std::printf("scopo: %s\n", Assistant::intentKey(r.intent));
            std::printf("misure: segnale %.1f dBFS, rumore %.1f dBFS (SNR %.1f dB), riverbero %.2f s, ronzio %s, creste tagliate %.3f %%,\n"
                        "        click %.2f/s, grani %.1f/s, scoppi %.1f/min, respiri %.1f/min, esse +%.1f dB sul corpo\n",
                        r.signalDb, r.noiseDb, r.snrDb, r.rt60, r.humHz > 0 ? (std::to_string(r.humHz).substr(0, 5) + " Hz").c_str() : "no",
                        r.clipPct, r.clicksPerSec, r.cracklesPerSec, r.plosPerMin, r.breathPerMin, r.essDb);
            std::printf("catena (%d regolazioni provate sull'audio, corpo del suono %+.2f dB):\n", r.tried, -r.lossDb);
            printParams(r.params);
        }
        if (!out.empty()) {
            const int nch = int(w.ch.size());
            const double pin = peakDb(w);
            render(w.ch, w.sampleRate, r.params, layoutFor(nch), r.profile.valid() ? &r.profile : nullptr);
            if (!bits) bits = w.isFloat ? 32 : (w.bits == 16 ? 16 : 24);
            if (!writeWav(out, w, bits, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
            if (!json) std::printf("%s: picco %.2f -> %.2f dBFS\n", out.c_str(), pin, peakDb(w));
        }
        return 0;
    }
    if (cmd == "render" && argc >= 4) {
        Params p;
        int bits = 0;
        std::string layoutKey;
        for (int i = 4; i < argc; ++i) {
            std::string a = argv[i];
            if (a.rfind("--", 0) != 0 || i + 1 >= argc) { std::fprintf(stderr, "argomento non valido: %s\n", a.c_str()); return 2; }
            std::string id = a.substr(2), v = argv[++i];
            if (id == "bits") bits = std::atoi(v.c_str());
            else if (id == "layout") layoutKey = v;
            else if (id == "preset") {
                if (!applyPreset(v, p)) { std::fprintf(stderr, "preset sconosciuto: %s (restauro presets)\n", v.c_str()); return 2; }
            } else if (!p.set(id, std::atof(v.c_str()))) {
                std::fprintf(stderr, "parametro sconosciuto: %s (restauro params)\n", id.c_str()); return 2;
            }
        }
        WavData w;
        std::string err;
        if (!readWav(argv[2], w, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        const int nch = int(w.ch.size());
        const Layout lay = layoutKey.empty() ? layoutFor(nch) : layoutFromKey(layoutKey, nch);
        const double pin = peakDb(w);
        Meters m;
        render(w.ch, w.sampleRate, p, lay, nullptr, 512, &m);
        if (!bits) bits = w.isFloat ? 32 : (w.bits == 16 ? 16 : 24);
        if (!writeWav(argv[3], w, bits, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        std::printf("%s (%s, %d canali): picco %.2f -> %.2f dBFS\n", argv[3], lay.key, nch, pin, peakDb(w));
        std::printf("click %lld, grani %lld, creste %lld, scoppi %lld, respiri %lld, esse %lld; ronzio %.2f Hz; rumore %.1f dBFS\n",
                    m.events[mClick], m.events[mCrackle], m.events[mClip], m.events[mPlosive], m.events[mBreath], m.events[mEss], m.humHz,
                    m.noiseDb);
        return 0;
    }
    std::fprintf(stderr, "comando sconosciuto\n");
    return 2;
}
