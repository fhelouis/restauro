// FCP RESTAURO - motore: catena riparazione -> de-hum -> stadio spettrale, poi DELTA, MIX, OUTPUT.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include <algorithm>
#include <cmath>
#include <cstring>

#include "restauro/Modules.h"

namespace restauro {

Engine::Engine() : rep_(new Repair), hum_(new Hum), spec_(new Spectral), dyn_(new Dynamics) {}
Engine::~Engine() = default;

void Engine::setOnly(int m) {
    const bool all = m < 0;
    useRep_ = all || m == mClip || m == mClick || m == mCrackle || m == mMouth;
    useHum_ = all || m == mHum;
    useDyn_ = all || m == mLevel || m == mPause;
    useSpec_ = all || useDyn_ || (!useRep_ && !useHum_);  // la dinamica vuole il rilevatore di voce dello stadio spettrale
}

void Engine::prepare(double sampleRate, const Layout& layout, int maxBlock) {
    fs_ = sampleRate > 0 ? sampleRate : 48000;
    lay_ = layout;
    nch_ = std::max(1, layout.channels);
    maxBlock_ = std::max(16, maxBlock);
    rep_->prepare(fs_, nch_);
    hum_->prepare(fs_, nch_);
    std::vector<double> w = lay_.weight;
    w.resize(size_t(nch_), 1.0);
    spec_->prepare(fs_, nch_, w);
    dyn_->prepare(fs_, nch_, w);
    rep_->setParams(p_);
    hum_->setParams(p_);
    spec_->setParams(p_);
    dyn_->setParams(p_);
    L_ = (useRep_ ? rep_->latency() : 0) + (useSpec_ ? spec_->latency() : 0) + (useDyn_ ? dyn_->latency() : 0);
    vad_.assign(size_t(maxBlock_), 0.0);
    dryLen_ = 1;
    while (dryLen_ < L_ + 1) dryLen_ <<= 1;
    dry_.assign(size_t(nch_), std::vector<double>(size_t(dryLen_), 0.0));
    work_.assign(size_t(nch_) * 2, std::vector<double>(size_t(maxBlock_), 0.0));
    wptr_.assign(size_t(nch_), nullptr);
    for (int c = 0; c < nch_; ++c) wptr_[size_t(c)] = work_[size_t(c)].data();
    for (Smoothed* s : {&active_, &mix_, &out_, &delta_}) s->setTime(20, fs_);
    setParams(p_);
    active_.snap(); mix_.snap(); out_.snap(); delta_.snap();
    reset();
}

void Engine::setParams(const Params& p) {
    p_ = p;
    if (rep_) rep_->setParams(p);
    if (hum_) hum_->setParams(p);
    if (spec_) spec_->setParams(p);
    if (dyn_) dyn_->setParams(p);
    active_.set(p[pActive] > 0.5 ? 1.0 : 0.0);
    mix_.set(p[pMix] / 100.0);
    out_.set(dbToLin(p[pOutput]));
    delta_.set(p[pDelta] > 0.5 ? 1.0 : 0.0);
}

void Engine::reset() {
    rep_->reset();
    hum_->reset();
    spec_->reset();
    dyn_->reset();
    for (auto& d : dry_) std::fill(d.begin(), d.end(), 0.0);
    dryPos_ = 0;
    m_ = Meters();
    // dopo prepare/reset si parte gia' nello stato giusto: in bypass (senza email, bypass della DAW) l'audio passa
    // identico dal primo campione; la dissolvenza di 20 ms vale solo per i cambi durante la riproduzione
    active_.set(bypass_ ? 0.0 : (p_[pActive] > 0.5 ? 1.0 : 0.0));
    active_.snap(); mix_.snap(); out_.snap(); delta_.snap();
}

void Engine::startLearn() { spec_->startLearn(); }
void Engine::stopLearn() { spec_->stopLearn(); }
bool Engine::learning() const { return spec_->learning(); }
NoiseProfile Engine::profile() const { return spec_->profile(); }
void Engine::setProfile(const NoiseProfile& p) { spec_->setProfile(p); }

Meters Engine::meters() const {
    Meters m = m_;
    for (int k : {mClip, mClick, mCrackle, mMouth}) m.events[k] = rep_->count(k);
    for (int k : {mPlosive, mBreath, mEss}) m.events[k] = spec_->events(k);
    for (int k : {mPlosive, mNoise, mReverb, mBreath, mEss, mTone, mWind}) m.modDb[k] = spec_->modDb(k);
    m.events[mPause] = dyn_->pauses();
    m.levelDb = dyn_->levelDb();
    m.peakDb = dyn_->peakDb();
    m.pauseDb = dyn_->pauseDb();
    m.loudLufs = dyn_->loudLufs();
    m.modDb[mLevel] = std::fabs(m.levelDb) + std::fabs(m.peakDb);
    m.modDb[mPause] = std::min(60.0, -m.pauseDb);
    m.voiceHz = spec_->voiceHz();
    m.cutHz = spec_->cutHz();
    m.lowsDb = spec_->lowsDb();
    m.highsDb = spec_->highsDb();
    m.bandHz = spec_->bandHz();
    m.humHz = hum_->freq();
    m.humDb = hum_->levelDb();
    m.noiseDb = spec_->noiseDb();
    m.learning = spec_->learning();
    m.profile = spec_->hasProfile();
    return m;
}

void Engine::process(float* const* ch, int n) {
    if (n <= 0 || dry_.empty()) return;
    for (int done = 0; done < n;) {
        const int len = std::min(n - done, maxBlock_);
        double ipk = 0;
        // ingresso: copia di lavoro e linea di ritardo dell'asciutto (allineato all'uscita della catena)
        for (int c = 0; c < nch_; ++c) {
            double* w = work_[size_t(c)].data();
            double* dd = work_[size_t(nch_ + c)].data();
            std::vector<double>& dl = dry_[size_t(c)];
            int pos = dryPos_;
            for (int i = 0; i < len; ++i) {
                const double x = ch[c][done + i];
                ipk = std::max(ipk, std::fabs(x));
                w[i] = x;
                dl[size_t(pos)] = x;
                dd[i] = dl[size_t((pos - L_) & (dryLen_ - 1))];
                pos = (pos + 1) & (dryLen_ - 1);
            }
        }
        dryPos_ = (dryPos_ + len) & (dryLen_ - 1);
        static const int kRep[4] = {mClip, mClick, mCrackle, mMouth};
        long long r0[4];
        for (int k = 0; k < 4; ++k) r0[k] = rep_->repaired(kRep[k]);
        if (useRep_) rep_->process(wptr_.data(), len);
        if (useHum_) hum_->process(wptr_.data(), len);
        if (useSpec_) spec_->process(wptr_.data(), len, vad_.data());
        if (useDyn_) dyn_->process(wptr_.data(), vad_.data(), len);
        // misure della riparazione: frazione di campioni ricostruiti nel blocco (in dB di "quanto lavora")
        for (int k = 0; k < 4; ++k) {
            const double frac = double(rep_->repaired(kRep[k]) - r0[k]) / (double(len) * nch_);
            m_.modDb[kRep[k]] = frac > 0 ? std::min(60.0, 10 * std::log10(1 + 1000 * frac)) : 0.0;
        }
        m_.modDb[mHum] = p_[pHumOn] > 0.5 ? std::max(0.0, hum_->levelDb() + 100) / 10 : 0.0;
        // uscita
        double opk = 0, res = 0;
        for (int i = 0; i < len; ++i) {
            const double a = bypass_ ? (active_.set(0), active_.next()) : active_.next();
            const double mx = mix_.next(), og = out_.next(), dl = delta_.next();
            for (int c = 0; c < nch_; ++c) {
                const double d = work_[size_t(nch_ + c)][size_t(i)];
                double w = work_[size_t(c)][size_t(i)];
                if (c == lay_.lfe) w = d;  // l'LFE passa solo ritardato
                const double removed = d - w;
                const double wet = d + mx * (w - d);
                const double y0 = (wet + dl * (removed - wet)) * og;
                const double y = d + a * (y0 - d);
                ch[c][done + i] = float(y);
                opk = std::max(opk, std::fabs(y));
                res += a * a * removed * removed;
            }
        }
        if (!bypass_) active_.set(p_[pActive] > 0.5 ? 1.0 : 0.0);
        m_.inPeakDb = linToDb(ipk);
        m_.outPeakDb = linToDb(opk);
        m_.residualDb = res > 0 ? 10 * std::log10(res / (double(len) * nch_)) : -240;
        if (opk > 1.0) m_.overload = true;
        done += len;
    }
}

void render(std::vector<std::vector<float>>& ch, double sampleRate, const Params& p, const Layout& lay,
            const NoiseProfile* profile, int block, Meters* meters) {
    Engine e;
    e.setParams(p);
    e.prepare(sampleRate, lay, block);
    if (profile && profile->valid()) e.setProfile(*profile);
    const size_t frames = ch.empty() ? 0 : ch[0].size();
    const size_t L = size_t(e.latency());
    // si aggiunge in coda la latenza e poi si toglie in testa: uscita allineata all'ingresso
    for (auto& c : ch) c.resize(frames + L, 0.f);
    std::vector<float*> ptr(ch.size());
    for (size_t pos = 0; pos < frames + L; pos += size_t(block)) {
        const int n = int(std::min(frames + L - pos, size_t(block)));
        for (size_t c = 0; c < ch.size(); ++c) ptr[c] = ch[c].data() + pos;
        e.process(ptr.data(), n);
    }
    for (auto& c : ch) c.erase(c.begin(), c.begin() + long(L));
    if (meters) *meters = e.meters();
}

}  // namespace restauro
