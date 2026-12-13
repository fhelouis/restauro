// FCP RESTAURO - parametri, moduli, formati e ordine dei canali.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "restauro/Restauro.h"

#include <cstring>

namespace restauro {

// ---------------------------------------------------------------- parametri
static const ParamInfo kInfo[kNumParams] = {
    {"active", "Active", 0, 1, 1, "", 2, false},
    {"delta", "Delta", 0, 1, 0, "", 2, false},                  // ascolto di cio' che viene tolto
    {"mix", "Mix", 0, 100, 100, "%", 0, false},
    {"output", "Output", -12, 12, 0, "dB", 0, false},
    // DE-CLIP
    {"clipOn", "Clipping", 0, 1, 0, "", 2, false},
    {"clipLevel", "Clip Level", -24, 0, -0.3, "dB", 0, false},  // dBFS: da qui in su un campione e' tagliato
    // DE-CLICK
    {"clickOn", "Clicks", 0, 1, 0, "", 2, false},
    {"clickSens", "Click Sensitivity", 0, 100, 50, "%", 0, false},
    {"clickWidth", "Click Width", 0.2, 4, 1, "ms", 0, true},    // click piu' lunghi di 1,5 x Width sono transienti veri
    // DE-CRACKLE
    {"crackOn", "Crackle", 0, 1, 0, "", 2, false},
    {"crackSens", "Crackle Sensitivity", 0, 100, 50, "%", 0, false},
    // DE-HUM
    {"humOn", "Hum", 0, 1, 0, "", 2, false},
    {"humFreq", "Hum Frequency", 40, 70, 50, "Hz", 0, false},
    {"humHarm", "Hum Harmonics", 1, 32, 8, "", 32, false},
    {"humAmount", "Hum Amount", 0, 100, 100, "%", 0, false},
    // DE-PLOSIVE
    {"plosOn", "Plosives", 0, 1, 0, "", 2, false},
    {"plosSens", "Plosive Sensitivity", 0, 100, 50, "%", 0, false},
    {"plosFreq", "Plosive Frequency", 60, 400, 160, "Hz", 0, true},
    {"plosRange", "Plosive Range", 0, 24, 12, "dB", 0, false},
    // DE-NOISE
    {"noiseOn", "Noise", 0, 1, 0, "", 2, false},
    {"noiseRed", "Noise Reduction", 0, 40, 12, "dB", 0, false},
    {"noiseThresh", "Noise Threshold", -12, 12, 0, "dB", 0, false},
    {"noiseSmooth", "Noise Smoothing", 0, 100, 50, "%", 0, false},
    {"noiseMode", "Noise Profile", 0, 1, 0, "", 2, false},       // 0 adattivo, 1 imparato (LEARN)
    // DE-REVERB
    {"verbOn", "Less Room", 0, 1, 0, "", 2, false},
    {"verbRed", "Reverb Reduction", 0, 30, 10, "dB", 0, false},
    {"verbTime", "Reverb Time", 0.1, 6, 0.8, "s", 0, true},
    // BREATH
    {"breathOn", "Breath", 0, 1, 0, "", 2, false},
    {"breathSens", "Breath Sensitivity", 0, 100, 50, "%", 0, false},
    {"breathRed", "Breath Reduction", 0, 30, 10, "dB", 0, false},
    // DE-ESS
    {"essOn", "Esses", 0, 1, 0, "", 2, false},
    {"essThresh", "Ess Threshold", -20, 20, 0, "dB", 0, false},  // dB delle esse sopra il corpo della voce
    {"essRange", "Ess Range", 0, 12, 5, "dB", 0, false},
    {"essSplit", "Ess Split", 2000, 9000, 4500, "Hz", 0, true},
    // MOUTH (schiocchi di bocca)
    {"mouthOn", "Mouth Noise", 0, 1, 0, "", 2, false},
    {"mouthSens", "Mouth Sensitivity", 0, 100, 50, "%", 0, false},
    // TONE
    {"toneOn", "Tone", 0, 1, 0, "", 2, false},
    {"toneLows", "Recover Lows", 0, 100, 50, "%", 0, false},
    {"toneHighs", "Recover Highs", 0, 100, 50, "%", 0, false},
    {"toneBoom", "Tame Boom", 0, 100, 25, "%", 0, false},
    {"toneCut", "Low Cut", 0, 2, 0, "", 3, false},                 // 0 segue la voce, 1 fisso, 2 spento
    {"toneCutFreq", "Low Cut Frequency", 20, 500, 80, "Hz", 0, true},
    // BREATH (in piu')
    {"breathMode", "Breath Mode", 0, 1, 0, "", 2, false},         // 0 Reduction fissa, 1 sotto la voce di Below dB
    {"breathBelow", "Breath Below Voice", 6, 50, 32, "dB", 0, false},  // 50: tolti
    {"breathFade", "Breath Fade", 20, 400, 40, "ms", 0, true},
    // LEVEL
    {"levelOn", "Level", 0, 1, 0, "", 2, false},
    {"levelSpeed", "Level Speed", 0.1, 5, 0.75, "s", 0, true},
    {"levelStrength", "Level Strength", 0, 100, 50, "%", 0, false},
    {"levelPeaks", "Catch Peaks", 0, 100, 50, "%", 0, false},
    {"levelGate", "Level Exclude", 0, 1, 0, "", 2, false},       // 0 Auto (solo la voce), 1 sotto Exclude Level
    {"levelGateDb", "Exclude Below", -60, 0, -45, "dB", 0, false},
    {"levelTarget", "Level Target", 0, 1, 0, "", 2, false},      // 0 come l'originale, 1 Target LUFS
    {"levelLufs", "Target Loudness", -32, -10, -23, "LUFS", 0, false},
    // PAUSES
    {"pauseOn", "Pauses", 0, 1, 0, "", 2, false},
    {"pauseDetect", "Pause Detection", 0, 1, 0, "", 2, false},   // 0 voce, 1 soglia
    {"pauseThresh", "Pause Threshold", -60, 0, -40, "dB", 0, false},
    {"pauseDepth", "Pause Level", -80, 0, -20, "dB", 0, false},   // -80: silenzio
    {"pauseMin", "Shortest Pause", 0.05, 3, 0.25, "s", 0, true},
    {"pauseFadeOut", "Pause Fade Out", 10, 750, 150, "ms", 0, true},
    {"pauseFadeIn", "Pause Fade In", 10, 200, 100, "ms", 0, true},
    // DE-WIND
    {"windOn", "Wind", 0, 1, 0, "", 2, false},
    {"windSens", "Wind Sensitivity", 0, 100, 35, "%", 0, false},
    {"windRed", "Wind Reduction", 0, 40, 24, "dB", 0, false},
    {"windFreq", "Wind Frequency", 80, 1000, 350, "Hz", 0, true},  // fin qui lavora intero, poi sfuma in un'ottava
};

const ParamInfo& paramInfo(int i) { return kInfo[std::max(0, std::min(kNumParams - 1, i))]; }
int paramIndex(const std::string& id) {
    for (int i = 0; i < kNumParams; ++i)
        if (id == kInfo[i].id) return i;
    return -1;
}
const char* switchLabel(int i, int v) {
    if (i == pNoiseMode) return v ? "Learned" : "Adaptive";
    if (i == pToneCut) return v == 0 ? "Follow Voice" : v == 1 ? "Fixed" : "Off";
    if (i == pBreathMode) return v ? "Below Voice" : "Reduction";
    if (i == pLevelGate) return v ? "Manual" : "Auto";
    if (i == pLevelTarget) return v ? "Target" : "Match Original";
    if (i == pPauseDetect) return v ? "Threshold" : "Voice";
    return v ? "On" : "Off";
}
Params::Params() { for (int i = 0; i < kNumParams; ++i) v[i] = kInfo[i].def; }
bool Params::set(const std::string& id, double value) {
    int i = paramIndex(id);
    if (i < 0) return false;
    v[i] = clampd(value, kInfo[i].min, kInfo[i].max);
    if (kInfo[i].steps) v[i] = std::round(v[i]);
    return true;
}

const char* moduleKey(int m) {
    static const char* k[kNumModules] = {"clip", "click", "crackle", "hum", "plosive", "noise", "reverb", "breath", "ess",
                                             "mouth", "tone", "level", "pause", "wind"};
    return k[m >= 0 && m < kNumModules ? m : 0];
}
const char* moduleName(int m) {
    static const char* n[] = {"Clipping", "Clicks", "Crackle", "Hum", "Plosives", "Noise", "Less Room", "Breaths", "Esses",
                              "Mouth Noise", "Tone", "Steady Level", "Pauses", "Wind"};
    static_assert(sizeof(n) / sizeof(n[0]) == kNumModules, "un nome per modulo");
    return m >= 0 && m < kNumModules ? n[m] : "";
}
std::vector<int> moduleParams(int m) {
    switch (m) {
        case mClip: return {pClipLevel};
        case mClick: return {pClickSens, pClickWidth};
        case mCrackle: return {pCrackSens};
        case mHum: return {pHumFreq, pHumHarm, pHumAmount};
        case mPlosive: return {pPlosSens, pPlosFreq, pPlosRange};
        case mNoise: return {pNoiseRed, pNoiseThresh, pNoiseSmooth, pNoiseMode};
        case mReverb: return {pVerbRed, pVerbTime};
        case mBreath: return {pBreathMode, pBreathSens, pBreathRed, pBreathBelow, pBreathFade};
        case mEss: return {pEssThresh, pEssRange, pEssSplit};
        case mMouth: return {pMouthSens};
        case mTone: return {pToneLows, pToneHighs, pToneBoom, pToneCut, pToneCutFreq};
        case mLevel: return {pLevelTarget, pLevelLufs, pLevelSpeed, pLevelStrength, pLevelPeaks, pLevelGate, pLevelGateDb};
        case mPause: return {pPauseDetect, pPauseThresh, pPauseDepth, pPauseMin, pPauseFadeOut, pPauseFadeIn};
        case mWind: return {pWindSens, pWindRed, pWindFreq};
    }
    return {};
}
int moduleOnParam(int m) {
    static const int k[kNumModules] = {pClipOn, pClickOn, pCrackOn, pHumOn, pPlosOn, pNoiseOn, pVerbOn, pBreathOn, pEssOn,
                                       pMouthOn, pToneOn, pLevelOn, pPauseOn, pWindOn};
    return k[m >= 0 && m < kNumModules ? m : 0];
}

// ---------------------------------------------------------------- formati
Layout layoutFor(int n) {
    Layout l;
    l.channels = n;
    l.weight.assign(size_t(std::max(n, 1)), 1.0);
    auto sur = [&](int i) { l.weight[size_t(i)] = 1.41; };
    switch (n) {
        case 1: l.format = Format::Mono; l.key = "mono"; l.monos = {0}; break;
        case 2: l.format = Format::Stereo; l.key = "stereo"; l.pairs = {{0, 1}}; break;
        case 4: l.format = Format::Quad; l.key = "quad"; l.pairs = {{0, 1}, {2, 3}}; sur(2); sur(3); break;
        case 6:  // L R C LFE Ls Rs
            l.format = Format::S51; l.key = "5.1"; l.pairs = {{0, 1}, {4, 5}}; l.monos = {2}; l.lfe = 3;
            sur(4); sur(5); break;
        case 8:  // L R C LFE + due coppie surround (laterali e posteriori, in qualsiasi ordine)
            l.format = Format::S71; l.key = "7.1"; l.pairs = {{0, 1}, {4, 5}, {6, 7}}; l.monos = {2}; l.lfe = 3;
            for (int i = 4; i < 8; ++i) sur(i);
            break;
        case 12:  // 7.1 + Ltf Rtf Ltr Rtr
            l.format = Format::S714; l.key = "7.1.4";
            l.pairs = {{0, 1}, {4, 5}, {6, 7}, {8, 9}, {10, 11}}; l.monos = {2}; l.lfe = 3;
            for (int i = 4; i < 8; ++i) sur(i);
            break;
        default:
            l.format = Format::Discrete; l.key = "discrete";
            for (int i = 0; i < n; ++i) l.monos.push_back(i);
    }
    if (l.lfe >= 0) l.weight[size_t(l.lfe)] = 0.0;
    return l;
}
// ---------------------------------------------------------------- ordine dei canali
const char* orderKey(int o) {
    static const char* k[kNumOrders] = {"smpte", "film", "dts", "aac"};
    return k[o >= 0 && o < kNumOrders ? o : 0];
}
const char* orderName(int o) {
    static const char* k[kNumOrders] = {"SMPTE / ITU", "Film / Pro Tools", "DTS", "AAC / MPEG"};
    return k[o >= 0 && o < kNumOrders ? o : 0];
}
int orderFromKey(const std::string& key) {
    for (int o = 0; o < kNumOrders; ++o) if (key == orderKey(o)) return o;
    return kOrderSmpte;
}
const int* orderPerm(int o, int n) {
    //                                     L  R  C  LFE Ls Rs Lrs Rrs Ltf Rtf Ltr Rtr
    static const int film51[6] = {0, 2, 1, 5, 3, 4};                              // L C R Ls Rs LFE
    static const int dts51[6] = {0, 1, 4, 5, 2, 3};                               // L R Ls Rs C LFE
    static const int aac51[6] = {1, 2, 0, 5, 3, 4};                               // C L R Ls Rs LFE
    static const int film71[12] = {0, 2, 1, 7, 3, 4, 5, 6, 8, 9, 10, 11};         // L C R Ls Rs Lrs Rrs LFE (+ alti)
    static const int dts71[12] = {0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 10, 11};          // L R Ls Rs C LFE Lrs Rrs (+ alti)
    static const int aac71[12] = {1, 2, 0, 7, 3, 4, 5, 6, 8, 9, 10, 11};          // C L R Ls Rs Lrs Rrs LFE (+ alti)
    if (o <= kOrderSmpte || o >= kNumOrders) return nullptr;
    if (n == 6) return o == kOrderFilm ? film51 : o == kOrderDts ? dts51 : aac51;
    if (n == 8 || n == 12) return o == kOrderFilm ? film71 : o == kOrderDts ? dts71 : aac71;
    return nullptr;
}

Layout layoutFromKey(const std::string& key, int n) {
    static const std::pair<const char*, int> keys[] = {{"mono", 1}, {"stereo", 2}, {"quad", 4},
                                                       {"5.1", 6}, {"7.1", 8}, {"7.1.4", 12}};
    for (auto& k : keys)
        if (key == k.first && n == k.second) return layoutFor(n);
    Layout l = layoutFor(n);
    if (key == "discrete") {
        l.format = Format::Discrete; l.key = "discrete"; l.pairs.clear(); l.monos.clear(); l.lfe = -1;
        l.weight.assign(size_t(n), 1.0);
        for (int i = 0; i < n; ++i) l.monos.push_back(i);
    }
    return l;
}


}  // namespace restauro
