// FCP RESTAURO - restauro audio con assistente AI: catena di nove moduli in un solo plugin.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Ordine della catena (fisso, quello dei restauratori: prima si riparano i campioni rotti, poi i rumori stazionari,
// poi la stanza, per ultimi i dettagli della voce):
//   1. RIPARAZIONE NEL TEMPO (blocchi di ~11 ms con ~11 ms di anticipo)
//      DE-CLIP     ricostruisce le creste tagliate (interpolazione autoregressiva vincolata sopra la soglia)
//      DE-CLICK    trova i click col residuo di un modello autoregressivo (in avanti e all'indietro) e li riempie
//      DE-CRACKLE  stessa macchina, soglia piu' bassa e difetti piu' corti (fruscio a grani del vinile)
//   2. DE-HUM      stima e sottrae ronzio di rete e armoniche (demodulazione sincrona con aggancio di fase):
//                  nessun notch, il contenuto musicale alla stessa frequenza resta
//   3. STADIO SPETTRALE (STFT 2048 punti a 48 kHz, passo 1/4, due fotogrammi di anticipo per le decisioni)
//      DE-PLOSIVE  colpi di p e b: abbassa solo le basse sotto Freq durante lo scoppio
//      DE-WIND     vento sul microfono: pavimento largo delle basse fra un'armonica e l'altra; la voce bassa resta
//      DE-NOISE    rumore stazionario: profilo adattivo o imparato, guadagno MMSE log-spettrale con SNR a priori
//      DE-REVERB   coda della stanza: stima della riverberazione tarda dal tempo di riverbero (modello di Lebart)
//      BREATH      respiri: suoni piatti, deboli e senza basse fra le frasi; si abbassano di Reduction dB
//      DE-ESS      esse: banda sopra Split rispetto al corpo della voce
//      TONE        timbro della voce: low cut (fisso o che segue la voce), recupero delle basse e delle alte (anche
//                  ricostruite sopra il taglio di un MP3 o di un telefono), risonanze rimbombanti
//   (nella riparazione c'e' anche MOUTH: schiocchi di bocca e di saliva dentro le parole, stessa macchina dei click)
//   4. DINAMICA (anticipo di 250 ms)
//      LEVEL       livellatore: porta la voce a un volume costante (quello dell'originale o un obiettivo in LUFS),
//                  senza alzare le pause, e prende i picchi
//      PAUSES      abbassa la stanza fra le frasi, con le dissolvenze dentro la pausa: la voce non si tocca
//   5. Uscita: DELTA (solo cio' che si toglie), MIX con l'originale, OUTPUT.
// Latenza costante (dichiarata all'host) qualunque sia la catena accesa: la compensazione della DAW non cambia mai.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "restauro/Dsp.h"

namespace restauro {

// Parametri: ordine e id fissi (id dei parametri AU/VST3). Nuovi parametri solo in fondo.
enum ParamId {
    pActive, pDelta, pMix, pOutput,
    pClipOn, pClipLevel,
    pClickOn, pClickSens, pClickWidth,
    pCrackOn, pCrackSens,
    pHumOn, pHumFreq, pHumHarm, pHumAmount,
    pPlosOn, pPlosSens, pPlosFreq, pPlosRange,
    pNoiseOn, pNoiseRed, pNoiseThresh, pNoiseSmooth, pNoiseMode,
    pVerbOn, pVerbRed, pVerbTime,
    pBreathOn, pBreathSens, pBreathRed,
    pEssOn, pEssThresh, pEssRange, pEssSplit,
    // dalla 1.0.0 in poi (in coda: gli id di sopra non cambiano)
    pMouthOn, pMouthSens,
    pToneOn, pToneLows, pToneHighs, pToneBoom, pToneCut, pToneCutFreq,
    pBreathMode, pBreathBelow, pBreathFade,
    pLevelOn, pLevelSpeed, pLevelStrength, pLevelPeaks, pLevelGate, pLevelGateDb, pLevelTarget, pLevelLufs,
    pPauseOn, pPauseDetect, pPauseThresh, pPauseDepth, pPauseMin, pPauseFadeOut, pPauseFadeIn,
    // 1.2.0
    pWindOn, pWindSens, pWindRed, pWindFreq,
    kNumParams
};

// Moduli nell'ordine della catena
// (i nuovi in coda; l'ordine della catena e' quello del commento in cima)
enum Module { mClip, mClick, mCrackle, mHum, mPlosive, mNoise, mReverb, mBreath, mEss, mMouth, mTone, mLevel, mPause, mWind, kNumModules };
const char* moduleKey(int m);   // "clip", "click"...
const char* moduleName(int m);  // "De-clip", "De-click"... (nomi dei plugin staccati e delle schede dell'editor)
std::vector<int> moduleParams(int m);  // manopole del modulo, senza l'accensione
int moduleOnParam(int m);       // id del parametro di accensione del modulo

struct ParamInfo {
    const char* id;     // id stabile ("noiseRed")
    const char* name;   // nome mostrato ("Noise Reduction")
    double min, max, def;
    const char* unit;   // "dB", "Hz", "%", "ms", "s", ""
    int steps;          // 0 continuo, altrimenti numero di valori (interruttori: 2)
    bool log;           // manopola logaritmica
};
const ParamInfo& paramInfo(int i);
int paramIndex(const std::string& id);  // -1 se non c'e'
const char* switchLabel(int i, int v);  // "Off"/"On", NoiseMode "Adaptive"/"Learned"

struct Params {
    double v[kNumParams];
    Params();
    double& operator[](int i) { return v[i]; }
    double operator[](int i) const { return v[i]; }
    bool set(const std::string& id, double value);  // false se l'id non c'e'; valore limitato all'intervallo
};

// Formati dei canali (ordine dell'host e dei file WAV)
enum class Format { Mono, Stereo, Quad, S51, S71, S714, Discrete };
struct Layout {
    Format format = Format::Stereo;
    int channels = 2;
    std::vector<std::pair<int, int>> pairs;
    std::vector<int> monos;
    int lfe = -1;                // l'LFE passa (solo ritardato)
    std::vector<double> weight;
    const char* key = "stereo";
};
enum ChannelOrder { kOrderSmpte, kOrderFilm, kOrderDts, kOrderAac, kNumOrders };
const char* orderKey(int order);
const char* orderName(int order);
int orderFromKey(const std::string& key);
const int* orderPerm(int order, int channels);
Layout layoutFor(int channels);
Layout layoutFromKey(const std::string& key, int channels);

// Profilo del rumore imparato: potenza per bin (dB) di una FFT di n punti a fs. Si riadatta a ogni frequenza.
struct NoiseProfile {
    double fs = 0;
    int n = 0;
    std::vector<float> db;  // n/2+1 valori
    bool valid() const { return fs > 0 && n > 0 && db.size() == size_t(n / 2 + 1); }
};

struct Meters {
    double inPeakDb = -240, outPeakDb = -240;
    double modDb[kNumModules] = {};  // quanto toglie ogni modulo nel blocco (dB >= 0; per clip/click/crackle i campioni riparati)
    long long events[kNumModules] = {};  // eventi dall'avvio: creste, click, grani, scoppi, respiri, esse
    double humHz = 0, humDb = -240;  // frequenza agganciata e livello del ronzio stimato
    double noiseDb = -240;           // livello del rumore stimato (dBFS, banda larga)
    double residualDb = -240;        // livello di cio' che si toglie (DELTA, dBFS)
    double levelDb = 0, peakDb = 0, pauseDb = 0;  // guadagni della dinamica adesso (LEVEL, picchi presi, PAUSES)
    double loudLufs = -240;          // volume della voce in uscita (LUFS, solo la voce)
    double voiceHz = 0, cutHz = 0;   // intonazione bassa della voce e low cut di TONE in uso
    double lowsDb = 0, highsDb = 0;  // correzioni di TONE adesso (basse, alte)
    double bandHz = 0;               // taglio delle alte trovato (MP3, telefono); 0 se la banda e' piena
    bool learning = false, profile = false, overload = false;
};

class Repair;
class Hum;
class Spectral;
class Dynamics;

class Engine {
public:
    Engine();
    ~Engine();
    void prepare(double sampleRate, const Layout& layout, int maxBlock);  // alloca: fuori dal thread audio
    // Un solo modulo (i plugin staccati "RESTAURO De-noise"...): girano solo gli stadi che gli servono, quindi meno
    // latenza e meno CPU. -1 = catena intera. Va chiamato prima di prepare.
    void setOnly(int module);
    void setParams(const Params& p);                                     // senza allocazioni
    void reset();
    void process(float* const* ch, int n);  // sul posto, ch[0..channels-1]
    int latency() const { return L_; }
    void setBypass(bool on) { bypass_ = on; }
    const Layout& layout() const { return lay_; }
    const Params& params() const { return p_; }
    Meters meters() const;
    double sampleRate() const { return fs_; }

    // Profilo del rumore: LEARN ascolta il rumore (un passaggio senza voce) finche' non si ferma.
    void startLearn();
    void stopLearn();                     // il profilo imparato diventa quello in uso (modo LEARNED)
    bool learning() const;
    NoiseProfile profile() const;         // copia (fuori dal thread audio)
    void setProfile(const NoiseProfile& p);  // fuori dal thread audio; il motore lo prende al blocco dopo

private:
    Layout lay_;
    Params p_;
    double fs_ = 48000;
    int L_ = 0, maxBlock_ = 0, nch_ = 0;
    bool useRep_ = true, useHum_ = true, useSpec_ = true, useDyn_ = true;
    std::unique_ptr<Repair> rep_;
    std::unique_ptr<Hum> hum_;
    std::unique_ptr<Spectral> spec_;
    std::unique_ptr<Dynamics> dyn_;
    std::vector<double> vad_;                      // voce si'/no per campione (dallo stadio spettrale alla dinamica)
    std::vector<std::vector<double>> work_, dry_;  // blocchi di lavoro e linea di ritardo dell'asciutto
    std::vector<double*> wptr_;
    int dryPos_ = 0, dryLen_ = 0;
    Smoothed active_, mix_, out_, delta_;
    bool bypass_ = false;
    Meters m_;
};

// Render offline (latenza compensata: l'uscita e' allineata all'ingresso). profile opzionale.
void render(std::vector<std::vector<float>>& ch, double sampleRate, const Params& p, const Layout& lay,
            const NoiseProfile* profile = nullptr, int block = 512, Meters* meters = nullptr);

}  // namespace restauro
