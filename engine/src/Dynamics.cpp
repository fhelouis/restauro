// FCP RESTAURO - dinamica: LEVEL (livellatore della voce) e PAUSES (stanza piu' bassa fra le frasi).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Anticipo di 250 ms: il guadagno di ogni campione si decide guardando l'audio che arriva dopo.
//
// LEVEL: volume della voce in LUFS (pesatura K, media di 100 ms) seguito con la velocita' Speed, solo dove c'e' voce
// (Exclude Auto: il rilevatore di voce dello stadio spettrale) o sopra Exclude Below. Il guadagno porta il volume
// verso l'obiettivo (quello di tutta la voce finora, o Target LUFS) per Strength; nelle parti escluse resta fermo e non
// sale mai sopra 0 dB (il rumore delle pause non si alza). Cambia 30 ms prima della voce, non dopo.
// Catch Peaks: i picchi brevi (5 ms) troppo sopra l'obiettivo scendono con un rapporto da 1,5:1 a 8:1, con l'anticipo
// di 5 ms (nessun picco passa) e un rilascio di 80 ms.
//
// PAUSES: una pausa e' un tratto senza voce (piu' 30 ms di margine ai due lati) lungo almeno Shortest Pause.
// Dentro la pausa il livello scende fino a Pause Level con una dissolvenza di Fade Out dall'inizio, e risale con una di
// Fade In che finisce prima che la voce ricominci: la voce non viene mai sfumata.
#include <algorithm>
#include <cmath>

#include "restauro/Modules.h"

namespace restauro {

namespace {
constexpr double kCeilDb = -1.5;  // tetto dei campioni alzati da LEVEL (dBFS)
int pow2(int n) { int r = 1; while (r < n) r <<= 1; return r; }
inline double lufsOf(double ms) { return ms > 1e-20 ? -0.691 + 10.0 * std::log10(ms) : -200.0; }
}  // namespace

void Dynamics::prepare(double fs, int channels, const std::vector<double>& weight) {
    fs_ = fs > 0 ? fs : 48000;
    nch_ = std::max(1, channels);
    weight_ = weight;
    weight_.resize(size_t(nch_), 1.0);
    LA_ = int(std::lround(0.25 * fs_));
    D_ = int(std::lround(0.03 * fs_));
    A_ = std::max(8, int(std::lround(0.005 * fs_)));
    M_ = int(std::lround(0.03 * fs_));
    const int ring = pow2(LA_ + D_ + A_ + 16);
    mask_ = ring - 1;
    ring_.assign(size_t(nch_), std::vector<double>(size_t(ring), 0.0));
    gLev_.assign(size_t(ring), 0.0);
    red_.assign(size_t(ring), 0.0);
    vring_.assign(size_t(ring), 0.0);
    pkr_.assign(size_t(ring), 0.0);
    kf1_.assign(size_t(nch_), Biquad());
    kf2_.assign(size_t(nch_), Biquad());
    for (int c = 0; c < nch_; ++c) designKWeighting(fs_, kf1_[size_t(c)], kf2_[size_t(c)]);
    const int oq = pow2(LA_ + 4);
    onsets_.assign(size_t(oq), 0);
    onMask_ = oq - 1;
    const int dq = pow2(A_ + 8);
    dqIdx_.assign(size_t(dq), 0);
    dqVal_.assign(size_t(dq), 0.0);
    dqMask_ = dq - 1;
    cqIdx_.assign(size_t(dq), 0);
    cqVal_.assign(size_t(dq), 0.0);
    aMom_ = 1.0 - std::exp(-1.0 / (0.1 * fs_));
    a10_ = 1.0 - std::exp(-1.0 / (0.01 * fs_));
    a5_ = 1.0 - std::exp(-1.0 / (0.005 * fs_));
    aInt_ = 1.0 - std::exp(-1.0 / (20.0 * fs_));
    aSm_ = 1.0 - std::exp(-1.0 / (0.03 * fs_));
    aRel_ = std::exp(-1.0 / (0.08 * fs_));
    aAtt_ = 1.0 - std::exp(-1.0 / (0.0015 * fs_));
    wLev_.setTime(30, fs_);
    wPause_.setTime(30, fs_);
    setParams(Params());
    reset();
}

void Dynamics::reset() {
    for (auto& r : ring_) std::fill(r.begin(), r.end(), 0.0);
    std::fill(gLev_.begin(), gLev_.end(), 0.0);
    std::fill(red_.begin(), red_.end(), 0.0);
    std::fill(vring_.begin(), vring_.end(), 0.0);
    for (auto& b : kf1_) b.reset();
    for (auto& b : kf2_) b.reset();
    onHead_ = onTail_ = 0;
    dqHead_ = dqTail_ = 0;
    cqHead_ = cqTail_ = 0;
    std::fill(pkr_.begin(), pkr_.end(), 0.0);
    pos_ = 0;
    lastVoiceOut_ = lastVoiceIn_ = -(1LL << 40);
    msMom_ = ms10_ = ms5_ = 0;
    Lms_ = Ims_ = -1;
    Ldb_ = Idb_ = -100;
    nInc_ = 0;
    gHeld_ = gSm_ = pkEnv_ = duck_ = prevV_ = 0;
    gLevOut_ = pkOut_ = pauseOut_ = 0;
    loudOut_ = -240;
    nPause_ = 0;
    inPause_ = false;
    wLev_.snap();
    wPause_.snap();
}

void Dynamics::setParams(const Params& p) {
    levelOn_ = p[pLevelOn] > 0.5;
    pauseOn_ = p[pPauseOn] > 0.5;
    speed_ = std::max(0.05, p[pLevelSpeed]);
    aReact_ = 1.0 - std::exp(-1.0 / (speed_ * fs_));
    strength_ = p[pLevelStrength] / 100.0;
    peaks_ = p[pLevelPeaks] / 100.0;
    gateManual_ = p[pLevelGate] > 0.5;
    gateDb_ = p[pLevelGateDb];
    targetSet_ = p[pLevelTarget] > 0.5;
    lufs_ = p[pLevelLufs];
    detectThr_ = p[pPauseDetect] > 0.5;
    pauseThr_ = p[pPauseThresh];
    pauseFloor_ = p[pPauseDepth] <= -79.5 ? 0.0 : dbToLin(p[pPauseDepth]);
    pauseMin_ = p[pPauseMin];
    fadeOut_ = std::max(0.005, p[pPauseFadeOut] / 1000.0);
    // la dissolvenza in entrata deve stare nell'anticipo (meno il margine): con 250 ms, fino a 215 ms
    fadeIn_ = std::clamp(p[pPauseFadeIn] / 1000.0, 0.005, double(LA_ - M_) / fs_ - 0.005);
    wLev_.set(levelOn_ ? 1.0 : 0.0);
    wPause_.set(pauseOn_ ? 1.0 : 0.0);
}

void Dynamics::process(double* const* ch, const double* vad, int n) {
    const double inf = 1e9;
    for (int i = 0; i < n; ++i) {
        const long long j = pos_;
        const size_t wj = size_t(j & mask_);
        // ---- ingresso (j): misure
        double kms = 0, ms = 0, pk = 0, wsum = 0;
        for (int c = 0; c < nch_; ++c) {
            const double x = ch[c][i];
            ring_[size_t(c)][wj] = x;
            const double w = weight_[size_t(c)];
            const double y = kf2_[size_t(c)].process(kf1_[size_t(c)].process(x));
            kms += w * y * y;
            ms += w * x * x;
            wsum += w;
            pk = std::max(pk, x * x);
        }
        if (wsum > 0) ms /= wsum;
        msMom_ += aMom_ * (kms - msMom_);
        ms10_ += a10_ * (ms - ms10_);
        ms5_ += a5_ * (pk - ms5_);
        const bool vv = vad ? vad[i] > 0.5 : lufsOf(msMom_) > -50;
        const bool v = detectThr_ ? powToDb(ms10_) > pauseThr_ : vv;

        // ---- LEVEL
        const bool incl = gateManual_ ? lufsOf(msMom_) > gateDb_ : vv;
        // medie in dB (non in potenza: dal forte al piano e dal piano al forte si arriva con la stessa velocita').
        // Il volume dell'originale e' la media di tutta la voce finora (fino a 20 s, poi gli ultimi ~20 s)
        if (incl && msMom_ > 1e-12) {
            const double l = lufsOf(msMom_);
            // i fotogrammi deboli (code, consonanti) contano meno: il volume che si sente e' quello delle sillabe
            // (Speed conta solo il tempo con la voce, che nel parlato e' circa la meta': il passo e' doppio, cosi'
            // Speed e' circa il tempo vero di reazione)
            const double wl = Lms_ < 0 ? 1.0 : 2.0 * std::clamp((l - Ldb_ + 12.0) / 6.0, 0.25, 1.0);
            const double wi = Ims_ < 0 ? 1.0 : std::clamp((l - Idb_ + 12.0) / 6.0, 0.15, 1.0);
            if (Lms_ < 0) { Lms_ = 1; Ldb_ = l; } else Ldb_ += wl * aReact_ * (l - Ldb_);
            nInc_ += wi;
            const double ai = wi * std::max(aInt_, 1.0 / nInc_);
            if (Ims_ < 0) { Ims_ = msMom_; Idb_ = l; } else { Idb_ += ai * (l - Idb_); Ims_ += ai * (msMom_ - Ims_); }
        }
        double gdes;
        if (incl && Lms_ > 0) {
            // la media in dB sta sotto il volume in LUFS (media della potenza) di quanto la voce si muove: per un
            // obiettivo in LUFS si confronta Ldb + (LUFS - media in dB) di tutta la voce
            const double off = lufsOf(Ims_) - Idb_;
            const double T = targetSet_ ? lufs_ - off : Idb_;
            gdes = std::clamp(strength_ * (T - Ldb_), -15.0, 15.0);
            gHeld_ = gdes;
        } else {
            gdes = std::min(gHeld_, 0.0);
        }
        gSm_ += aSm_ * (gdes - gSm_);
        gLev_[wj] = gSm_;
        // picchi sul segnale gia' livellato
        double r = 0;
        if (peaks_ > 0 && Lms_ > 0) {
            const double T = targetSet_ ? lufs_ : lufsOf(Ims_);
            const double thr = T + 14.0 - 8.0 * peaks_, ratio = 1.5 + 6.5 * peaks_;
            const double over = powToDb(ms5_) + gSm_ - thr;
            if (over > 0) r = over * (1.0 - 1.0 / ratio);
        }
        pkr_[wj] = pk;
        // massimo della riduzione su [j - A, j] (deque monotona)
        while (dqTail_ != dqHead_ && dqVal_[size_t((dqTail_ - 1) & dqMask_)] <= r) dqTail_ = (dqTail_ - 1) & dqMask_;
        dqIdx_[size_t(dqTail_)] = j; dqVal_[size_t(dqTail_)] = r; dqTail_ = (dqTail_ + 1) & dqMask_;
        while (dqIdx_[size_t(dqHead_)] < j - A_) dqHead_ = (dqHead_ + 1) & dqMask_;
        red_[wj] = dqVal_[size_t(dqHead_)];

        // ---- PAUSES: voce e inizi della voce nell'anticipo
        vring_[wj] = v ? 1.0 : 0.0;
        if (v && prevV_ < 0.5) { onsets_[size_t(onTail_)] = j; onTail_ = (onTail_ + 1) & onMask_; }
        prevV_ = v ? 1.0 : 0.0;

        // ---- uscita (t = j - LA)
        const long long t = j - LA_;
        const size_t wt = size_t(t & mask_);
        const double gl = gLev_[size_t((t + D_) & mask_)];
        double rd = red_[size_t((t + A_) & mask_)];
        // tetto: alzando le parole piano nessun campione supera -1,5 dBFS (o il suo livello d'ingresso, se era gia' piu'
        // alto: LEVEL non taglia quello che l'originale aveva). Per il campione u = t + A col guadagno che avra' davvero
        // (quello di u + D); massimo su [t, t + A], cosi' l'attacco trova gia' la riduzione giusta.
        {
            const long long u = t + A_;
            const double gu = gLev_[size_t((u + D_) & mask_)], pu = pkr_[size_t(u & mask_)];
            const double rc = gu > 0 && pu > 0 ? std::max(0.0, gu - std::max(0.0, kCeilDb - powToDb(pu))) : 0.0;
            while (cqTail_ != cqHead_ && cqVal_[size_t((cqTail_ - 1) & dqMask_)] <= rc) cqTail_ = (cqTail_ - 1) & dqMask_;
            cqIdx_[size_t(cqTail_)] = u; cqVal_[size_t(cqTail_)] = rc; cqTail_ = (cqTail_ + 1) & dqMask_;
            while (cqIdx_[size_t(cqHead_)] < t) cqHead_ = (cqHead_ + 1) & dqMask_;
            rd = std::max(rd, cqVal_[size_t(cqHead_)]);
        }
        // attacco di ~1,5 ms (dentro i 5 ms di anticipo: il picco trova gia' il guadagno giusto), rilascio di 80 ms
        pkEnv_ = rd >= pkEnv_ ? pkEnv_ + aAtt_ * (rd - pkEnv_) : rd + aRel_ * (pkEnv_ - rd);
        if (vring_[wt] > 0.5) lastVoiceOut_ = t;
        while (onHead_ != onTail_ && onsets_[size_t(onHead_)] <= t) onHead_ = (onHead_ + 1) & onMask_;
        const bool haveNext = onHead_ != onTail_;
        const double since = double(t - lastVoiceOut_ - M_) / fs_;
        const double ahead = haveNext ? double(onsets_[size_t(onHead_)] - t - M_) / fs_ : inf;
        const double known = since + (haveNext ? ahead : double(LA_ - M_) / fs_);
        double dT = 0;
        if (since >= 0 && ahead >= 0 && known >= pauseMin_)
            dT = std::min(std::clamp(since / fadeOut_, 0.0, 1.0), haveNext ? std::clamp(ahead / fadeIn_, 0.0, 1.0) : 1.0);
        duck_ = dT > duck_ ? std::min(dT, duck_ + 1.0 / (fadeOut_ * fs_)) : dT;
        const double gp = 1.0 - (1.0 - pauseFloor_) * (0.5 - 0.5 * std::cos(kPi * duck_));
        const double wl = wLev_.next(), wp = wPause_.next();
        const double gdb = wl * (gl - pkEnv_);
        const double g = (gdb != 0 ? dbToLin(gdb) : 1.0) * (1.0 + wp * (gp - 1.0));
        for (int c = 0; c < nch_; ++c) ch[c][i] = ring_[size_t(c)][wt] * g;
        // misure
        const bool dk = duck_ > 0.5 && wp > 0.5;
        if (dk && !inPause_) ++nPause_;
        inPause_ = dk;
        ++pos_;
        if (i == n - 1) {
            gLevOut_ = wl * gl;
            pkOut_ = wl * pkEnv_;
            pauseOut_ = wp > 0 ? linToDb(1.0 + wp * (gp - 1.0)) : 0.0;
            loudOut_ = Lms_ > 0 ? Ldb_ + (lufsOf(Ims_) - Idb_) + gLevOut_ - pkOut_ : -240;
        }
    }
}

}  // namespace restauro
