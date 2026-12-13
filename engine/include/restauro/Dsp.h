// FCP RESTAURO - blocchi DSP di base: biquad, smussatura, pesatura K (BS.1770).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>

namespace restauro {

constexpr double kPi = 3.14159265358979323846;

inline double dbToLin(double db) { return std::pow(10.0, db / 20.0); }
inline double linToDb(double x) { return x > 1e-12 ? 20.0 * std::log10(x) : -240.0; }
inline double powToDb(double p) { return p > 1e-24 ? 10.0 * std::log10(p) : -240.0; }
inline double clampd(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }
// coefficiente di un filtro a un polo con costante di tempo in millisecondi (0 = istantaneo)
inline double timeCoef(double ms, double fs) { return ms <= 0 ? 0.0 : std::exp(-1000.0 / (ms * fs)); }

// Biquad in forma diretta II trasposta (coefficienti RBJ). Cambiare i coefficienti non azzera lo stato.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    void reset() { z1 = z2 = 0; }
    void setIdentity() { b0 = 1; b1 = b2 = a1 = a2 = 0; }
    void setNormalized(double B0, double B1, double B2, double A0, double A1, double A2) {
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    void setLowpass(double fs, double f, double q) {
        double w = 2 * kPi * f / fs, c = std::cos(w), al = std::sin(w) / (2 * q);
        setNormalized((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void setHighpass(double fs, double f, double q) {
        double w = 2 * kPi * f / fs, c = std::cos(w), al = std::sin(w) / (2 * q);
        setNormalized((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void setBandpass(double fs, double f, double q) {  // 0 dB al centro
        double w = 2 * kPi * f / fs, c = std::cos(w), al = std::sin(w) / (2 * q);
        setNormalized(al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    inline double process(double x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    std::complex<double> response(double fs, double f) const {
        std::complex<double> e1 = std::polar(1.0, -2 * kPi * f / fs), e2 = e1 * e1;
        return (b0 + b1 * e1 + b2 * e2) / (1.0 + a1 * e1 + a2 * e2);
    }
};

// Filtro a un polo (passa-basso) per inviluppi e medie
struct OnePole {
    double k = 0, y = 0;
    void setTime(double ms, double fs) { k = timeCoef(ms, fs); }
    inline double process(double x) { y = x + k * (y - x); return y; }
};

// Valore che segue il suo obiettivo senza scalini udibili
struct Smoothed {
    double cur = 0, tgt = 0, k = 0;
    void setTime(double ms, double fs) { k = timeCoef(ms, fs); }
    void set(double v) { tgt = v; }
    void snap() { cur = tgt; }
    inline double next() {
        cur = tgt + k * (cur - tgt);
        if (std::fabs(cur - tgt) < 1e-12) cur = tgt;  // arriva esattamente (null a valori neutri)
        return cur;
    }
};

// Pesatura K di ITU-R BS.1770-4 per qualsiasi frequenza di campionamento (stessi coefficienti analogici di libebur128)
inline void designKWeighting(double fs, Biquad& shelf, Biquad& hp) {
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(kPi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan(kPi * f0 / fs), a0 = 1.0 + K / Q + K * K;
        hp.b0 = 1.0; hp.b1 = -2.0; hp.b2 = 1.0;
        hp.a1 = 2.0 * (K * K - 1.0) / a0;
        hp.a2 = (1.0 - K / Q + K * K) / a0;
    }
}


}  // namespace restauro
