// FCP RESTAURO - DE-HUM: sottrazione del ronzio di rete per demodulazione sincrona.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Per ogni armonica k (fino a Harmonics, sotto 0,45 fs) un oscillatore a k x f0 porta il ronzio a 0 Hz; due filtri
// passa-basso (memoria da 1 s all'avvio fino a 2 s dopo 3 s) ne tengono solo la parte ferma, cioe' l'ampiezza e la fase del ronzio.
// Quello stesso seno, ricostruito, si sottrae (x Amount). La musica che passa per quella frequenza cambia troppo in
// fretta per sopravvivere al passa-basso: non viene scavata come farebbe un notch.
// Quello che passa davvero dal filtro stretto pero' non e' solo ronzio: la voce che sta intorno all'armonica (150-300 Hz
// sono le fondamentali della voce) ne lascia passare una parte, e sottrarla scaverebbe la voce. Per questo ogni
// armonica ha anche una demodulazione veloce (banda di ~10 Hz): la sua potenza, tolto il ronzio, dice quanta voce
// c'e' intorno, e quindi quanta ne passa dal filtro stretto (in proporzione alle due bande). Si sottrae solo la
// parte creduta ronzio (peso di Wiener |R|^2 / (|R|^2 + voce)): la sottrazione non aggiunge mai piu' errore di
// quanto ne toglie, e un ronzio sepolto sotto la voce si lascia stare invece di rovinare la voce.
// Aggancio di frequenza: una terza stima per armonica, con memoria di 0,2 s, gira se f0 e' sbagliata (la rete deriva di
// qualche centesimo di Hz). Ogni 512 campioni la sua rotazione dice l'errore; le armoniche si mettono insieme pesate
// per k^2 x (ronzio / voce che passa), cioe' per quanto e' affidabile la misura, e f0 si corregge di una frazione
// dell'errore (al massimo 0,5 Hz dal valore Frequency). Con f0 giusta il ronzio demodulato e' fermo e la stima stretta
// puo' avere una memoria lunga senza restare indietro.
#include <algorithm>
#include <cmath>

#include "restauro/Modules.h"

namespace restauro {

namespace {
constexpr double kFastTau = 0.016;  // s: demodulazione veloce, banda equivalente 1/(2 tau) ~ 31 Hz (due lati)
constexpr double kMaxTau = 2.0;     // s: memoria della stima stretta a regime
constexpr double kPllTau = 0.1;     // s: memoria della stima per l'aggancio (due poli in cascata: le immagini delle
                                    // altre armoniche, a 50 Hz di distanza, scendono di ~60 dB)
constexpr int kPllSpan = 8;         // blocchi da 512 fra due misure di fase (~85 ms a 48 kHz)
constexpr double kPllGain = 0.3;    // frazione dell'errore di frequenza corretta a ogni misura ...
constexpr double kPllSlew = 0.008;  // ... al massimo 0,008 Hz per misura (~0,1 Hz/s: la rete deriva piano)
constexpr double kPllSnr = 10;      // un'armonica conta per l'aggancio solo con il ronzio 10 dB sopra la voce che passa
constexpr double kPllRange = 0.5;   // Hz: campo dell'aggancio intorno a Frequency (la rete sta entro ~0,2 Hz)
constexpr double kLeakSafety = 4;   // la voce che passa davvero e' piu' di quanto dica il rapporto delle bande (una
                                    // nota tenuta vicino a un'armonica e' quasi ferma): si stima 4 volte tanto
constexpr double kStartTau = 0.5;   // s: memoria di partenza (piu' corta lascerebbe passare troppa voce)
}

void Hum::prepare(double fs, int channels) {
    fs_ = fs > 0 ? fs : 48000;
    nch_ = std::max(1, channels);
    s1_.assign(size_t(nch_) * (kMaxHarm + 1), cplx(0, 0));
    s2_.assign(size_t(nch_) * (kMaxHarm + 1), cplx(0, 0));
    f_.assign(size_t(nch_) * (kMaxHarm + 1), cplx(0, 0));
    pm1_.assign(size_t(nch_) * (kMaxHarm + 1), cplx(0, 0));
    pm_.assign(size_t(nch_) * (kMaxHarm + 1), cplx(0, 0));
    pmLast_.assign(size_t(nch_) * (kMaxHarm + 1), cplx(0, 0));
    ap_ = 1.0 - std::exp(-1.0 / (kPllTau * fs_));
    pw_.assign(size_t(nch_) * (kMaxHarm + 1), 0.0);
    w_.assign(size_t(nch_) * (kMaxHarm + 1), 0.0);
    af_ = 1.0 - std::exp(-1.0 / (kFastTau * fs_));
    g_.setTime(30, fs_);
    g_.set(on_ ? amount_ : 0);
    g_.snap();
    reset();
}

void Hum::reset() {
    std::fill(s1_.begin(), s1_.end(), cplx(0, 0));
    std::fill(s2_.begin(), s2_.end(), cplx(0, 0));
    std::fill(f_.begin(), f_.end(), cplx(0, 0));
    std::fill(pm1_.begin(), pm1_.end(), cplx(0, 0));
    std::fill(pm_.begin(), pm_.end(), cplx(0, 0));
    pllBlocks_ = 0;
    std::fill(pmLast_.begin(), pmLast_.end(), cplx(0, 0));
    std::fill(pw_.begin(), pw_.end(), 0.0);
    std::fill(w_.begin(), w_.end(), 0.0);
    ph_ = 1;
    f0_ = nominal_;
    haveArg_ = false;
    pow_ = 0;
    levelDb_ = -240;
    plls_ = renorm_ = 0;
    tau_ = kStartTau;
    a_ = 1.0 - std::exp(-1.0 / (tau_ * fs_));
    elapsed_ = 0;
    g_.snap();
}

void Hum::setParams(const Params& p) {
    on_ = p[pHumOn] > 0.5;
    // si riparte da capo solo per un cambio vero: le DAW rimandano i valori normalizzati a 32 bit (50 Hz torna come
    // 50,0000004) e un nuovo aggancio a ogni rinvio farebbe riaffiorare il ronzio
    if (std::fabs(p[pHumFreq] - nominal_) > 0.01) { nominal_ = p[pHumFreq]; f0_ = nominal_; haveArg_ = false; tau_ = kStartTau; }
    harm_ = std::clamp(int(std::lround(p[pHumHarm])), 1, kMaxHarm);
    amount_ = p[pHumAmount] / 100.0;
    g_.set(on_ ? amount_ : 0);
}

void Hum::process(double* const* ch, int n) {
    if (!on_ && g_.cur == 0 && g_.tgt == 0) { levelDb_ = -240; return; }
    const int H = std::max(1, std::min(harm_, int(0.45 * fs_ / std::max(1.0, f0_))));
    rot_ = std::polar(1.0, 2 * kPi * f0_ / fs_);
    const int B = kMaxHarm + 1;
    const double lp = std::exp(-1.0 / (0.3 * fs_));
    for (int i = 0; i < n; ++i) {
        const double g = g_.next();
        double e2 = 0;
        for (int c = 0; c < nch_; ++c) {
            const double x = ch[c][i];
            cplx q = ph_;
            double est = 0;
            cplx* S1 = &s1_[size_t(c) * B];
            cplx* S2 = &s2_[size_t(c) * B];
            cplx* F = &f_[size_t(c) * B];
            cplx* PM1 = &pm1_[size_t(c) * B];
            cplx* PM = &pm_[size_t(c) * B];
            double* PW = &pw_[size_t(c) * B];
            const double* W = &w_[size_t(c) * B];
            for (int k = 1; k <= H; ++k) {
                const cplx d = x * std::conj(q);
                S1[k] += a_ * (d - S1[k]);
                S2[k] += a_ * (S1[k] - S2[k]);
                F[k] += af_ * (d - F[k]);
                PM1[k] += ap_ * (d - PM1[k]);
                PM[k] += ap_ * (PM1[k] - PM[k]);
                PW[k] += a_ * (std::norm(F[k]) - PW[k]);
                est += 2.0 * W[k] * (S2[k].real() * q.real() - S2[k].imag() * q.imag());
                q *= ph_;
            }
            ch[c][i] = x - g * est;
            e2 += est * est;
        }
        pow_ = e2 / nch_ + lp * (pow_ - e2 / nch_);
        ph_ *= rot_;
        if (++renorm_ >= 2048) { ph_ /= std::abs(ph_); renorm_ = 0; }
        if (++plls_ >= 512) {
            plls_ = 0;
            // memoria che cresce: 1 s all'inizio, poi fino a 2 s (filtro piu' stretto, meno voce nella stima)
            tau_ = std::min(kMaxTau, tau_ + 512.0 / fs_ * 0.3);
            a_ = 1.0 - std::exp(-1.0 / (tau_ * fs_));
            elapsed_ += 512.0 / fs_;
            // memoria vera: all'inizio la media copre solo il tempo passato, la voce che passa e' di piu'
            const double tauEff = std::min(tau_, std::max(kFastTau, 0.5 * elapsed_));
            // (le medie partono da zero e salgono piano: e' voluto. Corrette per la partenza toglierebbero voce nei
            // primi secondi, quando la stima non distingue ancora una nota tenuta dal ronzio)
            // pesi: voce che passa dal filtro stretto = (potenza larga - ronzio) x (banda stretta / banda larga).
            // Bande equivalenti (due lati): un polo 1/(2 tau), due poli in cascata 1/(4 tau).
            const double r = kLeakSafety * kFastTau / (2.0 * tauEff);
            // voce che passa dalla stima dell'aggancio (due poli: banda 1/(4 tau))
            const double rp = kLeakSafety * kFastTau / (2.0 * kPllTau);
            const bool measure = ++pllBlocks_ >= kPllSpan;
            if (measure) pllBlocks_ = 0;
            double num = 0, den = 0;
            for (int c = 0; c < nch_; ++c)
                for (int k = 1; k <= H; ++k) {
                    const size_t j = size_t(c) * B + size_t(k);
                    const double s2 = std::norm(s2_[j]);
                    const double leak = std::max(0.0, pw_[j] - s2) * r;
                    const double hum = std::max(0.0, s2 - leak);
                    const double wt = s2 > 1e-24 ? hum / s2 : 0.0;
                    w_[j] += 0.25 * (wt - w_[j]);
                    // errore di frequenza da questa armonica: rotazione della stima media in un blocco
                    // (affidabilita' dalla stima media stessa: con f0 sbagliata la stima stretta e' vuota, questa no)
                    const double pmp = std::norm(pm_[j]);
                    const double lp2 = std::max(0.0, pw_[j] - pmp) * rp + 1e-30;
                    const double humP = std::max(0.0, pmp - lp2);
                    if (measure && haveArg_ && humP > 1e-24) {
                        const double snr = std::min(humP / lp2, 1e4);
                        if (snr > kPllSnr) {
                            const double dth = std::arg(pm_[j] * std::conj(pmLast_[j]));
                            const double ferr = dth / (2 * kPi * k * 512.0 * kPllSpan / fs_);
                            const double u = double(k) * k * snr;
                            num += u * ferr;
                            den += u;
                        }
                    }
                    if (measure) pmLast_[j] = pm_[j];
                }
            if (measure) haveArg_ = true;
            if (den > 0) {
                f0_ = std::clamp(f0_ + std::clamp(kPllGain * num / den, -kPllSlew, kPllSlew), nominal_ - kPllRange, nominal_ + kPllRange);
                rot_ = std::polar(1.0, 2 * kPi * f0_ / fs_);
            }
        }
    }
    levelDb_ = pow_ > 1e-24 ? 10 * std::log10(pow_) : -240;
}

}  // namespace restauro
