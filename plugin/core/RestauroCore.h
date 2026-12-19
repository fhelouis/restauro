// FCP RESTAURO - nucleo del plugin, comune ad AU e VST3.
// Audio: il motore restauro::Engine su 1-16 canali (stessi ingressi e uscite), con conversione dell'ordine dei canali
// ("protocollo multicanale") scelto nell'interfaccia per l'ingresso e per l'uscita.
// Interfaccia: comandi JSON in ingresso (set, begin, end, ui, order, assist, learn, profile), eventi JSON in uscita
// (params, ui, layout, meters, assist, profile, audio per lo SCOPE). Senza un'email valida l'audio passa senza
// elaborazione (sempre con la stessa latenza, cosi' la compensazione della DAW non cambia).
//
// ASSISTENTE: con "listen" il thread audio copia l'ingresso (coppia frontale) in un buffer gia' pronto, fino a 20 s;
// con "analyze" (o a 20 s) un thread a parte lo analizza (YAMNet + misure + prove del motore sull'audio) e manda il
// rapporto; con "apply" la catena proposta diventa i parametri (registrati dalla DAW come un cambio dell'utente).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "HostMusic.h"
#include "restauro/Assistant.h"
#include "restauro/Restauro.h"

namespace restauro {

constexpr const char* kRestauroVersion = "1.4.3";

class Yamnet;
class Spectrum;

class RestauroCore {
public:
    static constexpr int kMaxCh = 16;

    // format "AU" o "VST3"; module -1 = RESTAURO intero (catena, assistente, spettro), altrimenti il plugin di un solo
    // modulo (mNoise = "RESTAURO Noise"): sempre acceso, con le sue manopole piu' Mix, Output e Delta
    explicit RestauroCore(const std::string& format, int module = -1);
    ~RestauroCore();

    // ---- lato host (thread audio: prepare/reset non durante process)
    void prepare(double fs, int maxBlock, int channels);
    void reset();
    // in e out possono coincidere (sul posto). Mai allocazioni ne' blocchi.
    void process(const float* const* in, float* const* out, int nch, int n);
    int channels() const { return nch_; }
    double sampleRate() const { return fs_; }
    void setHostBypass(bool on) { hostBypass_.store(on); }
    bool hostBypass() const { return hostBypass_.load(); }
    static bool channelsSupported(int n) { return n >= 1 && n <= kMaxCh; }
    int latency() const { return engine_.latency(); }

    // Parametri in unita' reali (ordine di restauro::ParamId)
    static int paramCount() { return kNumParams; }
    int module() const { return module_; }
    const std::vector<int>& hostParams() const { return host_; }  // i parametri mostrati alla DAW, nel suo ordine
    bool hasParam(int i) const { return i >= 0 && i < kNumParams && has_[i]; }
    // posizione della DAW all'inizio del prossimo process (thread audio); valid falso se la DAW non la da'.
    // music: tempo, metro e battute (il righello dello SPETTRO segue la griglia della DAW)
    void setTransport(bool valid, bool playing, long long samplePos, const HostMusic& music = HostMusic()) {
        tValid_ = valid; tPlay_ = playing; tPos_ = samplePos; tMus_ = music;
    }
    // Ordine in cui la DAW elenca i parametri (Ableton Live e Push: banchi da 8). Banco 1: uscita e i tre moduli piu'
    // usati; poi riparazione, ronzio, voce, i dettagli.
    static int hostOrder(int k) {
        static const int o[] = {pActive,    pMix,        pOutput,     pDelta,      pNoiseOn,   pNoiseRed,  pVerbOn,      pVerbRed,
                                pClickOn,   pClickSens,  pCrackOn,    pCrackSens,  pClipOn,    pClipLevel, pHumOn,       pHumAmount,
                                pPlosOn,    pPlosRange,  pBreathOn,   pBreathRed,  pEssOn,     pEssRange,  pEssThresh,   pEssSplit,
                                pNoiseThresh, pNoiseSmooth, pNoiseMode, pVerbTime, pClickWidth, pHumFreq,  pHumHarm,     pPlosSens,
                                pPlosFreq,  pBreathSens, pMouthOn,    pMouthSens,  pToneOn,    pToneLows,  pToneHighs,   pToneBoom,
                                pLevelOn,   pLevelStrength, pLevelSpeed, pLevelPeaks, pPauseOn, pPauseDepth, pPauseMin,  pBreathMode,
                                pBreathBelow, pBreathFade, pToneCut,  pToneCutFreq, pLevelTarget, pLevelLufs, pLevelGate, pLevelGateDb,
                                pPauseDetect, pPauseThresh, pPauseFadeOut, pPauseFadeIn, pWindOn,   pWindRed,     pWindSens,  pWindFreq};
        static_assert(sizeof(o) / sizeof(o[0]) == kNumParams, "ogni parametro una volta nell'ordine della DAW");
        return k >= 0 && k < kNumParams ? o[k] : k;
    }
    double param(int i) const { return i >= 0 && i < kNumParams ? vals_[i].load(std::memory_order_relaxed) : 0.0; }
    void setParamFromHost(int i, double v);  // sicuro dal thread audio

    // Stato nel progetto della DAW: parametri, profilo del rumore, ordine dei canali e stato dell'interfaccia (JSON)
    std::string saveState() const;
    bool loadState(const std::string& json);

    // Cambi dall'interfaccia che l'host deve registrare (automazione): valore e gesto (inizio/fine trascinamento)
    std::function<void(int index, double value)> onParamFromUi;
    std::function<void(int index, bool begin)> onGesture;

    // ---- lato interfaccia
    void attachUi(std::function<void(const std::string&)> emit);
    void detachUi();
    void handle(const std::string& json);
    // editor con lo spettro (solo RESTAURO intero)
    void attachEditor(std::function<void(const std::string&)> emit);
    void detachEditor();
    void handleEditor(const std::string& json);
    Spectrum* spectrum();  // lo crea la prima volta
    bool editorPage() const { return editorPage_.load(); }  // pagina aperta l'ultima volta in questa istanza
    std::string versionTag() const;  // es. "1.0.0 (AU)"
    int inOrder() const { return inOrder_.load(); }
    int outOrder() const { return outOrder_.load(); }

    struct UiLink {
        std::mutex m;
        RestauroCore* core = nullptr;
    };
    std::shared_ptr<UiLink> uiLink() const { return link_; }

private:
    void emit(const std::string& json);
    void emitParams();
    void emitLayout();
    void emitUi();
    void emitProfile();
    void emitAssist();
    void timerLoop();
    void setFromUi(int i, double v);
    void startAnalysis();
    void applyReport();

    std::string format_;
    int module_ = -1;
    std::vector<int> host_;
    bool has_[kNumParams] = {};
    bool tValid_ = false, tPlay_ = false;
    long long tPos_ = 0;
    HostMusic tMus_;
    std::mutex specMx_;
    std::unique_ptr<Spectrum> specOwner_;
    std::atomic<Spectrum*> spec_{nullptr};
    std::atomic<bool> editorPage_{false};
    double fs_ = 48000;
    int maxBlock_ = 0, nch_ = 2;
    Engine engine_;
    Layout layout_;

    std::atomic<double> vals_[kNumParams];
    std::atomic<unsigned> gen_{1};
    unsigned appliedGen_ = 0;
    std::atomic<unsigned> hostGen_{0};
    std::atomic<int> inOrder_{kOrderSmpte}, outOrder_{kOrderSmpte};
    std::atomic<bool> hostBypass_{false};
    std::vector<float> work_;   // canali x maxBlock (ordine interno SMPTE)
    std::vector<float*> ptr_;

    // misure (scritte dal thread audio, lette dall'orologio)
    std::atomic<double> inPk_{0}, outPk_{0}, outMs_{0};
    std::atomic<double> mod_[kNumModules];
    std::atomic<long long> ev_[kNumModules];
    std::atomic<double> humHz_{0}, humDb_{-240}, noiseDb_{-240}, resDb_{-240};
    std::atomic<double> levelDb_{0}, peakDb_{0}, pauseDb_{0}, loudLufs_{-240}, voiceHz_{0}, cutHz_{0}, lowsDb_{0}, highsDb_{0}, bandHz_{0};
    std::atomic<bool> over_{false}, locked_{false}, learning_{false}, hasProfile_{false};
    double outMsAcc_ = 0;
    bool profileSent_ = false, learningSent_ = false, hpSent_ = false;

    // audio per lo SCOPE: coppia frontale in ingresso e in uscita
    static constexpr int kRing = 1 << 16;
    std::vector<float> rIL_, rIR_, rOL_, rOR_;
    std::atomic<unsigned long long> ringW_{0};
    unsigned long long ringR_ = 0;

    // assistente: cattura dell'ingresso (preparata in prepare), analisi in un thread a parte
    static constexpr double kCaptureSecs = 20.0;
    std::vector<float> capL_, capR_;
    std::atomic<size_t> capN_{0};
    std::atomic<bool> capturing_{false};
    size_t capMax_ = 0;
    std::atomic<int> aState_{0};  // 0 fermo, 1 ascolto, 2 analisi, 3 pronto, 4 errore
    std::atomic<double> aProgress_{0};
    std::atomic<bool> aCancel_{false};
    int aIntent_ = Assistant::kAuto, aStrength_ = 1;
    std::thread worker_;
    std::mutex workerMx_;
    mutable std::mutex aMx_;
    Assistant::Report report_;
    std::string reportJson_, aError_;
    std::unique_ptr<Yamnet> yamnet_;
    bool yamnetTried_ = false;
    int aStateSent_ = -1;
    double aProgSent_ = -1;

    // interfaccia
    mutable std::mutex mx_;
    std::string uiJson_;  // ultimo stato dell'interfaccia (oggetto JSON)
    std::mutex emitMx_;
    std::function<void(const std::string&)> emit_;
    std::atomic<bool> uiOpen_{false};
    unsigned hostGenSent_ = 0;
    std::atomic<bool> running_{true};
    std::thread timer_;
    std::shared_ptr<UiLink> link_;
};

}  // namespace restauro
