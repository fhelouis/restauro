// FCP RESTAURO - riparazione nel tempo: DE-CLIP, DE-CLICK, DE-CRACKLE.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Il segnale si lavora a fotogrammi di N campioni (11 ms a 48 kHz) dentro una finestra con C campioni di storia
// (gia' riparati) e LA di anticipo. Per ogni fotogramma:
//   - un modello autoregressivo (AR, ordine 24 a 48 kHz) stimato sulla finestra descrive come il suono "continua";
//   - un click e' un punto dove il residuo del modello (errore di predizione) e' enorme sia in avanti sia all'indietro
//     (il minimo dei due localizza il difetto: un transiente vero ha un residuo grande solo da un lato e lungo);
//   - i campioni rovinati si ricostruiscono con l'interpolazione LSAR (Janssen, Veldhuis e Vries 1986): i valori che
//     rendono minimo l'errore di predizione su tutta la zona, risolti con Cholesky a banda (costo len x p^2);
//   - DE-CLIP: le creste ferme sopra la soglia si ricostruiscono allo stesso modo, poi si tengono sopra la soglia e
//     con il loro segno (la cresta vera era piu' alta di quella tagliata).
// Un difetto piu' lungo di 1,5 x Width non si tocca: e' un suono vero (un rullante, una consonante).
#include <algorithm>
#include <cmath>
#include <cstring>

#include "restauro/Modules.h"

namespace restauro {

// ---------------------------------------------------------------- modello AR
namespace ar {

bool estimate(const double* x, int n, int p, double* a, double* work) {
    double* w = work;
    double* R = work + n;
    double* t = R + p + 1;
    for (int i = 0; i < n; ++i) w[i] = x[i] * (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / n));
    for (int k = 0; k <= p; ++k) {
        double s = 0;
        for (int i = k; i < n; ++i) s += w[i] * w[i - k];
        R[k] = s;
    }
    a[0] = 1;
    for (int i = 1; i <= p; ++i) a[i] = 0;
    if (R[0] < 1e-18) return false;
    R[0] *= 1.0 + 1e-5;  // rumore bianco a -50 dB: modello stabile anche su suoni molto puri
    double E = R[0];
    for (int i = 1; i <= p; ++i) {
        double acc = R[i];
        for (int j = 1; j < i; ++j) acc += a[j] * R[i - j];
        const double k = -acc / E;
        for (int j = 0; j <= i; ++j) t[j] = a[j];
        for (int j = 1; j < i; ++j) a[j] = t[j] + k * t[i - j];
        a[i] = k;
        E *= (1 - k * k);
        if (E <= R[0] * 1e-12) break;
    }
    return true;
}

double residual(const double* x, int n, const double* a, int p, double* d, double* work) {
    // d[i] = min(|e_f|, |e_b|) / scala locale. La scala e' la mediana dello stesso minimo in blocchi di 128 campioni, la piu'
    // alta fra il blocco e i due vicini: nelle pause e' piccola, dentro un suono pieno e' grande, cosi' l'attacco
    // di una nota o di una sillaba non sembra un click.
    constexpr int kBlk = 128;
    double* ef = work;
    double* tmp = work + n;
    double* med = work + 2 * n;
    for (int i = 0; i < n; ++i) { d[i] = 0; ef[i] = 0; }
    for (int i = p; i < n - p; ++i) {
        double f = 0, b = 0;
        for (int k = 0; k <= p; ++k) { f += a[k] * x[i - k]; b += a[k] * x[i + k]; }
        ef[i] = std::fabs(f);
        d[i] = std::min(std::fabs(f), std::fabs(b));
    }
    const int nb = (n + kBlk - 1) / kBlk;
    for (int bI = 0; bI < nb; ++bI) {
        const int s0 = std::max(p, bI * kBlk), s1 = std::min(n - p, (bI + 1) * kBlk);
        if (s1 <= s0) { med[bI] = 0; continue; }
        int m = 0;
        for (int i = s0; i < s1; ++i) tmp[m++] = d[i];
        std::nth_element(tmp, tmp + m / 2, tmp + m);
        med[bI] = tmp[m / 2];
    }
    double gmax = 0;
    for (int bI = 0; bI < nb; ++bI) gmax = std::max(gmax, med[bI]);
    const double floor = std::max(1e-7, 1e-3 * gmax);
    for (int i = p; i < n - p; ++i) {
        const int bI = i / kBlk;
        double sc = med[bI];
        if (bI > 0) sc = std::max(sc, med[bI - 1]);
        if (bI + 1 < nb) sc = std::max(sc, med[bI + 1]);
        d[i] /= std::max(1.4826 * sc, floor);
    }
    return 1.4826 * gmax;
}

void interpolate(double* x, int s, int len, const double* a, int p, double* work) {
    if (len <= 0) return;
    double* ra = work;               // p+1
    double* r = ra + p + 1;          // len+p
    double* b = r + len + p;         // len
    double* Lb = b + len;            // len*(p+1)
    double* y = Lb + size_t(len) * size_t(p + 1);  // len
    for (int j = 0; j <= p; ++j) {
        double acc = 0;
        for (int k = 0; k + j <= p; ++k) acc += a[k] * a[k + j];
        ra[j] = acc;
    }
    const int nr = len + p;
    for (int t = 0; t < nr; ++t) {
        const int n = s + t;
        double acc = 0;
        for (int k = 0; k <= p; ++k) {
            const int m = n - k;
            if (m >= s && m < s + len) continue;
            acc += a[k] * x[m];
        }
        r[t] = acc;
    }
    for (int i = 0; i < len; ++i) {
        double acc = 0;
        for (int j = 0; j <= p; ++j) acc += a[j] * r[i + j];
        b[i] = -acc;
    }
    const int bw = p + 1;
    auto L = [&](int i, int j) -> double& { return Lb[size_t(i) * size_t(bw) + size_t(i - j)]; };
    const double reg = ra[0] * 1e-9 + 1e-300;
    for (int i = 0; i < len; ++i) {
        const int j0 = std::max(0, i - p);
        for (int j = j0; j <= i; ++j) {
            double sum = ra[i - j] + (i == j ? reg : 0.0);
            for (int k = j0; k < j; ++k) sum -= L(i, k) * L(j, k);
            if (i == j) L(i, i) = std::sqrt(std::max(sum, reg));
            else L(i, j) = sum / L(j, j);
        }
    }
    for (int i = 0; i < len; ++i) {
        double acc = b[i];
        for (int k = std::max(0, i - p); k < i; ++k) acc -= L(i, k) * y[k];
        y[i] = acc / L(i, i);
    }
    for (int i = len - 1; i >= 0; --i) {
        double acc = y[i];
        for (int k = i + 1; k <= std::min(len - 1, i + p); ++k) acc -= L(k, i) * y[k];
        y[i] = acc / L(i, i);
    }
    for (int i = 0; i < len; ++i) x[s + i] = y[i];
}

}  // namespace ar

// ---------------------------------------------------------------- stadio
void Repair::prepare(double fs, int channels) {
    fs_ = fs > 0 ? fs : 48000;
    nch_ = std::max(1, channels);
    const int r = fs_ >= 176400 ? 4 : fs_ >= 88200 ? 2 : 1;
    N_ = 512 * r; LA_ = 512 * r; C_ = 1024 * r;
    p_ = r == 1 ? 24 : r == 2 ? 32 : 40;
    int ring = 1;
    while (ring < 4 * (C_ + N_ + LA_)) ring <<= 1;
    mask_ = ring - 1;
    ring_.assign(size_t(nch_), std::vector<double>(size_t(ring), 0.0));
    const int W = C_ + N_ + LA_;
    x_.assign(size_t(W), 0.0);
    d_.assign(size_t(W), 0.0);
    a_.assign(size_t(p_ + 1), 0.0);
    a2_.assign(size_t(2 * p_ + 1), 0.0);
    const int maxLen = LA_;  // nessuna zona puo' essere piu' lunga dell'anticipo
    work_.assign(size_t(W) * 3 + size_t(maxLen + 2 * p_ + 2) * size_t(2 * p_ + 5) + 16, 0.0);
    runs_.reserve(4096);
    zones_.reserve(4096);
    reset();
}

void Repair::reset() {
    for (auto& c : ring_) std::fill(c.begin(), c.end(), 0.0);
    cnt_ = 0;
}

void Repair::setParams(const Params& p) {
    clipOn_ = p[pClipOn] > 0.5;
    clickOn_ = p[pClickOn] > 0.5;
    crackOn_ = p[pCrackOn] > 0.5;
    mouthOn_ = p[pMouthOn] > 0.5;
    clipLin_ = dbToLin(p[pClipLevel]);
    // Sensitivity 0..100 %: soglia del residuo da 20 a 5 volte la scala locale (click), da 8 a 3 (crackle: un falso costa 2-5 campioni ricostruiti).
    // Misurato su voci vere asciutte: a 10 (Sensitivity 50) i superamenti senza click sono ~0,1 al secondo.
    clickK_ = 20.0 * std::pow(5.0 / 20.0, p[pClickSens] / 100.0);
    crackK_ = 8.0 * std::pow(3.0 / 8.0, p[pCrackSens] / 100.0);
    clickMax_ = std::clamp(int(std::lround(1.5 * p[pClickWidth] * fs_ / 1000.0)), 4, LA_ / 2);
    crackMax_ = std::clamp(int(std::lround(0.3 * fs_ / 1000.0)), 3, LA_ / 4);
    // MOUTH: schiocchi di lingua, labbra e saliva: stessa macchina dei click, residuo da 14 a 6 volte la scala locale,
    // lunghi fino a 2 ms, coda seguita finche' l'acuto torna vicino a quello di prima (1,5 volte); un attacco vero (dopo
    // la zona il suono resta forte) non si tocca
    mouthK_ = 14.0 * std::pow(6.0 / 14.0, p[pMouthSens] / 100.0);
    mouthMax_ = std::clamp(int(std::lround(2.0 * fs_ / 1000.0)), 8, LA_ / 2);
}

void Repair::process(double* const* ch, int n) {
    const int L = latency();
    for (int i = 0; i < n; ++i) {
        const size_t w = size_t(cnt_ & mask_);
        for (int c = 0; c < nch_; ++c) ring_[size_t(c)][w] = ch[c][i];
        ++cnt_;
        if (cnt_ % N_ == 0 && busy()) frame(cnt_);
        const size_t r = size_t((cnt_ - 1 - L) & mask_);
        for (int c = 0; c < nch_; ++c) ch[c][i] = ring_[size_t(c)][r];
    }
}

void Repair::frame(long long cnt) {
    const long long E = cnt - LA_, F0 = E - N_, W0 = F0 - C_;
    const int W = C_ + N_ + LA_;
    const int f0 = C_, f1 = C_ + N_;
    const int mClk = std::max(2, int(std::lround(0.08e-3 * fs_)));
    for (int c = 0; c < nch_; ++c) {
        std::vector<double>& rg = ring_[size_t(c)];
        double* x = x_.data();
        for (int i = 0; i < W; ++i) {
            const long long idx = W0 + i;
            x[i] = idx < 0 ? 0.0 : rg[size_t(idx & mask_)];
        }
        if (clipOn_) declip(x, W, f0, f1);
        if (clickOn_) declick(x, W, f0, f1, clickK_, clickMax_, mClk, true, nClick_, sClick_, false);
        if (crackOn_) declick(x, W, f0, f1, crackK_, crackMax_, 1, false, nCrack_, sCrack_, true);
        if (mouthOn_) declick(x, W, f0, f1, mouthK_, mouthMax_, mClk, true, nMouth_, sMouth_, true);
        for (int i = f0; i < W; ++i) {
            const long long idx = W0 + i;
            if (idx >= 0) rg[size_t(idx & mask_)] = x[i];
        }
    }
}

// cubica di Lagrange per i punti (s-2, s-1, e+1, e+2): riempimento veloce delle creste
static void cubicFill(double* x, int s, int e) {
    const double t0 = -2, t1 = -1, t2 = e - s + 1, t3 = e - s + 2;
    const double y0 = x[s - 2], y1 = x[s - 1], y2 = x[e + 1], y3 = x[e + 2];
    for (int i = s; i <= e; ++i) {
        const double t = i - s;
        const double l0 = (t - t1) * (t - t2) * (t - t3) / ((t0 - t1) * (t0 - t2) * (t0 - t3));
        const double l1 = (t - t0) * (t - t2) * (t - t3) / ((t1 - t0) * (t1 - t2) * (t1 - t3));
        const double l2 = (t - t0) * (t - t1) * (t - t3) / ((t2 - t0) * (t2 - t1) * (t2 - t3));
        const double l3 = (t - t0) * (t - t1) * (t - t2) / ((t3 - t0) * (t3 - t1) * (t3 - t2));
        x[i] = y0 * l0 + y1 * l1 + y2 * l2 + y3 * l3;
    }
}

void Repair::declip(double* x, int n, int f0, int f1) {
    const double c = clipLin_ * 0.9995;
    auto same = [](double a, double b) { return (a >= 0) == (b >= 0); };
    runs_.clear();
    int i = f0;
    // una cresta cominciata nel fotogramma prima e' gia' stata riparata
    while (i < f1 && i > 0 && std::fabs(x[i]) >= c && std::fabs(x[i - 1]) >= c && same(x[i], x[i - 1])) ++i;
    const int lim = n - p_ - 3;
    while (i < f1) {
        if (std::fabs(x[i]) < c) { ++i; continue; }
        int j = i;
        while (j + 1 < lim && std::fabs(x[j + 1]) >= c && same(x[j + 1], x[i])) ++j;
        if (j - i + 1 >= 2 && i - p_ - 2 >= 0) { runs_.push_back(i); runs_.push_back(j); runs_.push_back(x[i] >= 0 ? 1 : -1); }
        i = j + 1;
    }
    if (runs_.empty()) return;
    // 1) le creste si riempiono con la cubica (il taglio falserebbe il modello e le creste vicine)
    // 2) tre giri: modello stimato sul segnale com'e' ora, LSAR per ogni cresta, vincolo (la cresta vera sta sopra la
    //    soglia, col segno di quella tagliata). Ogni giro parte da creste piu' giuste e da un modello piu' pulito.
    for (size_t k = 0; k < runs_.size(); k += 3) {
        const int s = runs_[k], e = runs_[k + 1];
        const double sgn = runs_[k + 2];
        cubicFill(x, s, e);
        for (int q = s; q <= e; ++q) x[q] = sgn * std::max(sgn * x[q], clipLin_);
        ++nClip_;
        sClip_ += e - s + 1;
    }
    const int maxL = LA_ - p_ - 4;
    for (int pass = 0; pass < 3; ++pass) {
        if (!ar::estimate(x, n, p_, a_.data(), work_.data())) return;
        for (size_t k = 0; k < runs_.size(); k += 3) {
            const int s = runs_[k], e = runs_[k + 1], len = e - s + 1;
            const double sgn = runs_[k + 2];
            if (len > maxL || e + p_ + 1 >= n) continue;  // troppo lunga: resta la cubica
            ar::interpolate(x, s, len, a_.data(), p_, work_.data());
            for (int q = s; q <= e; ++q) x[q] = sgn * std::max(sgn * x[q], clipLin_);
        }
    }
}

void Repair::declick(double* x, int n, int f0, int f1, double k, int maxLen, int margin, bool wide, long long& count, long long& samples,
                     bool attack) {
    // due giri: il secondo stima il modello sul segnale gia' ripulito dai click grossi e trova quelli piccoli
    zones_.clear();
    for (int pass = 0; pass < 2; ++pass) {
        if (!ar::estimate(x, n, p_, a_.data(), work_.data())) return;
        double* d = d_.data();
        if (ar::residual(x, n, a_.data(), p_, d, work_.data()) <= 1e-12) return;
        const int gap = std::max(2, maxLen / 4);
        int i = std::max(f0, p_ + 2), found = 0;
        // un click e' un picco sopra k, o tre campioni su cinque sopra k/2 (salto netto dentro un suono forte)
        const double kh = 0.5 * k;
        auto hit = [&](int j) {
            if (d[j] > k) return true;
            if (!wide || d[j] <= kh || j < 2 || j + 2 >= n) return false;
            int c = 0;
            for (int q = j - 2; q <= j + 2; ++q) c += d[q] > kh ? 1 : 0;
            return c >= 3;
        };
        while (i < f1) {
            if (!hit(i)) { ++i; continue; }
            int s = i, e = i;
            for (int j = i + 1; j < n - p_ - 2 && j - e <= gap; ++j)
                if (hit(j)) e = j;
            i = e + 1;
            if (e - s + 1 > maxLen) continue;  // troppo lungo: e' un suono vero
            // isteresi: la zona si allarga finche' il residuo resta sopra una soglia piu' bassa (coda del click)
            const double kl = std::max(2.5, 0.35 * k);
            while (s - 1 > p_ && e - s + 1 < maxLen && d[s - 1] > kl) --s;
            while (e + 1 < n - p_ && e - s + 1 < maxLen && d[e + 1] > kl) ++e;
            // coda: un click che risuona (puntina, condensatore) e' prevedibile dopo il primo campione, ma la sua
            // energia acuta resta sopra quella di prima; la zona la segue finche' torna sotto il doppio
            if (wide && s - 72 > 0) {
                double pre = 0, core = 0;
                for (int q = s - 72; q < s - 8; ++q) { const double h = x[q] - x[q - 1]; pre += h * h; }
                pre /= 64;
                const int win = std::max(3, maxLen / 12);
                for (int q = s; q < s + win && q < n; ++q) { const double h = x[q] - x[q - 1]; core += h * h; }
                if (core / win > (attack ? 3.0 : 16.0) * pre) while (e + win + 1 < n - p_ && e - s + 1 < maxLen) {
                    double post = 0;
                    for (int q = e + 1; q <= e + win; ++q) { const double h = x[q] - x[q - 1]; post += h * h; }
                    if (post / win <= (attack ? 1.5 : 4.0) * pre) break;
                    ++e;
                }
            }
            i = std::max(i, e + 1);
            s -= margin; e += margin;
            if (s < p_ || e + p_ + 1 >= n) continue;
            // attacco, non difetto: dopo la zona il suono resta molto piu' forte di prima (consonante, nota).
            // Solo per il crepitio: un grano ha il livello del suono, un click e' molto piu' forte e va tolto comunque
            if (attack) {
                const int span = std::min(96, std::min(s, n - 1 - e));
                double pre = 0, post = 0;
                for (int q = 1; q <= span; ++q) { pre += x[s - q] * x[s - q]; post += x[e + q] * x[e + q]; }
                if (span >= 16 && post > 6.0 * pre + 1e-12 * span) continue;
            }
            ar::interpolate(x, s, e - s + 1, a_.data(), p_, work_.data());
            zones_.push_back(s);
            zones_.push_back(e);
            ++found;
            if (pass == 0) ++count;
            samples += e - s + 1;
        }
        if (!found) break;
    }
    // il modello stimato con i click dentro e' sporco: si rifa' sul segnale gia' riparato e si ricostruiscono le stesse
    // zone (LSAR usa solo i campioni fuori dalla zona, quindi rifarla non dipende dal primo tentativo)
    // (ordine doppio: i buchi lunghi si chiudono meglio con un modello che vede piu' lontano)
    if (zones_.empty()) return;
    const int p2 = 2 * p_;
    if (!ar::estimate(x, n, p2, a2_.data(), work_.data())) return;
    for (size_t z = 0; z < zones_.size(); z += 2) {
        const int zs = zones_[z], ze = zones_[z + 1];
        if (zs - p2 >= 0 && ze + p2 < n) ar::interpolate(x, zs, ze - zs + 1, a2_.data(), p2, work_.data());
    }
}

}  // namespace restauro
