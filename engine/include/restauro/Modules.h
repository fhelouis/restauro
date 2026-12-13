// FCP RESTAURO - i tre stadi della catena (uso interno del motore e dell'assistente).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <atomic>
#include <mutex>
#include <vector>

#include "restauro/Fft.h"
#include "restauro/Restauro.h"

namespace restauro {

// Strumenti autoregressivi comuni (anche all'assistente)
namespace ar {
// Coefficienti a[0..p] (a[0] = 1) dall'autocorrelazione di x (finestra di Hann), Levinson-Durbin.
// work: almeno n + 2(p+1) double. Restituisce false se il segnale e' muto.
bool estimate(const double* x, int n, int p, double* a, double* work);
// Interpolazione LSAR (Janssen): riempie x[s..s+len-1] dato il modello a[0..p]; servono p campioni noti
// prima di s e dopo s+len-1. work: almeno (len+p)*(p+3) + 2*len double.
void interpolate(double* x, int s, int len, const double* a, int p, double* work);
// Residuo in avanti e all'indietro: d[n] = min(|e_f|, |e_b|) per n in [p, n-p); fuori 0. Restituisce la scala
// robusta (1,4826 x mediana di |e_f|). work: almeno n double.
double residual(const double* x, int n, const double* a, int p, double* d, double* work);
}  // namespace ar

// ---------------------------------------------------------------- 1. riparazione nel tempo
class Repair {
public:
    void prepare(double fs, int channels);
    void reset();
    void setParams(const Params& p);
    int latency() const { return N_ + LA_; }
    void process(double* const* ch, int n);  // sul posto, latenza latency()
    bool busy() const { return clipOn_ || clickOn_ || crackOn_ || mouthOn_; }
    // misure (thread audio): campioni riparati e difetti trovati
    long long count(int module) const {
        return module == mClip ? nClip_ : module == mClick ? nClick_ : module == mMouth ? nMouth_ : nCrack_;
    }
    long long repaired(int module) const {
        return module == mClip ? sClip_ : module == mClick ? sClick_ : module == mMouth ? sMouth_ : sCrack_;
    }

    // Analisi per l'assistente: difetti trovati su un blocco intero con le soglie date (nessuna modifica)
    struct Stats { long long clicks = 0, crackles = 0, clipRuns = 0, clipSamples = 0; };

private:
    void frame(long long end);
    void declip(double* x, int n, int f0, int f1);
    void declick(double* x, int n, int f0, int f1, double k, int maxLen, int margin, bool wide, long long& count, long long& samples,
                 bool attack);  // attack: un attacco vero non si tocca, la coda si segue piu' a lungo (crepitio, bocca)

    double fs_ = 48000;
    int nch_ = 0, N_ = 512, LA_ = 512, C_ = 1024, p_ = 24, mask_ = 0;
    std::vector<std::vector<double>> ring_;
    long long cnt_ = 0;
    std::vector<double> x_, d_, a_, a2_, work_;
    std::vector<int> zones_;
    std::vector<int> runs_;
    bool clipOn_ = false, clickOn_ = false, crackOn_ = false, mouthOn_ = false;
    double clipLin_ = 1, clickK_ = 6, crackK_ = 4, mouthK_ = 21;
    int clickMax_ = 72, crackMax_ = 12, mouthMax_ = 96;
    long long nClip_ = 0, nClick_ = 0, nCrack_ = 0, sClip_ = 0, sClick_ = 0, sCrack_ = 0, nMouth_ = 0, sMouth_ = 0;
};

// ---------------------------------------------------------------- 2. de-hum (demodulazione sincrona)
class Hum {
public:
    static constexpr int kMaxHarm = 32;
    void prepare(double fs, int channels);
    void reset();
    void setParams(const Params& p);
    void process(double* const* ch, int n);  // sul posto, latenza 0
    double freq() const { return f0_; }
    double levelDb() const { return levelDb_; }

private:
    double fs_ = 48000, nominal_ = 50, f0_ = 50, amount_ = 1, a_ = 0, tau_ = 0.1;
    int nch_ = 0, harm_ = 8, plls_ = 0, pllBlocks_ = 0;
    bool on_ = false;
    Smoothed g_;
    cplx ph_ = 1, rot_ = 1;
    std::vector<cplx> s1_, s2_;          // canali x armoniche: stima stretta (il ronzio)
    std::vector<cplx> f_;                // canali x armoniche: demodulazione veloce (banda larga intorno all'armonica)
    std::vector<cplx> pm1_, pm_, pmLast_;  // canali x armoniche: memoria media a due poli (aggancio) e valore alla misura prima
    std::vector<double> pw_, w_;         // potenza nella banda larga; peso di sottrazione (0..1) per armonica
    double af_ = 0, ap_ = 0;
    double elapsed_ = 0;               // s dall'avvio della stima             // coefficienti del filtro veloce e di quello dell'aggancio
    bool haveArg_ = false;
    double pow_ = 0, levelDb_ = -240;
    int renorm_ = 0;
};

// ---------------------------------------------------------------- 3. stadio spettrale
class Spectral {
public:
    void prepare(double fs, int channels, const std::vector<double>& weight);
    void reset();
    void setParams(const Params& p);
    int latency() const { return N_ + K_ * H_; }
    int fftSize() const { return N_; }
    // sul posto; vad (facoltativo, n valori): 1 dove nel campione in uscita c'e' voce, per la dinamica
    void process(double* const* ch, int n, double* vad = nullptr);
    bool anyOn() const;

    // profilo del rumore
    void startLearn() { learnReq_.store(1); }
    void stopLearn() { learnReq_.store(2); }
    bool learning() const { return learning_.load(); }
    bool hasProfile() const { return hasProfile_.load(); }
    NoiseProfile profile() const;
    void setProfile(const NoiseProfile& p);

    // misure
    double modDb(int m) const { return m >= 0 && m < kNumModules ? red_[m] : 0; }
    long long events(int m) const { return m >= 0 && m < kNumModules ? ev_[m] : 0; }
    double noiseDb() const { return noiseDb_; }
    double voiceHz() const { return f0Count_ > kF0Min ? std::exp2(f0Low_) : 0.0; }
    double cutHz() const { return on_[mTone] ? cutHz_ : 0.0; }
    double lowsDb() const { return on_[mTone] ? lowsDb_ : 0.0; }
    double highsDb() const { return on_[mTone] ? highsDb_ : 0.0; }
    double bandHz() const { return bandBin_ > 0 ? bandBin_ * fs_ / N_ : 0.0; }

private:
    // caratteristiche di un fotogramma: bande, piattezza, baricentro, livello; voce (SNR in banda, armonicita',
    // intonazione) e respiro
    struct Feat { double low, mid, body, sib, all, flat, cent, level, snr, harm, f0; bool voice, breathy; };
    static constexpr int kF0Min = 30;  // fotogrammi intonati prima di fidarsi dell'intonazione bassa
    void pitch(const double* P, Feat& F);
    void toneCurve();
    void analyse();
    void synthesise();
    void noiseGain(const double* P, double* G);
    void reverbGain(const double* P, double* G);
    void windGain(const double* P, const Feat& F, double* G);
    void takeProfile();

    double fs_ = 48000;
    int nch_ = 0, N_ = 2048, H_ = 512, K_ = 2, B_ = 1025;
    std::vector<double> weight_;
    RealFft fft_;
    std::vector<double> win_, tmp_;
    std::vector<std::vector<double>> in_, acc_, outq_;   // per canale: ultimi N ingressi, somma OLA, uscita pronta
    int inPos_ = 0, qPos_ = 0;
    long long cnt_ = 0, frames_ = 0;
    int liveRun_ = 0;                    // fotogrammi di fila con segnale (non silenzio digitale)
    // anello dei fotogrammi (K+1 + margine): spettri, potenze, guadagni del rumore e del riverbero, caratteristiche
    static constexpr int kRing = 8;
    std::vector<cplx> X_[kRing];       // canali x bin
    std::vector<double> P_[kRing], Gn_[kRing], Gr_[kRing], Gw_[kRing];
    Feat F_[kRing] = {};
    // de-noise
    std::vector<double> Nn_, Sm_, Nmin_, Gprev_, gPrev_, prof_, learnSum_;
    std::vector<double> Lmin_, Near_;    // minimi lunghi (finestre da 1,4 s, ultime kLong + corrente); quota di tempo vicino al minimo
    long long learnFrames_ = 0;
    std::atomic<int> learnReq_{0};
    std::atomic<bool> learning_{false}, hasProfile_{false};
    mutable std::mutex profMx_;
    std::vector<double> pending_;
    std::atomic<bool> pendingNew_{false};
    double profFs_ = 0;
    int profN_ = 0;
    std::vector<float> profDb_;   // copia leggibile dall'interfaccia (sotto profMx_)
    // de-reverb: storia delle potenze smussate
    static constexpr int kHist = 32;
    std::vector<double> hist_[kHist];
    std::vector<double> Ps_;
    int histPos_ = 0;
    // stato dei moduli
    std::vector<double> xi_, vv_;
    double noiseRed_ = 12, noiseThr_ = 1, noiseAlpha_ = 0.98, noiseW_ = 1, verbRed_ = 10, verbTime_ = 0.8;
    double plosSens_ = 0.5, plosRange_ = 12, breathSens_ = 0.5, breathRed_ = 10, essThr_ = 0, essRange_ = 5;
    int plosBin_ = 4, essBin_ = 192;
    bool noiseLearned_ = false;
    bool on_[kNumModules] = {};
    double mixW_[kNumModules] = {};    // 0..1: rampa di accensione di ogni modulo
    // decisioni nel tempo
    double plosBase_ = 0, voiceRef_ = -60, noiseRef_ = -90, gPlos_ = 0, gBreath_ = 0, gEss_ = 0;
    int breathRun_ = 0;
    bool inPlos_ = false, inBreath_ = false, inEss_ = false;
    double red_[kNumModules] = {};
    long long ev_[kNumModules] = {};
    double noiseDb_ = -240;
    std::vector<double> G_;
    // voce per la dinamica: blocco in uscita adesso
    double vadBlock_ = 0;
    // intonazione: autocorrelazione dallo spettro pulito, finestra (per togliere il suo calo con il ritardo)
    std::vector<cplx> ac_;
    std::vector<double> acr_, wac_;
    double f0Low_ = 7.0;               // log2 Hz: intonazione bassa della voce (quantile 15 %)
    long long f0Count_ = 0;
    // TONE
    double toneLows_ = 0.5, toneHighs_ = 0.5, toneBoom_ = 0.25, toneCutHz_ = 80;
    int toneCut_ = 0;
    std::vector<double> LT_, Pl_;      // spettro medio della voce (~4 s) e della voce recente (~1,5 s), per bin
    long long ltCount_ = 0;
    std::vector<double> toneT_, toneDb_, extA_;  // curva voluta e in uso (dB per bin), guadagni dell'estensione
    double cutHz_ = 70, lowsDb_ = 0, highsDb_ = 0, voiceSm_ = 0;
    int bandBin_ = 0, extDk_ = 0;
    // DE-WIND: potenza smussata, pavimento, presenza del vento (0..1)
    double windSens_ = 0.5, windRed_ = 24, windHz_ = 350, windAct_ = 0;
    std::vector<double> Pw_, Ww_;
    // BREATH (in piu')
    bool breathRel_ = false;
    double breathBelow_ = 32, breathFade_ = 40;
};

// ---------------------------------------------------------------- 4. dinamica: LEVEL e PAUSES (anticipo 250 ms)
class Dynamics {
public:
    void prepare(double fs, int channels, const std::vector<double>& weight);
    void reset();
    void setParams(const Params& p);
    int latency() const { return LA_; }
    // sul posto, latenza latency(); vad: voce si'/no del campione che entra (dallo stadio spettrale)
    void process(double* const* ch, const double* vad, int n);
    double levelDb() const { return gLevOut_; }
    double peakDb() const { return -pkOut_; }
    double pauseDb() const { return pauseOut_; }
    double loudLufs() const { return loudOut_; }
    long long pauses() const { return nPause_; }

private:
    double fs_ = 48000;
    int nch_ = 1, LA_ = 12000, mask_ = 0, A_ = 240, D_ = 1440, M_ = 1440;
    std::vector<double> weight_;
    std::vector<std::vector<double>> ring_;        // ingresso ritardato
    std::vector<double> gLev_, red_, vring_;       // per campione: guadagno del livellatore, riduzione dei picchi, voce
    std::vector<Biquad> kf1_, kf2_;                // pesatura K per canale
    std::vector<long long> onsets_;                // inizi della voce nell'anticipo (coda circolare)
    int onHead_ = 0, onTail_ = 0, onMask_ = 0, dqMask_ = 0;
    long long pos_ = 0, lastVoiceOut_ = -(1LL << 40), lastVoiceIn_ = -(1LL << 40);
    // deque dei massimi (riduzione dei picchi su A_ campioni)
    std::vector<long long> dqIdx_;
    std::vector<double> dqVal_;
    int dqHead_ = 0, dqTail_ = 0;
    // tetto di LEVEL: picco d'ingresso per campione e deque dei massimi della riduzione che serve (sul guadagno applicato)
    std::vector<double> pkr_;
    std::vector<long long> cqIdx_;
    std::vector<double> cqVal_;
    int cqHead_ = 0, cqTail_ = 0;
    // stato
    double Ldb_ = -100, Idb_ = -100, nInc_ = 0;  // volume della voce adesso e di tutta la voce (LUFS)
    double msMom_ = 0, ms10_ = 0, ms5_ = 0, Lms_ = -1, Ims_ = -1, gHeld_ = 0, gSm_ = 0, pkEnv_ = 0, duck_ = 0, prevV_ = 0;
    double aMom_ = 0, a10_ = 0, a5_ = 0, aReact_ = 0, aInt_ = 0, aSm_ = 0, aRel_ = 0, aAtt_ = 0;
    // parametri
    bool levelOn_ = false, pauseOn_ = false, gateManual_ = false, targetSet_ = false, detectThr_ = false;
    double speed_ = 0.75, strength_ = 0.5, peaks_ = 0.5, gateDb_ = -45, lufs_ = -23;
    double pauseThr_ = -40, pauseFloor_ = 0.1, pauseMin_ = 0.25, fadeOut_ = 0.15, fadeIn_ = 0.1;
    Smoothed wLev_, wPause_;                       // accensione dei due moduli (rampa)
    // misure
    double gLevOut_ = 0, pkOut_ = 0, pauseOut_ = 0, loudOut_ = -240;
    long long nPause_ = 0;
    bool inPause_ = false;
};

}  // namespace restauro
