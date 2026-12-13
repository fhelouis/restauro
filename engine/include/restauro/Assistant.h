// FCP RESTAURO - ASSISTENTE: ascolta qualche secondo di audio, capisce cosa e' e cosa non va, costruisce la catena
// e regola i moduli provandoli sull'audio stesso.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
//   1. COSA SUONA: la rete neurale YAMNet (Google, Apache 2.0, 521 classi AudioSet) riconosce parlato, canto, rap,
//      musica e i rumori (ronzio, fruscio, statico, crepitio, vento, riverbero). Senza il modello: misure sulle pause.
//   2. COSA NON VA: misure dirette, una per difetto: creste piatte (taglio), click e grani (residuo del modello AR),
//      ronzio (spettro lungo: armoniche di 50 o 60 Hz ferme in tutti i segmenti), rumore (pause o minimi per bin),
//      riverbero (pendenza dei decadimenti liberi), scoppi, respiri, esse, schiocchi e timbro (stadio spettrale in sola
//      misura), volume che va su e giu' e pause (LEVEL e PAUSES).
//   3. LA CATENA: i moduli che servono per quel materiale e quello scopo (Intent) e quella forza (Strength).
//   4. LA REGOLAZIONE: DE-NOISE e DE-REVERB si provano sull'audio catturato con piu' valori; si tiene il piu' forte
//      che non toglie corpo al suono pieno (perdita media sotto 0,6 dB e nessuna banda oltre 1,5 dB a forza
//      normale): la voce non deve mai calare.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "restauro/Restauro.h"

namespace restauro {

class Yamnet;

namespace Assistant {

enum Intent { kAuto, kDialogue, kVocals, kMusic, kArchive, kNumIntents };
const char* intentKey(int i);  // "auto", "dialogue", "vocals", "music", "archive"

struct Request {
    std::vector<std::vector<float>> audio;  // canali x campioni (almeno 2 s)
    double fs = 48000;
    int intent = kAuto;
    int strength = 1;                       // 0 delicato, 1 normale, 2 forte
    const Yamnet* yamnet = nullptr;         // facoltativo
    std::function<bool(double)> progress;   // 0..1; false = annulla
};

struct Finding {
    int module = 0;
    double severity = 0;  // 0..1
    double value = 0;     // misura principale (vedi Report)
};

struct Report {
    bool ok = false;
    std::string error;
    int intent = kAuto;            // quello usato (risolto da AUTO)
    double seconds = 0;
    bool neural = false;           // YAMNet usato
    std::vector<std::pair<std::string, double>> classes;  // classi piu' probabili
    double speech = 0, singing = 0, music = 0;
    // misure
    double signalDb = -120, noiseDb = -120, snrDb = 0, rt60 = 0, humHz = 0, humDb = -120, clipPct = 0;
    double clicksPerSec = 0, cracklesPerSec = 0, plosPerMin = 0, breathPerMin = 0, essDb = 0;
    double windDb = -120;          // quanto toglie DE-WIND rispetto al totale (voce pulita: sotto -40)
    double mouthPerSec = 0;        // schiocchi di bocca
    double lowsDb = 0, highsDb = 0, bandHz = 0, voiceHz = 0;  // TONE: correzioni che servirebbero, banda tagliata, voce
    double spreadDb = 0;           // quanto il volume della voce va su e giu' (secondi forti contro piano, dB)
    double gapPct = 0;             // tempo senza voce (pause fra le frasi, %)
    int tried = 0;                 // regolazioni provate sull'audio
    double lossDb = 0;             // perdita del suono pieno con la catena scelta
    Params params;
    NoiseProfile profile;
    std::vector<Finding> findings;  // un elemento per modulo acceso o difetto trovato
    std::string json() const;
};

Report analyse(const Request& rq);

}  // namespace Assistant
}  // namespace restauro
