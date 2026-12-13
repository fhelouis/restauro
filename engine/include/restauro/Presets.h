// FCP RESTAURO - preset di fabbrica. FILE GENERATO da tools/gen-presets.py (sorgente: presets.json): non modificarlo a mano.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <cstddef>
#include <string>

#include "restauro/Restauro.h"

namespace restauro {

struct PresetValue { const char* id; double value; };
struct Preset {
    const char* name;
    const char* group;
    const char* description;
    bool fc;                 // tra i preset di Feliciano Chiriaco
    PresetValue values[24];  // fino a 23 valori + chiusura; gli altri restano quelli di partenza
};

inline const Preset* presets(size_t& n) {
    static const Preset p[] = {
        {"Init", "", "Starting values", false, {{nullptr, 0}}},
        {"Dialogue cleanup", "Dialogue", "Everyday voice cleanup: hiss down, pops and harsh esses tamed", true, {{"noiseOn", 1}, {"noiseRed", 12}, {"plosOn", 1}, {"essOn", 1}, {"essThresh", 2}, {"essRange", 4}, {nullptr, 0}}},
        {"Noisy location", "Dialogue", "Outdoor or noisy room: strong noise reduction, smoother", false, {{"noiseOn", 1}, {"noiseRed", 20}, {"noiseSmooth", 75}, {"noiseThresh", 2}, {"plosOn", 1}, {"plosRange", 16}, {nullptr, 0}}},
        {"Echoey room", "Dialogue", "Voice recorded in a reflective room: less room, less noise", true, {{"verbOn", 1}, {"verbRed", 10}, {"verbTime", 0.8}, {"noiseOn", 1}, {"noiseRed", 8}, {nullptr, 0}}},
        {"Podcast polish", "Dialogue", "Spoken word ready to publish: noise, mouth clicks, breaths, pops, esses, tone and an even level", true, {{"noiseOn", 1}, {"noiseRed", 10}, {"mouthOn", 1}, {"breathOn", 1}, {"breathMode", 1}, {"breathBelow", 24}, {"plosOn", 1}, {"essOn", 1}, {"essRange", 4}, {"toneOn", 1}, {"levelOn", 1}, {"levelStrength", 60}, {nullptr, 0}}},
        {"Voice-over ready", "Dialogue", "Narration at -18 LUFS: clean, natural tone, level ridden, quiet pauses", true, {{"noiseOn", 1}, {"noiseRed", 12}, {"mouthOn", 1}, {"mouthSens", 55}, {"breathOn", 1}, {"breathMode", 1}, {"breathBelow", 30}, {"plosOn", 1}, {"essOn", 1}, {"essRange", 4}, {"toneOn", 1}, {"levelOn", 1}, {"levelStrength", 70}, {"levelTarget", 1}, {"levelLufs", -18}, {"pauseOn", 1}, {"pauseDepth", -24}, {nullptr, 0}}},
        {"Interview", "Dialogue", "Two voices at different distances: level evened out, room down between answers", false, {{"noiseOn", 1}, {"noiseRed", 10}, {"levelOn", 1}, {"levelStrength", 75}, {"levelSpeed", 1.5}, {"pauseOn", 1}, {"pauseDepth", -12}, {"pauseMin", 0.4}, {"toneOn", 1}, {nullptr, 0}}},
        {"Phone call rescue", "Dialogue", "Phone or old MP3 voice: highs rebuilt, body back, noise down", false, {{"noiseOn", 1}, {"noiseRed", 12}, {"toneOn", 1}, {"toneLows", 70}, {"toneHighs", 80}, {"toneBoom", 30}, {"levelOn", 1}, {nullptr, 0}}},
        {"Video call", "Dialogue", "Laptop or phone recordings: noise, room and clipped peaks", false, {{"clipOn", 1}, {"clipLevel", -1}, {"noiseOn", 1}, {"noiseRed", 15}, {"verbOn", 1}, {"verbRed", 8}, {"verbTime", 0.6}, {nullptr, 0}}},
        {"Vocal cleanup", "Vocals", "Sung or rapped vocal before the mix: gentle, keeps the air", true, {{"noiseOn", 1}, {"noiseRed", 8}, {"noiseSmooth", 70}, {"plosOn", 1}, {"plosRange", 10}, {"breathOn", 1}, {"breathRed", 6}, {nullptr, 0}}},
        {"Mouth clicks", "Vocals", "Lip smacks and mouth noise on close-mic vocals", true, {{"mouthOn", 1}, {"mouthSens", 60}, {"crackOn", 1}, {"crackSens", 40}, {nullptr, 0}}},
        {"Breaths down", "Vocals", "Breaths lowered by 10 dB, never cut", false, {{"breathOn", 1}, {"breathRed", 10}, {"breathSens", 55}, {nullptr, 0}}},
        {"Breaths under the voice", "Vocals", "Each breath kept 24 dB under the voice around it", false, {{"breathOn", 1}, {"breathMode", 1}, {"breathBelow", 24}, {nullptr, 0}}},
        {"Gentle rider", "Vocals", "Vocal level ridden slowly before the compressor", false, {{"levelOn", 1}, {"levelStrength", 40}, {"levelSpeed", 1.5}, {"levelPeaks", 30}, {nullptr, 0}}},
        {"Gentle hiss", "Music", "Light hiss reduction on finished music", false, {{"noiseOn", 1}, {"noiseRed", 6}, {"noiseSmooth", 80}, {nullptr, 0}}},
        {"Live recording", "Music", "Concert or rehearsal: noise, clicks and clipped peaks", false, {{"clipOn", 1}, {"clipLevel", -0.5}, {"clickOn", 1}, {"clickSens", 40}, {"noiseOn", 1}, {"noiseRed", 8}, {"noiseSmooth", 70}, {nullptr, 0}}},
        {"Vinyl", "Archive", "Records: clicks, crackle and surface hiss", true, {{"clickOn", 1}, {"clickSens", 55}, {"clickWidth", 1.5}, {"crackOn", 1}, {"crackSens", 50}, {"noiseOn", 1}, {"noiseRed", 8}, {"noiseSmooth", 70}, {nullptr, 0}}},
        {"Old 78 rpm", "Archive", "Shellac and very worn records: everything stronger", false, {{"clickOn", 1}, {"clickSens", 70}, {"clickWidth", 2.5}, {"crackOn", 1}, {"crackSens", 70}, {"noiseOn", 1}, {"noiseRed", 16}, {"noiseThresh", 2}, {"noiseSmooth", 80}, {nullptr, 0}}},
        {"Cassette hiss", "Archive", "Tape hiss without dulling the highs", false, {{"noiseOn", 1}, {"noiseRed", 12}, {"noiseSmooth", 75}, {nullptr, 0}}},
        {"Mains hum 50 Hz", "Repair", "Europe: hum and its harmonics", true, {{"humOn", 1}, {"humFreq", 50}, {"humHarm", 12}, {nullptr, 0}}},
        {"Mains hum 60 Hz", "Repair", "Americas and Japan: hum and its harmonics", false, {{"humOn", 1}, {"humFreq", 60}, {"humHarm", 12}, {nullptr, 0}}},
        {"Clipped recording", "Repair", "Rebuilds the flattened peaks (output 2 dB lower to make room)", true, {{"clipOn", 1}, {"clipLevel", -0.3}, {"output", -2}, {nullptr, 0}}},
    };
    n = sizeof(p) / sizeof(p[0]);
    return p;
}

inline bool applyPreset(const std::string& name, Params& out) {
    size_t n = 0;
    const Preset* ps = presets(n);
    for (size_t i = 0; i < n; ++i)
        if (name == ps[i].name) {
            out = Params();
            for (const PresetValue& v : ps[i].values) {
                if (!v.id) break;
                out.set(v.id, v.value);
            }
            return true;
        }
    return false;
}

}  // namespace restauro
