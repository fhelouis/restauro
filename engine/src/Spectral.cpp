// FCP RESTAURO - stadio spettrale: DE-PLOSIVE, DE-NOISE, DE-REVERB, BREATH, DE-ESS.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// STFT con finestre di Hann a radice (analisi e sintesi), N = 2048 a 44,1/48 kHz (4096 a 88,2/96), passo N/4:
// senza guadagni l'uscita e' l'ingresso ritardato (ricostruzione perfetta). Tutti i moduli lavorano sullo stesso
// spettro e il loro guadagno si moltiplica; la decisione e' comune a tutti i canali (la potenza media dei canali),
// cosi' l'immagine stereo non si muove. Le decisioni di scoppi, respiri ed esse vedono due fotogrammi avanti.
//
// DE-NOISE: rumore stimato per bin, o imparato (LEARN) o seguito da solo con le statistiche dei minimi
// (Martin 2001: minimo della potenza smussata su ~1,4 s, corretto per lo scarto del minimo). Guadagno MMSE
// log-spettrale (Ephraim e Malah 1985) con SNR a priori "decision directed": il fruscio residuo resta liscio,
// senza il "rumore musicale" della sottrazione spettrale. Reduction e' il guadagno minimo (quanto si scende al
// massimo), Threshold sposta la stima del rumore, Smoothing allunga la memoria e allarga la media fra bin vicini.
// Gli attacchi sono protetti: ogni bin prende il guadagno piu' alto fra il suo fotogramma e quello dopo.
//
// DE-REVERB: la coda della stanza al tempo t e' cio' che c'era D = 50 ms prima, sceso secondo il tempo di
// riverbero T60 (modello di Lebart, Boucher e Denbigh 2001): potenza tarda R = P(t-D) exp(-13,8 D / T60).
// Il guadagno e' una sottrazione di potenza sqrt(1 - R/P), mai sotto -Reduction dB. Sui bassi T60 x1,15, sugli
// alti x0,85, come nelle stanze vere.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "restauro/Modules.h"

namespace restauro {

namespace {
// Integrale esponenziale E1(x), x > 0 (serie sotto 1, frazione razionale sopra)
inline double expint(double x) {
    if (x < 1.0) {
        double s = -0.5772156649015329 - std::log(x), t = 1;
        for (int k = 1; k < 12; ++k) { t *= -x / k; s -= t / k; }
        return s;
    }
    return std::exp(-x) / x * (x * x + 2.334733 * x + 0.250621) / (x * x + 3.330657 * x + 1.681534);
}
inline double dbOf(double p) { return p > 1e-30 ? 10.0 * std::log10(p) : -300.0; }
// statistiche dei minimi
constexpr int kSub = 8, kSubLen = 16;  // minimo su ~1,4 s (a 48 kHz)
// memoria lunga della stima adattiva: minimo sulle ultime kLong finestre da ~1,4 s (~19 s in tutto)
constexpr int kLong = 14;
// fondo vero o valle della voce: quota di tempo con la potenza entro kNearRatio (5 dB) dal minimo; da kNearFull in su
// la correzione dello scarto e' piena
constexpr double kNearRatio = 3.16, kNearFull = 0.05;
constexpr double kLongBias = 1.26;  // +1 dB: vedi sopra
// TONE: equilibrio di una voce naturale, misurato come media per bin (dB) dello spettro medio della voce.
// Basse: da sopra l'intonazione bassa a ~2,2 volte, contro 400 - 1200 Hz. Alte: 4 - 8 kHz contro 1 - 3 kHz.
// Tarati su dieci voci vere ben riprese (rap e cantato, mediane +7,5 e -7,3 dB): li' TONE quasi non corregge.
constexpr double kRefLows = 6.0, kRefHighs = -8.0;
constexpr double kToneMax = 9.0;     // dB: correzione massima di basse e alte a Amount 100 %
}  // namespace

void Spectral::prepare(double fs, int channels, const std::vector<double>& weight) {
    fs_ = fs > 0 ? fs : 48000;
    nch_ = std::max(1, channels);
    weight_ = weight;
    weight_.resize(size_t(nch_), 1.0);
    const int r = fs_ >= 176400 ? 4 : fs_ >= 88200 ? 2 : 1;
    N_ = 2048 * r; H_ = N_ / 4; K_ = 2; B_ = N_ / 2 + 1;
    fft_ = RealFft(N_);
    win_.resize(size_t(N_));
    for (int i = 0; i < N_; ++i) win_[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * i / N_));
    tmp_.assign(size_t(N_), 0.0);
    in_.assign(size_t(nch_), std::vector<double>(size_t(N_), 0.0));
    acc_.assign(size_t(nch_), std::vector<double>(size_t(N_), 0.0));
    outq_.assign(size_t(nch_), std::vector<double>(size_t(H_), 0.0));
    for (int s = 0; s < kRing; ++s) {
        X_[s].assign(size_t(nch_) * size_t(B_), cplx(0, 0));
        P_[s].assign(size_t(B_), 0.0);
        Gn_[s].assign(size_t(B_), 1.0);
        Gr_[s].assign(size_t(B_), 1.0);
        Gw_[s].assign(size_t(B_), 1.0);
    }
    for (auto& h : hist_) h.assign(size_t(B_), 0.0);
    Ps_.assign(size_t(B_), 0.0);
    Pw_.assign(size_t(B_), 0.0);
    Ww_.assign(size_t(B_), 0.0);
    Nn_.assign(size_t(B_), 0.0);
    Sm_.assign(size_t(B_), -1.0);
    Nmin_.assign(size_t(B_) * (kSub + 1), 1e30);   // minimi dei sottoblocchi + minimo corrente
    Lmin_.assign(size_t(B_) * (kLong + 1), 1e30);
    Near_.assign(size_t(B_), 1.0);
    Gprev_.assign(size_t(B_), 1.0);
    gPrev_.assign(size_t(B_), 1.0);
    prof_.assign(size_t(B_), 0.0);
    learnSum_.assign(size_t(B_), 0.0);
    G_.assign(size_t(B_), 1.0);
    xi_.assign(size_t(B_), 0.0);
    vv_.assign(size_t(B_), 0.0);
    ac_.assign(size_t(B_), cplx(0, 0));
    acr_.assign(size_t(N_), 0.0);
    // autocorrelazione della finestra (Hann: radice in analisi, al quadrato nella potenza), normalizzata
    wac_.assign(size_t(N_), 0.0);
    {
        double w0 = 0;
        for (int i = 0; i < N_; ++i) w0 += std::pow(win_[size_t(i)], 4);
        for (int t = 0; t < N_ / 2; ++t) {
            double a = 0;
            for (int i = 0; i + t < N_; ++i) a += win_[size_t(i)] * win_[size_t(i)] * win_[size_t(i + t)] * win_[size_t(i + t)];
            wac_[size_t(t)] = a / w0;
        }
    }
    LT_.assign(size_t(B_), 0.0);
    Pl_.assign(size_t(B_), 0.0);
    toneT_.assign(size_t(B_), 0.0);
    toneDb_.assign(size_t(B_), 0.0);
    extA_.assign(size_t(B_), 0.0);
    {
        std::lock_guard<std::mutex> g(profMx_);
        // un profilo dato prima di prepare (o a un'altra frequenza) si riadatta ai bin nuovi
        if (profFs_ > 0 && profN_ > 0 && !profDb_.empty()) {
            NoiseProfile np; np.fs = profFs_; np.n = profN_; np.db = profDb_;
            pending_.assign(size_t(B_), 0.0);
            for (int k = 0; k < B_; ++k) {
                const double f = double(k) * fs_ / N_, pos = f * np.n / np.fs;
                const int k0 = std::min(int(pos), int(np.db.size()) - 1), k1 = std::min(k0 + 1, int(np.db.size()) - 1);
                const double fr = std::clamp(pos - k0, 0.0, 1.0);
                const double db = np.db[size_t(k0)] * (1 - fr) + np.db[size_t(k1)] * fr;
                pending_[size_t(k)] = std::pow(10.0, db / 10.0);
            }
            pendingNew_.store(true);
        }
    }
    reset();
}

void Spectral::reset() {
    // tutto lo stato che dipende dall'audio passato: le DAW fanno girare il plugin prima del render e poi chiamano
    // reset, che deve ripartire esattamente come un'istanza nuova (stima del rumore e fotogrammi in attesa compresi)
    for (int s = 0; s < kRing; ++s) {
        std::fill(X_[s].begin(), X_[s].end(), cplx(0, 0));
        std::fill(P_[s].begin(), P_[s].end(), 0.0);
        std::fill(Gn_[s].begin(), Gn_[s].end(), 1.0);
        std::fill(Gr_[s].begin(), Gr_[s].end(), 1.0);
        std::fill(Gw_[s].begin(), Gw_[s].end(), 1.0);
    }
    std::fill(Nn_.begin(), Nn_.end(), 0.0);
    std::fill(G_.begin(), G_.end(), 1.0);
    std::fill(xi_.begin(), xi_.end(), 0.0);
    std::fill(vv_.begin(), vv_.end(), 0.0);
    noiseDb_ = -240;
    for (auto& v : in_) std::fill(v.begin(), v.end(), 0.0);
    for (auto& v : acc_) std::fill(v.begin(), v.end(), 0.0);
    for (auto& v : outq_) std::fill(v.begin(), v.end(), 0.0);
    for (auto& h : hist_) std::fill(h.begin(), h.end(), 0.0);
    std::fill(Ps_.begin(), Ps_.end(), 0.0);
    std::fill(Pw_.begin(), Pw_.end(), 0.0);
    std::fill(Ww_.begin(), Ww_.end(), 0.0);
    windAct_ = 0;
    std::fill(Sm_.begin(), Sm_.end(), -1.0);
    std::fill(Nmin_.begin(), Nmin_.end(), 1e30);
    std::fill(Lmin_.begin(), Lmin_.end(), 1e30);
    std::fill(Near_.begin(), Near_.end(), 1.0);
    std::fill(Gprev_.begin(), Gprev_.end(), 1.0);
    std::fill(gPrev_.begin(), gPrev_.end(), 1.0);
    inPos_ = qPos_ = histPos_ = 0;
    cnt_ = frames_ = 0;
    liveRun_ = 0;
    plosBase_ = -120; voiceRef_ = -60; noiseRef_ = -100;
    vadBlock_ = 0;
    f0Low_ = 7.0; f0Count_ = 0;
    std::fill(LT_.begin(), LT_.end(), 0.0);
    std::fill(Pl_.begin(), Pl_.end(), 0.0);
    std::fill(toneT_.begin(), toneT_.end(), 0.0);
    std::fill(toneDb_.begin(), toneDb_.end(), 0.0);
    std::fill(extA_.begin(), extA_.end(), 0.0);
    ltCount_ = 0;
    cutHz_ = 70; lowsDb_ = highsDb_ = 0; voiceSm_ = 0;
    bandBin_ = 0; extDk_ = 0;
    gPlos_ = gBreath_ = gEss_ = 0;
    breathRun_ = 0;
    inPlos_ = inBreath_ = inEss_ = false;
    for (int m = 0; m < kNumModules; ++m) { mixW_[m] = on_[m] ? 1.0 : 0.0; red_[m] = 0; }
}

void Spectral::setParams(const Params& p) {
    on_[mPlosive] = p[pPlosOn] > 0.5;
    on_[mNoise] = p[pNoiseOn] > 0.5;
    on_[mReverb] = p[pVerbOn] > 0.5;
    on_[mBreath] = p[pBreathOn] > 0.5;
    on_[mEss] = p[pEssOn] > 0.5;
    on_[mTone] = p[pToneOn] > 0.5;
    on_[mWind] = p[pWindOn] > 0.5;
    windSens_ = p[pWindSens] / 100.0;
    windRed_ = p[pWindRed];
    windHz_ = p[pWindFreq];
    toneLows_ = p[pToneLows] / 100.0;
    toneHighs_ = p[pToneHighs] / 100.0;
    toneBoom_ = p[pToneBoom] / 100.0;
    toneCut_ = std::clamp(int(std::lround(p[pToneCut])), 0, 2);
    toneCutHz_ = p[pToneCutFreq];
    breathRel_ = p[pBreathMode] > 0.5;
    breathBelow_ = p[pBreathBelow];
    breathFade_ = p[pBreathFade];
    noiseRed_ = p[pNoiseRed];
    noiseThr_ = std::pow(10.0, p[pNoiseThresh] / 10.0);
    const double sm = p[pNoiseSmooth] / 100.0;
    noiseAlpha_ = 0.92 + 0.07 * sm;
    noiseW_ = sm;
    noiseLearned_ = p[pNoiseMode] > 0.5;
    verbRed_ = p[pVerbRed];
    verbTime_ = std::max(0.05, p[pVerbTime]);
    plosSens_ = p[pPlosSens] / 100.0;
    plosRange_ = p[pPlosRange];
    plosBin_ = std::clamp(int(std::lround(p[pPlosFreq] * N_ / fs_)), 1, B_ - 1);
    breathSens_ = p[pBreathSens] / 100.0;
    breathRed_ = p[pBreathRed];
    essThr_ = p[pEssThresh];
    essRange_ = p[pEssRange];
    essBin_ = std::clamp(int(std::lround(p[pEssSplit] * N_ / fs_)), 2, B_ - 2);
}

bool Spectral::anyOn() const {
    for (int m : {mPlosive, mNoise, mReverb, mBreath, mEss, mTone, mWind}) if (on_[m] || mixW_[m] > 0) return true;
    return false;
}

NoiseProfile Spectral::profile() const {
    std::lock_guard<std::mutex> g(profMx_);
    NoiseProfile np;
    np.fs = profFs_; np.n = profN_; np.db = profDb_;
    return np;
}

void Spectral::setProfile(const NoiseProfile& p) {
    std::lock_guard<std::mutex> g(profMx_);
    if (!p.valid()) {  // profilo vuoto: si torna senza profilo (DE-NOISE adattivo finche' non se ne impara un altro)
        profFs_ = 0; profN_ = 0; profDb_.clear();
        pending_.clear();
        pendingNew_.store(false);
        hasProfile_.store(false);
        return;
    }
    profFs_ = p.fs; profN_ = p.n; profDb_ = p.db;
    if (B_ <= 0) return;
    std::vector<double> v(static_cast<size_t>(B_), 0.0);
    for (int k = 0; k < B_; ++k) {
        const double f = double(k) * fs_ / N_, pos = f * p.n / p.fs;
        const int k0 = std::min(int(pos), int(p.db.size()) - 1), k1 = std::min(k0 + 1, int(p.db.size()) - 1);
        const double fr = std::clamp(pos - k0, 0.0, 1.0);
        v[size_t(k)] = std::pow(10.0, (p.db[size_t(k0)] * (1 - fr) + p.db[size_t(k1)] * fr) / 10.0);
    }
    pending_.swap(v);
    pendingNew_.store(true);
}

void Spectral::takeProfile() {
    // dal thread audio: senza bloccare (se l'interfaccia tiene il lucchetto si riprova al fotogramma dopo)
    if (pendingNew_.load()) {
        std::unique_lock<std::mutex> g(profMx_, std::try_to_lock);
        if (g.owns_lock() && pending_.size() == size_t(B_)) {
            std::copy(pending_.begin(), pending_.end(), prof_.begin());
            pendingNew_.store(false);
            hasProfile_.store(true);
        }
    }
    const int req = learnReq_.exchange(0);
    if (req == 1) {
        std::fill(learnSum_.begin(), learnSum_.end(), 0.0);
        learnFrames_ = 0;
        learning_.store(true);
    } else if (req == 2 && learning_.load()) {
        learning_.store(false);
        if (learnFrames_ >= 8) {
            for (int k = 0; k < B_; ++k) prof_[size_t(k)] = learnSum_[size_t(k)] / double(learnFrames_);
            hasProfile_.store(true);
            std::unique_lock<std::mutex> g(profMx_, std::try_to_lock);
            if (g.owns_lock()) {
                profFs_ = fs_; profN_ = N_;
                profDb_.resize(size_t(B_));
                for (int k = 0; k < B_; ++k) profDb_[size_t(k)] = float(dbOf(prof_[size_t(k)]));
            } else {
                learnReq_.store(3);  // copia per l'interfaccia al fotogramma dopo
            }
        }
    } else if (req == 3) {
        std::unique_lock<std::mutex> g(profMx_, std::try_to_lock);
        if (g.owns_lock()) {
            profFs_ = fs_; profN_ = N_;
            profDb_.resize(size_t(B_));
            for (int k = 0; k < B_; ++k) profDb_[size_t(k)] = float(dbOf(prof_[size_t(k)]));
        } else {
            learnReq_.store(3);
        }
    }
}

void Spectral::process(double* const* ch, int n, double* vad) {
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < nch_; ++c) {
            in_[size_t(c)][size_t(inPos_)] = ch[c][i];
            ch[c][i] = outq_[size_t(c)][size_t(qPos_)];
        }
        if (vad) vad[i] = vadBlock_;
        if (++inPos_ >= N_) inPos_ = 0;
        ++qPos_;
        if (++cnt_ % H_ == 0) {
            analyse();
            synthesise();
            qPos_ = 0;
        }
    }
}

// ---------------------------------------------------------------- analisi del fotogramma piu' nuovo
void Spectral::analyse() {
    takeProfile();
    const int s = int(frames_ % kRing);
    double wsum = 0;
    for (int c = 0; c < nch_; ++c) wsum += weight_[size_t(c)];
    if (wsum <= 0) wsum = 1;
    std::vector<double>& P = P_[s];
    std::fill(P.begin(), P.end(), 0.0);
    const double norm = 2.0 / N_;  // potenza per bin: il rumore bianco di potenza s^2 vale s^2 in ogni bin
    for (int c = 0; c < nch_; ++c) {
        const std::vector<double>& x = in_[size_t(c)];
        for (int j = 0; j < N_; ++j) tmp_[size_t(j)] = x[size_t((inPos_ + j) % N_)] * win_[size_t(j)];
        cplx* X = &X_[s][size_t(c) * size_t(B_)];
        fft_.forward(tmp_.data(), X);
        const double w = weight_[size_t(c)] / wsum;
        if (w > 0)
            for (int k = 0; k < B_; ++k) P[size_t(k)] += w * norm * std::norm(X[k]);
    }
    // caratteristiche
    const double bin = fs_ / N_;
    auto kb = [&](double f) { return std::clamp(int(std::lround(f / bin)), 1, B_ - 1); };
    auto sum = [&](int a, int b) { double t = 0; for (int k = a; k <= b; ++k) t += P[size_t(k)]; return t; };
    Feat& F = F_[s];
    const int k16 = kb(std::min(16000.0, 0.48 * fs_));
    F.low = sum(1, plosBin_);
    F.mid = sum(kb(300), kb(3000));
    F.body = sum(kb(200), kb(3000));
    F.sib = sum(essBin_, k16);
    F.all = sum(kb(60), k16);
    {
        const int a = kb(500), b = kb(6000);
        double lg = 0, ar = 0;
        for (int k = a; k <= b; ++k) { lg += std::log(P[size_t(k)] + 1e-30); ar += P[size_t(k)]; }
        const int nb = b - a + 1;
        F.flat = ar > 1e-30 ? std::exp(lg / nb) / (ar / nb) : 0;
        double num = 0, den = 0;
        for (int k = kb(100); k <= kb(std::min(12000.0, 0.45 * fs_)); ++k) { num += k * bin * P[size_t(k)]; den += P[size_t(k)]; }
        F.cent = den > 0 ? num / den : 0;
    }
    F.level = dbOf(F.all * norm);
    // de-noise (la stima del rumore segue sempre, cosi' accendere il modulo e' immediato)
    noiseGain(P.data(), Gn_[s].data());
    if (learning_.load()) {
        for (int k = 0; k < B_; ++k) learnSum_[size_t(k)] += P[size_t(k)];
        ++learnFrames_;
    }
    reverbGain(P.data(), Gr_[s].data());
    // voce: SNR nella banda del parlato rispetto al rumore stimato, armonicita' e intonazione
    {
        double sp = 0, sn = 0;
        for (int k = kb(150); k <= kb(std::min(5000.0, 0.45 * fs_)); ++k) { sp += P[size_t(k)]; sn += Nn_[size_t(k)]; }
        F.snr = sn > 1e-30 ? dbOf(sp) - dbOf(sn) : (sp > 1e-20 ? 60.0 : 0.0);
    }
    pitch(P.data(), F);
    // respiro: piatto, debole rispetto alla voce, sopra il rumore, centro fra 0,7 e 4,5 kHz (come in BREATH)
    {
        const double margin = 14 - 10 * breathSens_, flatThr = 0.45 - 0.3 * breathSens_;
        F.breathy = F.level < voiceRef_ - margin && F.level > noiseRef_ + 6 && F.flat > flatThr && F.cent > 700 && F.cent < 4500;
    }
    F.voice = !F.breathy && F.snr > 8 && (F.harm > 0.4 || F.snr > 18);
    windGain(P.data(), F, Gw_[s].data());
    // intonazione bassa della voce (quantile 15 % in ottave): segue piano, una nota sbagliata non la sposta
    if (F.voice && F.harm > 0.5 && F.f0 > 0) {
        const double lf = std::log2(F.f0);
        if (f0Count_ == 0) f0Low_ = lf;
        f0Low_ += 0.04 * (lf < f0Low_ ? -0.85 : 0.15);
        ++f0Count_;
    }
    // spettri medi della voce (TONE): ~4 s e ~1,5 s, solo i fotogrammi con voce
    if (F.voice) {
        const double a = std::max(1.0 / (ltCount_ + 1), H_ / (4.0 * fs_)), b = std::max(1.0 / (ltCount_ + 1), H_ / (1.5 * fs_));
        for (int k = 0; k < B_; ++k) {
            LT_[size_t(k)] += a * (P[size_t(k)] - LT_[size_t(k)]);
            Pl_[size_t(k)] += b * (P[size_t(k)] - Pl_[size_t(k)]);
        }
        ++ltCount_;
    }
    ++frames_;
}

// intonazione col pettine armonico sullo spettro pulito (ampiezze sopra il rumore, sotto 4 kHz): per ogni candidata
// fra 60 e 450 Hz, energia sulle armoniche meno quella a meta' strada fra le armoniche. L'ottava sotto la vera perde
// (le armoniche vere cadono proprio a meta' strada), quella sopra prende meta' delle armoniche. Armonicita' =
// (sulle - fra) / (sulle + fra): ~0 per un rumore, 0,5 - 0,9 per una voce intonata.
void Spectral::pitch(const double* P, Feat& F) {
    F.harm = 0; F.f0 = 0;
    const double bin = fs_ / N_;
    const int kTop = std::min(B_ - 2, int(4000 / bin));
    double tot = 0;
    for (int k = 0; k < B_; ++k) {
        const double v = k >= 1 && k <= kTop ? std::sqrt(std::max(P[k] - 2.0 * Nn_[size_t(k)], 0.0)) : 0.0;
        acr_[size_t(k)] = v;
        tot += v;
    }
    if (tot <= 1e-15) return;
    auto at = [&](double f) {
        const double pos = f / bin;
        const int k = int(pos);
        if (k < 1 || k >= kTop) return 0.0;
        const double fr = pos - k;
        return acr_[size_t(k)] * (1 - fr) + acr_[size_t(k + 1)] * fr;
    };
    auto score = [&](double f0, double* ratio) {
        const int nh = std::max(2, std::min(10, int(4000 / f0)));
        double on = 0, off = 0;
        for (int h = 1; h <= nh; ++h) { on += at(h * f0); off += at((h - 0.5) * f0); }
        if (ratio) *ratio = on + off > 1e-15 ? (on - off) / (on + off) : 0.0;
        return (on - off) / std::sqrt(double(nh));
    };
    constexpr int kSteps = 72;  // 60 - 450 Hz a passi di 1/24 d'ottava (~2,9 ottave)
    double best = -1e30, fb = 0;
    double sc[kSteps];
    for (int i = 0; i < kSteps; ++i) {
        const double f = 60.0 * std::exp2(i / 24.0);
        sc[i] = score(f, nullptr);
        if (sc[i] > best) { best = sc[i]; fb = i; }
    }
    if (best <= 0) return;
    const int ib = int(fb);
    double d = 0;
    if (ib > 0 && ib < kSteps - 1) {
        const double den = sc[ib - 1] - 2 * sc[ib] + sc[ib + 1];
        if (std::fabs(den) > 1e-30) d = std::clamp(0.5 * (sc[ib - 1] - sc[ib + 1]) / den, -0.5, 0.5);
    }
    const double f0 = 60.0 * std::exp2((ib + d) / 24.0);
    double ratio = 0;
    score(f0, &ratio);
    F.harm = std::max(0.0, ratio);
    F.f0 = f0;
}

// curva di TONE (dB per bin), ricalcolata ogni 8 fotogrammi: basse (recupero o rimbombo), alte, risonanze; la banda
// tagliata (MP3, telefono) si trova qui e decide l'estensione delle alte
void Spectral::toneCurve() {
    const double bin = fs_ / N_;
    auto kb = [&](double f) { return std::clamp(int(std::lround(f / bin)), 1, B_ - 1); };
    auto mdb = [&](const std::vector<double>& v, double a, double b) {
        const int ka = kb(a), kz = std::max(ka, kb(b));
        double t = 0;
        for (int k = ka; k <= kz; ++k) t += dbOf(v[size_t(k)] * 2.0 / N_);
        return t / (kz - ka + 1);
    };
    const double f0L = f0Count_ > kF0Min ? std::exp2(f0Low_) : 0.0;
    // low cut: 0,7 volte l'intonazione bassa (la fondamentale resta intera), fra 50 e 160 Hz
    const double fc = toneCut_ == 0 ? (f0L > 0 ? std::clamp(0.7 * f0L, 50.0, 160.0) : 70.0) : toneCut_ == 1 ? toneCutHz_ : 0.0;
    std::fill(toneT_.begin(), toneT_.end(), 0.0);
    lowsDb_ = highsDb_ = 0;
    if (ltCount_ >= 40) {
        // banda tagliata: spettro medio liscio; la voce arriva fino a kTop (45 dB sotto il massimo fra 1 e 3 kHz) e
        // poi cade di 20 dB in meno di un sesto d'ottava: e' un taglio (MP3 a 16 kHz, telefono a 3,4 kHz)
        if (ltCount_ >= 200 && (frames_ % 32) < 8) {
            auto sm = [&](int k) {
                const int w = std::max(1, int(k * 0.02));
                double t = 0; int c = 0;
                for (int j = std::max(1, k - w); j <= std::min(B_ - 1, k + w); ++j) { t += LT_[size_t(j)]; ++c; }
                return dbOf(t / c);
            };
            double ref = -300;
            for (int k = kb(1000); k <= kb(3000); ++k) ref = std::max(ref, sm(k));
            int top = 0;
            for (int k = kb(std::min(0.47 * fs_, 22000.0)); k >= kb(2500); --k)
                if (sm(k) > ref - 45) { top = k; break; }
            const int up = std::min(B_ - 1, int(top * 1.15) + 1);
            // (sopra 14 kHz la banda e' piena quanto basta: si estende solo un taglio udibile)
            bandBin_ = top > 0 && top < kb(std::min(14000.0, 0.43 * fs_)) && sm(top) - sm(up) > 20 ? top : 0;
        }
        const double top = bandBin_ > 0 ? bandBin_ * bin : 0.45 * fs_;
        // basse: sotto l'equilibrio naturale si recuperano (Recover Lows), sopra si tolgono (Tame Boom)
        const double la = std::max(80.0, f0L > 0 ? 0.9 * f0L : 100.0), lz = std::max(250.0, f0L > 0 ? 2.2 * f0L : 250.0);
        const double dl = mdb(LT_, la, lz) - mdb(LT_, 400, 1200) - kRefLows;
        lowsDb_ = dl < 0 ? std::min(-dl, kToneMax) * toneLows_ : -std::min(dl, kToneMax) * toneBoom_;
        // alte: solo dove la voce c'e' davvero (non si alza il rumore: al massimo fino a 10 dB sotto la voce)
        if (top >= 6000) {
            const double hz = std::min(8000.0, 0.95 * top);
            const double dh = mdb(LT_, 4000, hz) - mdb(LT_, 1000, 3000) - kRefHighs;
            const double snr = mdb(LT_, 4000, hz) - mdb(Nn_, 4000, hz);
            highsDb_ = dh < 0 ? std::min(std::min(-dh, kToneMax) * toneHighs_, std::max(0.0, snr - 10)) : 0.0;
        }
        const double f1 = std::max(200.0, f0L > 0 ? 1.6 * f0L : 200.0), f2 = std::max(500.0, 2.5 * f1);
        for (int k = 1; k < B_; ++k) {
            const double f = k * bin;
            double wl = f <= f1 ? 1.0 : f >= f2 ? 0.0 : 0.5 + 0.5 * std::cos(kPi * std::log(f / f1) / std::log(f2 / f1));
            const double fl = f0L > 0 ? 0.75 * f0L : 75.0;
            if (lowsDb_ > 0 && f < fl) wl *= (f / fl) * (f / fl);  // sotto la voce non si alza (rombo)
            const double wh = f <= 2500 ? 0.0 : f >= 6000 ? 1.0 : 0.5 - 0.5 * std::cos(kPi * std::log(f / 2500) / std::log(6000.0 / 2500));
            toneT_[size_t(k)] = lowsDb_ * wl + highsDb_ * wh;
        }
        // risonanze rimbombanti (60 - 600 Hz): picchi stretti che restano nello spettro della voce recente piu' di
        // 6 dB sopra il loro intorno di un terzo d'ottava (una stanza piccola, un tavolo, una cassa)
        if (toneBoom_ > 0) {
            const int ka = kb(60), kz = kb(600);
            for (int k = ka; k <= kz; ++k) {
                const int ww = std::max(2, int(k * 0.26)), wn = std::max(1, int(k * 0.03));
                double tw = 0, tn = 0; int cw = 0, cn = 0;
                for (int j = std::max(1, k - ww); j <= std::min(B_ - 1, k + ww); ++j) { tw += dbOf(Pl_[size_t(j)]); ++cw; }
                for (int j = std::max(1, k - wn); j <= std::min(B_ - 1, k + wn); ++j) { tn += dbOf(Pl_[size_t(j)]); ++cn; }
                const double ex = tn / cn - tw / cw - 6.0;
                if (ex > 0) toneT_[size_t(k)] -= std::min(12.0, ex * 2.0 * toneBoom_);
            }
        }
    }
    // low cut a 18 dB/ottava (modulo di un Butterworth del terzo ordine), frequenza che si muove piano
    cutHz_ += 0.2 * (fc - cutHz_);
    if (fc <= 0 && cutHz_ < 1) cutHz_ = 0;
    if (cutHz_ > 1)
        for (int k = 0; k < B_; ++k) {
            const double f = std::max(k * bin, 0.5 * bin);
            toneT_[size_t(k)] += -10 * std::log10(1 + std::pow(cutHz_ / f, 6));
        }
    // estensione delle alte sopra il taglio: la banda dell'ottava sotto si copia in su di dK bin (multiplo di 4: con
    // passo N/4 la fase resta coerente fra un fotogramma e l'altro), scendendo di 6 dB per ottava come una voce vera
    std::fill(extA_.begin(), extA_.end(), 0.0);
    extDk_ = 0;
    if (bandBin_ > 0 && toneHighs_ > 0) {
        const int kc = bandBin_;
        int dk = std::max(4, (kc / 2) / 4 * 4);
        extDk_ = dk;
        const int kz = std::min(B_ - 2, kb(std::min(0.45 * fs_, 20000.0)));
        for (int k = kc + 1; k <= kz; ++k) {
            const double oct = std::log2(double(k) / kc);
            const double fadeIn = std::min(1.0, oct / 0.08), fadeOut = std::min(1.0, double(kz - k) / std::max(1, kz / 40));
            extA_[size_t(k)] = 0.7 * toneHighs_ * std::pow(10.0, -6.0 * oct / 20.0) * fadeIn * fadeOut;
        }
        highsDb_ = std::max(highsDb_, 20 * std::log10(1 + 0.7 * toneHighs_));
    }
}

void Spectral::noiseGain(const double* P, double* G) {
    // statistiche dei minimi: potenza smussata, minimo su kSub sottoblocchi di kSubLen fotogrammi
    const bool push = (frames_ % kSubLen) == kSubLen - 1;
    const int sub = int((frames_ / kSubLen) % kSub);
    const bool pushLong = (frames_ % (kSub * kSubLen)) == kSub * kSubLen - 1;
    const int subLong = int((frames_ / (kSub * kSubLen)) % kLong);
    const double bias = 5.47;  // misurato: rumore bianco a -40 dBFS stimato a -40,0
    double ntot = 0;
    const bool useProf = noiseLearned_ && hasProfile_.load();
    // fotogrammi validi per i minimi: dopo una finestra intera di segnale (quelli a cavallo del silenzio digitale,
    // all'avvio o dopo un taglio, hanno potenza bassa per meta' finestra vuota e falserebbero il fondo)
    {
        double tot = 0;
        for (int k = 0; k < B_; ++k) tot += P[k];
        liveRun_ = tot > 1e-18 ? std::min(liveRun_ + 1, 1 << 20) : 0;
    }
    const bool full = liveRun_ > N_ / H_;
    for (int k = 0; k < B_; ++k) {
        // smussamento corto (circa 3 fotogrammi): nelle pause brevi fra le parole la potenza scende subito verso il
        // fondo; il minimo su 1,4 s e la correzione dello scarto tengono la stima stabile
        double& sm = Sm_[size_t(k)];
        sm = sm < 0 ? P[k] : 0.7 * sm + 0.3 * P[k];
        double* mn = &Nmin_[size_t(k) * (kSub + 1)];
        // il silenzio digitale (avvio, tagli, gate) non e' un fondo di rumore: non entra nei minimi, altrimenti la
        // memoria lunga terrebbe la stima a zero per ~19 s
        const bool live = full && sm > 1e-20;
        if (live) mn[kSub] = std::min(mn[kSub], sm);
        double m = mn[kSub];
        for (int u = 0; u < kSub; ++u) m = std::min(m, mn[u]);
        // memoria lunga: il minimo di ogni finestra da 1,4 s resta per ~19 s; si usa il piu' basso dei due. Se la
        // voce copre il fondo per qualche secondo (rap, riverbero) la stima non sale fino alla voce: sbagliare per
        // difetto toglie un po' meno rumore, sbagliare per eccesso scaverebbe la voce
        // (il minimo su ~19 s del rumore puro sta ~1 dB sotto quello su 1,4 s: piu' campioni, valori estremi piu'
        // bassi; la sua correzione e' piu' alta, kLongBias, cosi' le due stime coincidono sul rumore puro)
        double* lm = &Lmin_[size_t(k) * (kLong + 1)];
        if (live) lm[kLong] = std::min(lm[kLong], sm);
        double ml = 1e30;
        for (int u = 0; u < kLong; ++u) ml = std::min(ml, lm[u]);
        m = std::min(m, ml * kLongBias);
        if (pushLong) { lm[subLong] = lm[kLong]; lm[kLong] = 1e30; }
        if (push) { mn[sub] = mn[kSub]; mn[kSub] = 1e30; }
        // correzione dello scarto: 5,47 vale quando il minimo e' un fondo vero (rumore puro, o le pause del parlato), che
        // la potenza tocca spesso. Se lo tocca di rado (sotto il 10 % del tempo entro 5 dB) il minimo e' una valle della
        // voce, il rumore sta sotto, e la correzione scende fino a 1
        double& nr = Near_[size_t(k)];
        if (live) nr += ((sm < kNearRatio * m ? 1.0 : 0.0) - nr) / (kSub * kSubLen);
        const double bk = std::pow(bias, std::clamp(nr / kNearFull, 0.0, 1.0));
        const double nk = useProf ? prof_[size_t(k)] : m * bk;
        Nn_[size_t(k)] = nk;
        ntot += nk;
    }
    noiseDb_ = dbOf(ntot * 2.0 / N_);
    noiseRef_ = noiseDb_;
    if (!on_[mNoise] && mixW_[mNoise] <= 0) { std::fill(G, G + B_, 1.0); return; }
    const double gmin = std::pow(10.0, -noiseRed_ / 20.0), al = noiseAlpha_;
    // OM-LSA (Cohen 2001): guadagno log-spettrale se nel bin c'e' segnale, il pavimento (Reduction) se c'e' solo
    // rumore, pesati con la probabilita' che ci sia segnale. La probabilita' a priori che non ci sia viene dall'SNR
    // medio dei bin vicini (sotto -10 dB: solo rumore, sopra -5 dB: segnale). Cosi' nelle pause il rumore scende
    // davvero di Reduction, e dentro la voce resta il guadagno morbido che non fa "rumore musicale".
    std::vector<double>& xiA = xi_;
    std::vector<double>& vA = vv_;
    for (int k = 0; k < B_; ++k) {
        const double gam = std::min(1e5, P[k] / (Nn_[size_t(k)] * noiseThr_ + 1e-30));
        double xi = al * Gprev_[size_t(k)] * Gprev_[size_t(k)] * gPrev_[size_t(k)] + (1 - al) * std::max(gam - 1.0, 0.0);
        xi = std::max(xi, 1e-3);
        const double v = xi / (1 + xi) * gam;
        double g = xi / (1 + xi);
        if (v < 12) g *= std::exp(0.5 * expint(std::max(v, 1e-8)));
        g = std::min(g, 1.0);
        gPrev_[size_t(k)] = gam;
        Gprev_[size_t(k)] = g;
        xiA[size_t(k)] = xi;
        vA[size_t(k)] = v;
        tmp_[size_t(k)] = g;
    }
    for (int k = 0; k < B_; ++k) {
        double z = 0;
        int c = 0;
        for (int j = std::max(0, k - 3); j <= std::min(B_ - 1, k + 3); ++j) { z += xiA[size_t(j)]; ++c; }
        z /= c;
        const double pl = z <= 0.1 ? 0.0 : z >= 0.3162 ? 1.0 : std::log(z / 0.1) / std::log(3.162);
        const double q = std::min(0.95, 1.0 - pl);
        const double xi = xiA[size_t(k)], v = vA[size_t(k)];
        const double pres = 1.0 / (1.0 + q / (1 - q) * (1 + xi) * std::exp(-std::min(v, 50.0)));
        tmp_[size_t(k)] = std::max(std::pow(tmp_[size_t(k)], pres) * std::pow(gmin, 1.0 - pres), gmin);
    }
    // media fra bin vicini (in dB, cosi' qualche picco di rumore non alza il pavimento), larga in proporzione alla
    // frequenza: fino a ~1/10 di ottava con Smoothing 100 %
    for (int k = 0; k < B_; ++k) tmp_[size_t(k)] = std::log(tmp_[size_t(k)]);
    for (int k = 0; k < B_; ++k) {
        const int w = std::min(12, int(noiseW_ * k * 0.035));
        if (w <= 0) { G[k] = std::exp(tmp_[size_t(k)]); continue; }
        double s = 0;
        int c = 0;
        for (int j = std::max(0, k - w); j <= std::min(B_ - 1, k + w); ++j) { s += tmp_[size_t(j)]; ++c; }
        G[k] = std::exp(s / c);
    }
}

void Spectral::reverbGain(const double* P, double* G) {
    // potenza smussata nel tempo e fra bin vicini: la coda di una stanza e' come un rumore, bin per bin oscilla molto
    // e il rapporto fra due istanti, senza media, darebbe guadagni a caso
    for (int k = 0; k < B_; ++k) {
        const int w = std::max(2, int(k * 0.03));
        double s = 0;
        int c = 0;
        for (int j = std::max(0, k - w); j <= std::min(B_ - 1, k + w); ++j) { s += P[j]; ++c; }
        Ps_[size_t(k)] = 0.5 * Ps_[size_t(k)] + 0.5 * s / c;
    }
    std::copy(Ps_.begin(), Ps_.end(), hist_[histPos_].begin());
    const int D = std::clamp(int(std::lround(0.05 * fs_ / H_)), 1, kHist - 1);
    const std::vector<double>& old = hist_[(histPos_ - D + kHist) % kHist];
    const std::vector<double>& older = hist_[(histPos_ - std::min(2 * D, kHist - 1) + kHist) % kHist];
    histPos_ = (histPos_ + 1) % kHist;
    if (!on_[mReverb] && mixW_[mReverb] <= 0) { std::fill(G, G + B_, 1.0); return; }
    const double dt = double(D) * H_ / fs_, gmin = std::pow(10.0, -verbRed_ / 20.0), bin = fs_ / N_;
    for (int k = 0; k < B_; ++k) {
        const double f = k * bin;
        const double sc = f < 500 ? 1.15 : f > 4000 ? 0.85 : 1.15 - 0.3 * (f - 500) / 3500;
        const double coef = std::exp(-13.8155 * dt / (verbTime_ * sc));
        const double R = coef * old[size_t(k)];
        const double g2 = 1.0 - 2.0 * R / std::max(Ps_[size_t(k)], 1e-30);
        tmp_[size_t(k)] = std::max(std::sqrt(std::max(g2, 0.0)), gmin);
    }
    // una nota tenuta non e' una coda: 50 ms prima c'era la nota stessa. Dove la banda (ne' su 50 ne' su 100 ms) non sta calando come la stanza, quello
    // che domina (le armoniche) resta quasi intero e si toglie solo quello che sta sotto
    {
        const double keep = 0.95, span = 13.8155 * dt / verbTime_;
        double a = 0, b = 0, c = 0;
        int lo = 0, hi = -1;
        for (int k = 0; k < B_; ++k) {
            const int w = std::max(4, int(k * 0.1)), l = std::max(0, k - w), h = std::min(B_ - 1, k + w);
            while (hi < h) { ++hi; a += Ps_[size_t(hi)]; b += old[size_t(hi)]; c += older[size_t(hi)]; }
            while (lo < l) { a -= Ps_[size_t(lo)]; b -= old[size_t(lo)]; c -= older[size_t(lo)]; ++lo; }
            const double still = std::clamp((1.0 + std::log(std::max(a, 1e-30) / std::max({b, c, 1e-30})) / span - 0.6) / 0.4, 0.0, 1.0);
            if (still <= 0) continue;
            const double over = 10 * std::log10(std::max(Ps_[size_t(k)], 1e-30) * (h - l + 1) / std::max(a, 1e-30));  // dB sopra la media della banda
            const double s = still * still * (3 - 2 * still) * std::clamp((over + 4) / 6.0, 0.0, 1.0);
            double& g = tmp_[size_t(k)];
            g += (std::max(g, keep) - g) * s;
        }
    }
    for (int k = 0; k < B_; ++k) {
        const int w = std::min(8, int(k * 0.02));
        double s = 0;
        int c = 0;
        for (int j = std::max(0, k - w); j <= std::min(B_ - 1, k + w); ++j) { s += tmp_[size_t(j)]; ++c; }
        G[k] = s / c;
    }
}

// vento sul microfono: rumore largo e senza armoniche, concentrato sotto 100 Hz e in discesa di ~12 dB per ottava, che
// va e viene con le folate. Fra un'armonica e l'altra della voce si vede il suo pavimento: si prende la seconda potenza
// piu' bassa di 7 bin vicini (164 Hz), con la discesa raddrizzata (P f^2), e non si lascia mai risalire molto verso l'alto
// (le vocali gravi e fitte non passano per vento). Poi una sottrazione di potenza, piu' decisa nelle pause e sotto
// l'intonazione della voce, dove non c'e' niente da salvare.
void Spectral::windGain(const double* P, const Feat& F, double* G) {
    const double bin = fs_ / N_;
    const int kz = std::min(B_ - 5, int(2 * windHz_ / bin) + 1);
    for (int k = 0; k <= kz + 4; ++k) Pw_[size_t(k)] += 0.5 * (P[k] - Pw_[size_t(k)]);
    if (!on_[mWind] && mixW_[mWind] <= 0) { std::fill(G, G + B_, 1.0); return; }
    constexpr double kBias = 2.3;  // seconda su 7 -> media, misurata su rumore in discesa
    double env = 0;
    for (int k = 1; k <= kz; ++k) {
        double a = 1e300, b = 1e300;
        for (int j = std::max(1, k - 3); j <= k + 3; ++j) {
            const double v = Pw_[size_t(j)] * double(j) * j;
            if (v < a) { b = a; a = v; } else if (v < b) b = v;
        }
        double q = b * kBias;
        if (k > 3) q = std::min(q, 2.0 * env);
        env = k == 1 ? q : env + 0.35 * (q - env);
        Ww_[size_t(k)] = q / (double(k) * k);
    }
    Ww_[0] = Pw_[0];
    // presenza: il fondo sotto 70 Hz rispetto alla voce (senza vento una voce li' non ha quasi niente)
    const int kl = std::max(2, int(70.0 / bin));
    double lo = 0;
    for (int k = 1; k <= kl; ++k) lo += Ww_[size_t(k)];
    const double loDb = dbOf(lo * 2.0 / N_), ref = std::max(voiceRef_, -70.0) - (18 + 24 * windSens_);
    const double act = std::clamp((loDb - ref) / 8.0, 0.0, 1.0);
    windAct_ += (act > windAct_ ? 0.6 : 0.1) * (act - windAct_);
    const double gmin = std::pow(10.0, -windRed_ / 20.0);
    const double kv = f0Count_ > kF0Min ? 0.7 * std::exp2(f0Low_) / bin : 0.0;
    const double vo = std::clamp((F.harm - 0.2) / 0.2, 0.0, 1.0), f0b = F.f0 / bin;  // quanto e' voce intonata, e dove
    const double bv = 0.7 + 0.6 * windSens_, bn = 3.0 + 4.0 * windSens_;
    for (int k = 0; k < B_; ++k) {
        if (k > kz) { G[k] = 1.0; continue; }
        const double f = k * bin, t = f <= windHz_ ? 1.0 : std::max(0.0, 1.0 - std::log2(f / windHz_));
        double over = bn, floorG = gmin;
        if (k > kv) {
            over = bn + (bv - bn) * vo;
            if (f0b > 2.5) {  // sulle armoniche (un bin e mezzo per parte) si toglie solo il vento certo
                const double h = std::max(1.0, std::round(k / f0b)), d = std::fabs(k - h * f0b);
                const double on = vo * std::clamp(2.0 - d, 0.0, 1.0);
                over *= 1.0 - 0.65 * on;
                floorG = std::max(gmin, on * 0.71);  // e mai oltre 3 dB, anche col vento piu' forte della voce
            }
        }
        const double g = std::max(std::sqrt(std::max(0.0, 1.0 - over * Ww_[size_t(k)] / (P[k] + 1e-30))), floorG);
        // dove la voce intonata esce chiaramente dal vento (4-8 dB) passa intera: la voce non deve calare
        const double out = k > kv ? vo * std::clamp((dbOf(P[k]) - dbOf(Ww_[size_t(k)]) - 4.0) / 4.0, 0.0, 1.0) : 0.0;
        G[k] = std::pow(g, t * windAct_ * (1.0 - out));
    }
}

// ---------------------------------------------------------------- decisioni e sintesi del fotogramma m - K
void Spectral::synthesise() {
    const long long m = frames_ - 1, cf = m - K_;
    // rampe di accensione dei moduli (30 ms)
    const double step = H_ / (0.03 * fs_);
    for (int k : {mPlosive, mNoise, mReverb, mBreath, mEss, mTone, mWind})
        mixW_[k] = on_[k] ? std::min(1.0, mixW_[k] + step) : std::max(0.0, mixW_[k] - step);
    // voce nel blocco che esce adesso: il fotogramma col centro qui e' cf - 2 (centro a N/2 = 2 passi)
    vadBlock_ = cf - 2 >= 0 && F_[int((cf - 2) % kRing)].voice ? 1.0 : 0.0;
    if (cf < 0) return;
    const int s = int(cf % kRing);
    auto slot = [&](long long f) { return int(((f % kRing) + kRing) % kRing); };
    const Feat& F = F_[s];
    const double norm = 2.0 / N_;
    auto db = [&](double e) { return dbOf(e * norm); };
    std::fill(G_.begin(), G_.end(), 1.0);
    const std::vector<double>& P = P_[s];
    double eIn = 0;
    for (int k = 0; k < B_; ++k) eIn += P[size_t(k)];
    auto applied = [&](int mod, double eOut) { red_[mod] = std::max(red_[mod] * 0.0, eOut > 0 && eIn > 0 ? dbOf(eIn) - dbOf(eOut) : 0.0); };

    // DE-NOISE: guadagno del fotogramma o di quello dopo, il piu' alto (attacchi intatti)
    if (mixW_[mNoise] > 0) {
        const std::vector<double>& g0 = Gn_[s];
        const std::vector<double>& g1 = Gn_[slot(cf + 1)];
        const double w = mixW_[mNoise];
        double eo = 0;
        for (int k = 0; k < B_; ++k) {
            const double g = 1.0 + w * (std::max(g0[size_t(k)], g1[size_t(k)]) - 1.0);
            G_[size_t(k)] *= g;
            eo += P[size_t(k)] * g * g;
        }
        applied(mNoise, eo);
    } else red_[mNoise] = 0;
    // DE-WIND: media (in dB) col fotogramma dopo, cosi' il pavimento che resta non gorgoglia
    if (mixW_[mWind] > 0) {
        const std::vector<double>& g0 = Gw_[s];
        const std::vector<double>& g1 = Gw_[slot(cf + 1)];
        const double w = mixW_[mWind];
        double eo = 0;
        for (int k = 0; k < B_; ++k) {
            const double g = 1.0 + w * (std::sqrt(g0[size_t(k)] * g1[size_t(k)]) - 1.0);
            G_[size_t(k)] *= g;
            eo += P[size_t(k)] * g * g;
        }
        applied(mWind, eo);
    } else red_[mWind] = 0;
    // DE-REVERB
    if (mixW_[mReverb] > 0) {
        const std::vector<double>& gr = Gr_[s];
        const double w = mixW_[mReverb];
        double eo = 0;
        for (int k = 0; k < B_; ++k) {
            const double g = 1.0 + w * (gr[size_t(k)] - 1.0);
            G_[size_t(k)] *= g;
            eo += P[size_t(k)] * g * g;
        }
        applied(mReverb, eo);
    } else red_[mReverb] = 0;

    // DE-PLOSIVE: le basse saltano sopra la loro base e sopra il corpo della voce
    {
        auto need = [&](long long f) {
            if (f < 0 || f > m) return 0.0;
            const Feat& q = F_[slot(f)];
            const double lo = db(q.low), mi = db(q.mid);
            const double jump = 18 - 12 * plosSens_, ratio = 6 - 10 * plosSens_;
            if (lo > plosBase_ + jump && lo > mi + ratio && lo > noiseRef_ + 12) {
                const double target = std::max(mi - 6, plosBase_ + 3);
                return std::clamp(lo - target, 0.0, plosRange_);
            }
            return 0.0;
        };
        double a = 0;
        for (long long f = cf - 1; f <= cf + K_; ++f) a = std::max(a, need(f));
        const bool hit = need(cf) > 0;
        if (hit && !inPlos_ && on_[mPlosive]) ++ev_[mPlosive];
        inPlos_ = hit;
        // base delle basse: sale piano (300 ms), scende piu' in fretta (80 ms), ferma durante gli scoppi
        const double lo = db(F.low), fr = H_ / fs_;
        if (!hit) plosBase_ += (lo > plosBase_ ? fr / 0.3 : fr / 0.08) * (lo - plosBase_);
        gPlos_ = std::max(a, gPlos_ - plosRange_ * fr / 0.06);
        if (mixW_[mPlosive] > 0 && gPlos_ > 0.01) {
            const double w = mixW_[mPlosive];
            double eo = 0;
            for (int k = 0; k < B_; ++k) {
                // pieno sotto Freq, poi sfuma in un'ottava
                const double t = k <= plosBin_ ? 1.0 : k >= 2 * plosBin_ ? 0.0 : 1.0 - double(k - plosBin_) / plosBin_;
                const double g = 1.0 + w * (std::pow(10.0, -gPlos_ * t / 20.0) - 1.0);
                G_[size_t(k)] *= g;
                eo += P[size_t(k)] * g * g;
            }
            applied(mPlosive, eo);
        } else red_[mPlosive] = 0;
    }

    // BREATH: suono piatto, debole rispetto alla voce, sopra il rumore, centro fra 0,7 e 4,5 kHz
    {
        auto cand = [&](long long f) {
            if (f < 0 || f > m) return false;
            const Feat& q = F_[slot(f)];
            const double margin = 14 - 10 * breathSens_, flatThr = 0.45 - 0.3 * breathSens_;
            return q.level < voiceRef_ - margin && q.level > noiseRef_ + 6 && q.flat > flatThr && q.cent > 700 && q.cent < 4500;
        };
        int n = 0;
        for (long long f = cf - 2; f <= cf + 2; ++f) n += cand(f) ? 1 : 0;
        const bool br = cand(cf) && n >= 3;
        if (br && !inBreath_ && on_[mBreath]) ++ev_[mBreath];
        inBreath_ = br;
        // livello della voce: segue i fotogrammi pieni e intonati (poco piatti)
        if (F.flat < 0.15 && F.level > noiseRef_ + 15) voiceRef_ += (F.level > voiceRef_ ? 0.2 : 0.002) * (F.level - voiceRef_);
        // quanto scendere: Reduction fissa, o fino a Below dB sotto la voce (i respiri gia' piu' bassi restano come
        // sono; Below 50 li toglie). Dissolvenze di Fade ms in entrata e in uscita
        const double target = !breathRel_ ? breathRed_
                              : breathBelow_ >= 49.5 ? 60.0
                                                     : std::clamp(F.level - (voiceRef_ - breathBelow_), 0.0, 60.0);
        const double rate = std::max(target, 10.0) * (H_ / fs_) / std::max(0.01, breathFade_ / 1000.0);
        if (br) gBreath_ = gBreath_ < target ? std::min(target, gBreath_ + rate) : std::max(target, gBreath_ - rate);
        else gBreath_ = std::max(0.0, gBreath_ - rate);
        if (mixW_[mBreath] > 0 && gBreath_ > 0.01) {
            const double g = 1.0 + mixW_[mBreath] * (std::pow(10.0, -gBreath_ / 20.0) - 1.0);
            for (int k = 0; k < B_; ++k) G_[size_t(k)] *= g;
            red_[mBreath] = -20 * std::log10(g);
        } else red_[mBreath] = 0;
    }

    // DE-ESS: banda sopra Split rispetto al corpo 200 Hz - 3 kHz
    {
        auto need = [&](long long f) {
            if (f < 0 || f > m) return 0.0;
            const Feat& q = F_[slot(f)];
            const double sd = db(q.sib), bd = db(q.body);
            if (sd < noiseRef_ + 12) return 0.0;
            return std::clamp(sd - bd - essThr_, 0.0, essRange_);
        };
        const double a = std::max(need(cf), need(cf + 1));
        const bool hit = need(cf) > 0.5;
        if (hit && !inEss_ && on_[mEss]) ++ev_[mEss];
        inEss_ = hit;
        gEss_ = std::max(a, gEss_ - essRange_ * (H_ / fs_) / 0.03);
        if (mixW_[mEss] > 0 && gEss_ > 0.01) {
            const double w = mixW_[mEss];
            const int k0 = std::max(1, int(essBin_ / 1.41));
            double eo = 0;
            for (int k = 0; k < B_; ++k) {
                const double t = k >= essBin_ ? 1.0 : k <= k0 ? 0.0 : double(k - k0) / (essBin_ - k0);
                const double g = 1.0 + w * (std::pow(10.0, -gEss_ * t / 20.0) - 1.0);
                G_[size_t(k)] *= g;
                eo += P[size_t(k)] * g * g;
            }
            applied(mEss, eo);
        } else red_[mEss] = 0;
    }

    // TONE: curva ricalcolata ogni 8 fotogrammi, in uso si muove piano (~0,3 s)
    double extW = 0;
    if (on_[mTone] || mixW_[mTone] > 0) {
        if ((cf % 8) == 0) toneCurve();
        const double a = std::min(1.0, H_ / (0.3 * fs_)), w = mixW_[mTone];
        double eo = 0;
        for (int k = 0; k < B_; ++k) {
            toneDb_[size_t(k)] += a * (toneT_[size_t(k)] - toneDb_[size_t(k)]);
            const double g = 1.0 + w * (std::pow(10.0, toneDb_[size_t(k)] / 20.0) - 1.0);
            G_[size_t(k)] *= g;
            eo += P[size_t(k)] * g * g;
        }
        red_[mTone] = eo > 0 && eIn > 0 ? std::fabs(dbOf(eIn) - dbOf(eo)) : 0.0;
        voiceSm_ += 0.3 * ((F.voice ? 1.0 : 0.0) - voiceSm_);
        extW = extDk_ > 0 ? w * voiceSm_ : 0.0;
    } else red_[mTone] = 0;

    // sintesi: Y = X G (+ estensione delle alte), finestra, somma sovrapposta
    const double scale = 2.0 * H_ / N_;
    for (int c = 0; c < nch_; ++c) {
        cplx* X = &X_[s][size_t(c) * size_t(B_)];
        for (int k = 0; k < B_; ++k) X[k] *= G_[size_t(k)];
        if (extW > 0) {
            const int kc = bandBin_, dk = extDk_;
            for (int k = kc + 1; k < B_; ++k) {
                if (extA_[size_t(k)] <= 0) continue;
                const int src = k - dk * ((k - kc + dk - 1) / dk);
                if (src >= 1) X[k] += extW * extA_[size_t(k)] * X[src];
            }
        }
        fft_.inverse(X, tmp_.data());
        std::vector<double>& acc = acc_[size_t(c)];
        for (int j = 0; j < N_; ++j) acc[size_t(j)] += tmp_[size_t(j)] * win_[size_t(j)] * scale;
        std::copy(acc.begin(), acc.begin() + H_, outq_[size_t(c)].begin());
        std::memmove(acc.data(), acc.data() + H_, size_t(N_ - H_) * sizeof(double));
        std::fill(acc.begin() + (N_ - H_), acc.end(), 0.0);
    }
}

}  // namespace restauro
