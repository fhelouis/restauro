// FCP RESTAURO - EDITOR: documento, selezioni sul sonogramma, cronologia e moduli in differita (vedi Edit.h).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
#include "restauro/Edit.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "restauro/Dsp.h"
#include "restauro/Fft.h"

namespace restauro {
namespace edit {

namespace {

int fftSize(double fs) { return fs >= 176400 ? 8192 : fs >= 88200 ? 4096 : 2048; }

std::vector<double> sqrtHann(int n) {
    std::vector<double> w(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) w[size_t(i)] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * i / n));
    return w;
}

bool inPoly(const std::vector<std::pair<double, double>>& p, double x, double y) {
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        const double xi = p[i].first, yi = p[i].second, xj = p[j].first, yj = p[j].second;
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi + 1e-300) + xi)) in = !in;
    }
    return in;
}

// tratto [s0, s1) della selezione
bool selRange(const Selection& sel, double fs, size_t frames, size_t& s0, size_t& s1) {
    double t0 = sel.t0, t1 = sel.t1;
    if (!sel.shapes.empty()) {
        double a = 1e30, b = -1e30;
        for (auto& sh : sel.shapes) for (auto& pt : sh) { a = std::min(a, pt.first); b = std::max(b, pt.first); }
        if (t1 > t0) { a = std::max(a, t0); b = std::min(b, t1); }
        t0 = a; t1 = b;
    }
    if (t1 <= t0) { s0 = 0; s1 = frames; return frames > 0; }
    s0 = size_t(std::clamp(std::llround(t0 * fs), 0LL, (long long)frames));
    s1 = size_t(std::clamp(std::llround(t1 * fs), 0LL, (long long)frames));
    return s1 > s0;
}

bool chanOn(const Selection& sel, int c) {
    return sel.channels.empty() || std::find(sel.channels.begin(), sel.channels.end(), c) != sel.channels.end();
}

}  // namespace

void Document::set(std::vector<std::vector<float>>&& ch, double fs) {
    ch_ = std::move(ch);
    fs_ = fs > 0 ? fs : 48000;
    hist_.clear();
    pos_ = 0;
    last_ = {0, frames() / fs_};
}

bool Document::build(const Selection& sel, const Processor& proc, double ctxBefore, double ctxAfter,
                     std::vector<std::vector<float>>& out, size_t& o0, size_t& removed, std::string& err) const {
    if (empty()) { err = "no audio"; return false; }
    const size_t N = frames();
    size_t s0, s1;
    if (!selRange(sel, fs_, N, s0, s1)) { err = "empty selection"; return false; }
    const size_t c0 = s0 - std::min(s0, size_t(std::max(0.0, ctxBefore) * fs_));
    const size_t c1 = std::min(N, s1 + size_t(std::max(0.0, ctxAfter) * fs_));
    std::vector<std::vector<float>> block(ch_.size());
    for (size_t c = 0; c < ch_.size(); ++c) block[c].assign(ch_[c].begin() + long(c0), ch_[c].begin() + long(c1));
    if (!proc(block, fs_, s0 - c0, s1 - c0, err)) return false;
    if (sel.stretch != 1) {
        // durata nuova: il tratto lavorato entra ed esce con una dissolvenza sull'originale ai due bordi
        const size_t na = size_t(std::llround(double(s0 - c0) * sel.stretch)), len = size_t(std::llround(double(s1 - s0) * sel.stretch));
        if (len < 1) { err = "empty selection"; return false; }
        const size_t r = std::max<size_t>(1, std::min({size_t(0.010 * fs_), len / 4, (s1 - s0) / 4}));
        o0 = s0; removed = s1 - s0;
        out.assign(ch_.size(), std::vector<float>(len, 0.f));
        for (size_t c = 0; c < ch_.size(); ++c)
            for (size_t i = 0; i < len; ++i) {
                double y = na + i < block[c].size() ? block[c][na + i] : 0.0;
                const double win = s0 > 0 && i < r ? 0.5 - 0.5 * std::cos(kPi * (double(i) + 0.5) / double(r)) : 1.0;
                const double wout = s1 < N && len - i <= r ? 0.5 - 0.5 * std::cos(kPi * (double(len - i) - 0.5) / double(r)) : 1.0;
                if (win < 1) y = y * win + ch_[c][s0 + i] * (1 - win);
                if (wout < 1) y = y * wout + ch_[c][s1 - (len - i)] * (1 - wout);
                out[c][i] = float(y);
            }
        return true;
    }
    for (auto& b : block) b.resize(c1 - c0, 0.f);

    const int nch = channels();
    if (!sel.hasFreq()) {
        // nel tempo: dissolvenze di 10 ms dentro i bordi (non ai bordi del file)
        o0 = s0;
        const size_t len = removed = s1 - s0;
        const double r = std::max(1e-3, std::min(sel.fade * fs_, double(len) / 4));
        out.assign(size_t(nch), {});
        for (int c = 0; c < nch; ++c) {
            out[size_t(c)].assign(ch_[size_t(c)].begin() + long(s0), ch_[size_t(c)].begin() + long(s1));
            if (!chanOn(sel, c)) continue;
            for (size_t i = 0; i < len; ++i) {
                double w = 1;
                if (s0 > 0) w = std::min(w, (double(i) + 0.5) / r);
                if (s1 < N) w = std::min(w, (double(len - i) - 0.5) / r);
                w = std::clamp(w, 0.0, 1.0);
                w = 0.5 - 0.5 * std::cos(kPi * w);
                const float o = ch_[size_t(c)][s0 + i], p = block[size_t(c)][s0 - c0 + i];
                out[size_t(c)][i] = float(o + (double(p) - o) * w);
            }
        }
        return true;
    }

    // in frequenza: la differenza passa da una STFT e resta solo dentro la forma (bordi morbidi)
    const int n = fftSize(fs_), H = n / 4, B = n / 2 + 1;
    o0 = s0 - std::min(s0 - c0, size_t(n));
    const size_t o1 = std::min(c1, s1 + size_t(n));
    const size_t len = removed = o1 - o0;
    const std::vector<double> w = sqrtHann(n);
    RealFft fft(n);
    std::vector<double> buf(static_cast<size_t>(n));
    std::vector<cplx> X(static_cast<size_t>(B));
    const double ts0 = double(s0) / fs_, ts1 = double(s1) / fs_;
    const double rt = std::max(1.0 / fs_, std::min(sel.fade, (ts1 - ts0) / 4));
    const double bin = fs_ / n;
    // maschera per fotogramma e bin
    std::vector<long long> starts;
    for (long long st = (long long)o0 - n + H; st < (long long)o1; st += H) starts.push_back(st);
    const size_t F = starts.size();
    std::vector<float> M(F * size_t(B), 0.f);
    const bool rect = sel.shapes.empty();
    for (size_t f = 0; f < F; ++f) {
        const double t = (double(starts[f]) + n / 2.0) / fs_;
        double wt = 1;
        if (s0 > 0) wt = std::min(wt, (t - ts0) / rt + 0.5);
        if (s1 < frames()) wt = std::min(wt, (ts1 - t) / rt + 0.5);
        wt = std::clamp(wt, 0.0, 1.0);
        if (wt <= 0) continue;
        for (int k = 0; k < B; ++k) {
            const double fr = std::max(1.0, k * bin);
            double wf;
            if (rect) {
                wf = 1;
                if (sel.f0 > 0) wf = std::min(wf, (std::log2(fr) - std::log2(sel.f0)) * 6 + 0.5);
                if (sel.f1 > sel.f0 && sel.f1 < fs_ / 2) wf = std::min(wf, (std::log2(sel.f1) - std::log2(fr)) * 6 + 0.5);
                wf = std::clamp(wf, 0.0, 1.0);
            } else {
                wf = 0;
                for (auto& sh : sel.shapes)
                    if (sh.size() >= 3 && inPoly(sh, t, fr)) { wf = 1; break; }
            }
            M[f * size_t(B) + size_t(k)] = float(wt * wf);
        }
    }
    if (!rect) {  // forme libere: bordi ammorbiditi (3 fotogrammi x 5 bin)
        std::vector<float> T(M.size());
        for (size_t f = 0; f < F; ++f)
            for (int k = 0; k < B; ++k) {
                double s = 0; int cnt = 0;
                for (int df = -1; df <= 1; ++df) {
                    const long long ff = (long long)f + df;
                    if (ff < 0 || ff >= (long long)F) continue;
                    for (int dk = -2; dk <= 2; ++dk) {
                        const int kk = k + dk;
                        if (kk < 0 || kk >= B) continue;
                        s += M[size_t(ff) * size_t(B) + size_t(kk)]; ++cnt;
                    }
                }
                T[f * size_t(B) + size_t(k)] = float(s / cnt);
            }
        M.swap(T);
    }
    out.assign(size_t(nch), {});
    std::vector<double> y(len);
    for (int c = 0; c < nch; ++c) {
        out[size_t(c)].assign(ch_[size_t(c)].begin() + long(o0), ch_[size_t(c)].begin() + long(o1));
        if (!chanOn(sel, c)) continue;
        std::fill(y.begin(), y.end(), 0.0);
        auto d = [&](long long i) -> double {
            if (i < (long long)o0 || i >= (long long)o1) return 0.0;
            return double(block[size_t(c)][size_t(i) - c0]) - ch_[size_t(c)][size_t(i)];
        };
        for (size_t f = 0; f < F; ++f) {
            const float* m = &M[f * size_t(B)];
            bool any = false;
            for (int k = 0; k < B && !any; ++k) any = m[k] > 0;
            if (!any) continue;
            const long long st = starts[f];
            bool nz = false;
            for (int j = 0; j < n; ++j) { buf[size_t(j)] = d(st + j) * w[size_t(j)]; nz = nz || buf[size_t(j)] != 0; }
            if (!nz) continue;
            fft.forward(buf.data(), X.data());
            for (int k = 0; k < B; ++k) X[size_t(k)] *= double(m[k]);
            fft.inverse(X.data(), buf.data());
            for (int j = 0; j < n; ++j) {
                const long long i = st + j;
                if (i >= (long long)o0 && i < (long long)o1) y[size_t(i) - o0] += buf[size_t(j)] * w[size_t(j)] * 0.5;
            }
        }
        for (size_t i = 0; i < len; ++i) out[size_t(c)][i] = float(out[size_t(c)][i] + y[i]);
    }
    return true;
}

bool Document::apply(const std::string& label, const Selection& sel, const Processor& proc, double ctxBefore,
                     double ctxAfter, std::string& err) {
    std::vector<std::vector<float>> out;
    size_t o0 = 0, rem = 0;
    if (!build(sel, proc, ctxBefore, ctxAfter, out, o0, rem, err)) return false;
    commit(label, std::move(out), o0, rem);
    return true;
}
void Document::replace(size_t s0, size_t removed, const std::vector<std::vector<float>>& x) {
    for (size_t c = 0; c < ch_.size(); ++c) {
        const size_t same = std::min(removed, x[c].size());
        std::copy(x[c].begin(), x[c].begin() + long(same), ch_[c].begin() + long(s0));
        if (removed > same) ch_[c].erase(ch_[c].begin() + long(s0 + same), ch_[c].begin() + long(s0 + removed));
        else if (x[c].size() > same) ch_[c].insert(ch_[c].begin() + long(s0 + same), x[c].begin() + long(same), x[c].end());
    }
    const size_t len = x.empty() ? 0 : x[0].size();  // se la durata cambia, si sposta tutto quello che viene dopo
    last_ = {double(s0) / fs_, (len == removed ? double(s0 + len) : double(frames() + std::max(removed, len) - len)) / fs_};
}
void Document::commit(const std::string& label, std::vector<std::vector<float>>&& out, size_t o0, size_t removed) {
    Step s;
    s.label = label;
    s.s0 = o0;
    s.s1 = o0 + (out.empty() ? 0 : out[0].size());
    if (removed == size_t(-1)) removed = s.s1 - s.s0;
    s.before.resize(ch_.size());
    for (size_t c = 0; c < ch_.size(); ++c) s.before[c].assign(ch_[c].begin() + long(o0), ch_[c].begin() + long(o0 + removed));
    replace(o0, removed, out);
    s.after = std::move(out);
    hist_.resize(pos_);
    hist_.push_back(std::move(s));
    // memoria: si tengono al massimo 300 passi
    if (hist_.size() > 300) hist_.erase(hist_.begin());
    pos_ = hist_.size();
}

bool Document::preview(const Selection& sel, const Processor& proc, double ctxBefore, double ctxAfter,
                       std::vector<std::vector<float>>& out, size_t& s0, std::string& err, size_t* removed) const {
    size_t rem = 0;
    const bool ok = build(sel, proc, ctxBefore, ctxAfter, out, s0, rem, err);
    if (removed) *removed = rem;
    return ok;
}

bool Document::undo() {
    if (pos_ == 0) return false;
    const Step& s = hist_[pos_ - 1];
    if (!s.after.empty()) replace(s.s0, s.after[0].size(), s.before);
    --pos_;
    return true;
}

bool Document::redo() {
    if (pos_ >= hist_.size()) return false;
    const Step& s = hist_[pos_];
    if (!s.after.empty()) replace(s.s0, s.before[0].size(), s.after);
    ++pos_;
    return true;
}

bool Document::jump(size_t p) {
    if (p > hist_.size()) return false;
    double a = 1e30, b = -1;
    while (pos_ > p) { undo(); a = std::min(a, last_.first); b = std::max(b, last_.second); }
    while (pos_ < p) { redo(); a = std::min(a, last_.first); b = std::max(b, last_.second); }
    if (b >= 0) last_ = {a, b};
    return true;
}

View Document::view(double t0, double t1, int cols, int rows, int channel, int scale, double fmin) const {
    View v;
    v.cols = std::max(1, cols);
    v.rows = std::max(1, rows);
    v.t0 = t0; v.t1 = t1; v.fs = fs_; v.scale = scale; v.fmin = fmin;
    v.spec.assign(size_t(v.cols) * size_t(v.rows), 0);
    if (empty() || t1 <= t0) return v;
    const int nch = channels();
    const size_t N = frames();
    const double colSec = (t1 - t0) / v.cols;
    if (v.rows > 1) {
        // due risoluzioni: FFT lunga (4x) per le basse, corta per le alte (i transitori restano stretti), incrociate
        // fra 350 e 900 Hz. Finestra di Hann; 0 dB = sinusoide a fondo scala.
        const int nShort = fftSize(fs_), nLong = nShort * 4;
        struct Res {
            int n, B;
            std::vector<double> w, buf, acc;
            std::vector<cplx> X;
            RealFft fft;
            double norm;
            explicit Res(int size) : n(size), B(size / 2 + 1), w(size_t(size)), buf(size_t(size)), acc(size_t(size / 2 + 1)), X(size_t(size / 2 + 1)), fft(size) {
                double sum = 0;
                for (int i = 0; i < n; ++i) { w[size_t(i)] = 0.5 - 0.5 * std::cos(2 * kPi * i / n); sum += w[size_t(i)]; }
                norm = 4.0 / (sum * sum);
            }
        } rs(nShort), rl(nLong);
        const double fmax = fs_ / 2, div = channel >= 0 ? 1.0 : double(nch);
        std::vector<double> fa(static_cast<size_t>(v.rows) + 1);
        for (int r = 0; r <= v.rows; ++r) fa[size_t(r)] = rowFreq(r, v.rows, fmax, scale, fmin);
        const int sub = std::clamp(int(colSec * fs_ / (nShort / 4)), 1, 6);  // piu' fotogrammi per colonna quando e' larga
        auto analyse = [&](Res& q, double tc) {
            const long long st = std::llround(tc * fs_) - q.n / 2;
            if (st + q.n <= 0 || st >= (long long)N) return;
            std::vector<double> P(static_cast<size_t>(q.B), 0.0);
            for (int c = 0; c < nch; ++c) {
                if (channel >= 0 && c != channel) continue;
                const std::vector<float>& x = ch_[size_t(c)];
                for (int j = 0; j < q.n; ++j) {
                    const long long i = st + j;
                    q.buf[size_t(j)] = (i >= 0 && i < (long long)N) ? x[size_t(i)] * q.w[size_t(j)] : 0.0;
                }
                q.fft.forward(q.buf.data(), q.X.data());
                for (int k = 0; k < q.B; ++k) P[size_t(k)] += q.norm * std::norm(q.X[size_t(k)]);
            }
            for (int k = 0; k < q.B; ++k) q.acc[size_t(k)] = std::max(q.acc[size_t(k)], P[size_t(k)]);
        };
        // livello di una riga: massimo dei bin che copre, o interpolazione in dB se e' piu' stretta di un bin
        auto level = [&](const Res& q, double f0, double f1) {
            const double bin = fs_ / q.n, p0 = f0 / bin, p1 = f1 / bin;
            if (p1 - p0 >= 1.0) {
                double m = 0;
                for (int k = std::max(0, int(std::ceil(p0))); k <= std::min(q.B - 1, int(p1)); ++k) m = std::max(m, q.acc[size_t(k)]);
                return powToDb(m / div);
            }
            const double pc = std::clamp(0.5 * (p0 + p1), 0.0, double(q.B - 1));
            const int k = std::min(int(pc), q.B - 2);
            const double u = pc - k;
            return powToDb(q.acc[size_t(k)] / div) * (1 - u) + powToDb(q.acc[size_t(k) + 1] / div) * u;
        };
        for (int col = 0; col < v.cols; ++col) {
            std::fill(rs.acc.begin(), rs.acc.end(), 0.0);
            std::fill(rl.acc.begin(), rl.acc.end(), 0.0);
            for (int s = 0; s < sub; ++s) analyse(rs, t0 + colSec * (col + (s + 0.5) / sub));
            analyse(rl, t0 + colSec * (col + 0.5));
            for (int r = 0; r < v.rows; ++r) {
                const double f = 0.5 * (fa[size_t(r)] + fa[size_t(r) + 1]);
                const double x = std::clamp(std::log(std::max(f, 1.0) / 350.0) / std::log(900.0 / 350.0), 0.0, 1.0);
                double db = 0;
                if (x < 1) db += (1 - x) * level(rl, fa[size_t(r)], fa[size_t(r) + 1]);
                if (x > 0) db += x * level(rs, fa[size_t(r)], fa[size_t(r) + 1]);
                v.spec[size_t(col) * size_t(v.rows) + size_t(r)] = (unsigned char)std::clamp(int((db + 130.0) / 130.0 * 255.0 + 0.5), 0, 255);
            }
        }
    }
    v.wmin.assign(size_t(nch), std::vector<float>(size_t(v.cols), 0.f));
    v.wmax.assign(size_t(nch), std::vector<float>(size_t(v.cols), 0.f));
    for (int c = 0; c < nch; ++c) {
        const std::vector<float>& x = ch_[size_t(c)];
        for (int col = 0; col < v.cols; ++col) {
            const long long a = std::llround((t0 + colSec * col) * fs_), b = std::llround((t0 + colSec * (col + 1)) * fs_);
            float mn = 0, mx = 0;
            bool first = true;
            for (long long i = std::max(0LL, a); i < std::min((long long)N, std::max(b, a + 1)); ++i) {
                const float s = x[size_t(i)];
                if (first) { mn = mx = s; first = false; } else { mn = std::min(mn, s); mx = std::max(mx, s); }
            }
            v.wmin[size_t(c)][size_t(col)] = mn;
            v.wmax[size_t(c)][size_t(col)] = mx;
        }
    }
    return v;
}

double rowFreq(int r, int rows, double fmax, int scale, double fmin) {
    const double u = double(r) / std::max(1, rows);
    if (scale == 1) {  // logaritmica
        const double lo = std::max(1.0, fmin);
        return lo * std::pow(fmax / lo, u);
    }
    if (scale == 2) {  // mel
        auto mel = [](double f) { return 2595.0 * std::log10(1 + f / 700.0); };
        const double m = mel(fmax) * u;
        return 700.0 * (std::pow(10.0, m / 2595.0) - 1);
    }
    return fmax * u;
}

// ---------------------------------------------------------------- moduli
Processor engineProcessor(const Params& p, const NoiseProfile* profile) {
    const bool hasProf = profile && profile->valid();
    const NoiseProfile prof = hasProf ? *profile : NoiseProfile();
    return [p, prof, hasProf](std::vector<std::vector<float>>& block, double fs, size_t, size_t, std::string& err) {
        if (block.empty()) { err = "no audio"; return false; }
        render(block, fs, p, layoutFor(int(block.size())), hasProf ? &prof : nullptr);
        return true;
    };
}

Processor spectralRepair(int mode, double strength, double refSeconds) {
    return [mode, strength, refSeconds](std::vector<std::vector<float>>& block, double fs, size_t a, size_t b,
                                        std::string& err) {
        const double s = std::clamp(strength, 0.0, 1.0);
        const size_t L = block.empty() ? 0 : block[0].size();
        if (mode == kPattern) {
            const size_t len = b - a;
            const size_t xf = std::max<size_t>(1, std::min<size_t>(size_t(0.020 * fs), len / 4));
            long long src;
            if (a >= len + xf) src = (long long)(a - len);
            else if (b + len + xf <= L) src = (long long)b;
            else { err = "not enough audio around the selection: select a shorter piece"; return false; }
            for (auto& x : block) {
                const std::vector<float> orig = x;
                for (size_t i = 0; i < len; ++i) {
                    double w = 1;
                    if (i < xf) w = double(i) / xf;
                    if (len - i < xf) w = std::min(w, double(len - i) / xf);
                    w = std::sin(0.5 * kPi * w);
                    const double rep = orig[size_t(src + (long long)i)];
                    const double ori = orig[a + i];
                    const double wet = rep * w + ori * std::sqrt(std::max(0.0, 1 - w * w));
                    x[a + i] = float(ori + (wet - ori) * s);
                }
            }
            return true;
        }
        const int n = fftSize(fs), H = n / 4, B = n / 2 + 1;
        const std::vector<double> w = sqrtHann(n);
        RealFft fft(n);
        const double ref = std::max(0.05, refSeconds) * fs;
        std::vector<long long> starts;
        for (long long st = -n + H; st < (long long)L; st += H) starts.push_back(st);
        const size_t F = starts.size();
        auto center = [&](size_t f) { return double(starts[f]) + n / 2.0; };
        std::vector<int> role(F, 0);  // 1 dentro, 2 prima, 3 dopo
        int nb = 0, na = 0, ni = 0;
        for (size_t f = 0; f < F; ++f) {
            const double c = center(f);
            if (starts[f] < 0 || starts[f] + n > (long long)L) {
                if (c >= double(a) - H && c <= double(b) + H) role[f] = 1;
            } else if (c >= double(a) - H && c <= double(b) + H) role[f] = 1;
            else if (c <= double(a) - n / 2.0 - H && c >= double(a) - ref - n / 2.0) role[f] = 2;
            else if (c >= double(b) + n / 2.0 + H && c <= double(b) + ref + n / 2.0) role[f] = 3;
            nb += role[f] == 2; na += role[f] == 3; ni += role[f] == 1;
        }
        if (ni == 0) return true;
        if (nb == 0 && na == 0) { err = "not enough audio around the selection to learn from"; return false; }
        std::mt19937 rng(12345);
        std::uniform_real_distribution<double> ph(0, 2 * kPi);
        std::vector<double> buf(static_cast<size_t>(n));
        std::vector<cplx> X(static_cast<size_t>(B));
        for (auto& x : block) {
            // spettri di riferimento (media delle potenze in dB) prima e dopo
            std::vector<std::vector<cplx>> S(F);
            std::vector<double> rb(size_t(B), 0.0), ra(size_t(B), 0.0);
            for (size_t f = 0; f < F; ++f) {
                if (role[f] == 0) continue;
                for (int j = 0; j < n; ++j) {
                    const long long i = starts[f] + j;
                    buf[size_t(j)] = (i >= 0 && i < (long long)L) ? x[size_t(i)] * w[size_t(j)] : 0.0;
                }
                fft.forward(buf.data(), X.data());
                if (role[f] == 2) for (int k = 0; k < B; ++k) rb[size_t(k)] += std::log(std::norm(X[size_t(k)]) + 1e-30);
                if (role[f] == 3) for (int k = 0; k < B; ++k) ra[size_t(k)] += std::log(std::norm(X[size_t(k)]) + 1e-30);
                if (role[f] == 1) S[f] = X;
            }
            if (nb) for (auto& v : rb) v /= nb;
            if (na) for (auto& v : ra) v /= na;
            if (!nb) rb = ra;
            if (!na) ra = rb;
            // fotogrammi dentro: rifatti e risommati sopra il tratto (sottraendo il vecchio contributo)
            std::vector<double> y(L, 0.0), old(L, 0.0);
            for (size_t f = 0; f < F; ++f) {
                if (role[f] != 1) continue;
                std::vector<cplx>& Y = S[f];
                const double u = std::clamp((center(f) - double(a)) / std::max(1.0, double(b - a)), 0.0, 1.0);
                std::vector<cplx> O = Y;
                for (int k = 0; k < B; ++k) {
                    const double tl = rb[size_t(k)] * (1 - u) + ra[size_t(k)] * u;  // log-potenza attesa
                    const double cur = std::log(std::norm(Y[size_t(k)]) + 1e-30);
                    if (mode == kAttenuate) {
                        if (cur > tl) Y[size_t(k)] *= std::exp(0.5 * (tl - cur) * s);
                    } else {  // REPLACE: modulo atteso, fase nuova
                        const double mag = std::exp(0.5 * (cur * (1 - s) + tl * s));
                        const double phase = s > 0.5 ? ph(rng) : std::arg(Y[size_t(k)]);
                        Y[size_t(k)] = std::polar(mag, phase);
                    }
                }
                fft.inverse(Y.data(), buf.data());
                std::vector<double> ob(static_cast<size_t>(n));
                fft.inverse(O.data(), ob.data());
                for (int j = 0; j < n; ++j) {
                    const long long i = starts[f] + j;
                    if (i < 0 || i >= (long long)L) continue;
                    y[size_t(i)] += buf[size_t(j)] * w[size_t(j)] * 0.5;
                    old[size_t(i)] += ob[size_t(j)] * w[size_t(j)] * 0.5;
                }
            }
            for (size_t i = 0; i < L; ++i) x[i] = float(x[i] + (y[i] - old[i]));
        }
        return true;
    };
}

Processor gain(double db) {
    const double g = dbToLin(db);
    return [g](std::vector<std::vector<float>>& block, double, size_t a, size_t b, std::string&) {
        for (auto& x : block) for (size_t i = a; i < b; ++i) x[i] = float(x[i] * g);
        return true;
    };
}

Processor normalize(double peakDb) {
    return [peakDb](std::vector<std::vector<float>>& block, double, size_t a, size_t b, std::string& err) {
        double pk = 0;
        for (auto& x : block) for (size_t i = a; i < b; ++i) pk = std::max(pk, double(std::fabs(x[i])));
        if (pk < 1e-9) { err = "the selection is silent"; return false; }
        const double g = dbToLin(peakDb) / pk;
        for (auto& x : block) for (size_t i = a; i < b; ++i) x[i] = float(x[i] * g);
        return true;
    };
}

Processor fade(bool in) {
    return [in](std::vector<std::vector<float>>& block, double, size_t a, size_t b, std::string&) {
        const double len = std::max<size_t>(1, b - a);
        for (auto& x : block)
            for (size_t i = a; i < b; ++i) {
                double u = (double(i - a) + 0.5) / len;
                if (!in) u = 1 - u;
                x[i] = float(x[i] * (0.5 - 0.5 * std::cos(kPi * u)));
            }
        return true;
    };
}

Processor silence() {
    return [](std::vector<std::vector<float>>& block, double, size_t a, size_t b, std::string&) {
        for (auto& x : block) std::fill(x.begin() + long(a), x.begin() + long(b), 0.f);
        return true;
    };
}

Processor invert() {
    return [](std::vector<std::vector<float>>& block, double, size_t a, size_t b, std::string&) {
        for (auto& x : block) for (size_t i = a; i < b; ++i) x[i] = -x[i];
        return true;
    };
}

NoiseProfile learnProfile(const Document& d, const Selection& sel) {
    NoiseProfile np;
    if (d.empty()) return np;
    size_t s0, s1;
    if (!selRange(sel, d.fs(), d.frames(), s0, s1)) return np;
    const int n = fftSize(d.fs()), H = n / 4, B = n / 2 + 1;
    if (s1 - s0 < size_t(n)) return np;
    const std::vector<double> w = sqrtHann(n);
    RealFft fft(n);
    std::vector<double> buf(static_cast<size_t>(n)), acc(size_t(B), 0.0);
    std::vector<cplx> X(static_cast<size_t>(B));
    const double norm = 2.0 / n;
    long long cnt = 0;
    for (size_t st = s0; st + size_t(n) <= s1; st += size_t(H)) {
        for (int c = 0; c < d.channels(); ++c) {
            const std::vector<float>& x = d.audio()[size_t(c)];
            for (int j = 0; j < n; ++j) buf[size_t(j)] = x[st + size_t(j)] * w[size_t(j)];
            fft.forward(buf.data(), X.data());
            for (int k = 0; k < B; ++k) acc[size_t(k)] += norm * std::norm(X[size_t(k)]) / d.channels();
        }
        ++cnt;
    }
    np.fs = d.fs();
    np.n = n;
    np.db.resize(size_t(B));
    for (int k = 0; k < B; ++k) np.db[size_t(k)] = float(powToDb(acc[size_t(k)] / double(cnt)));
    return np;
}

}  // namespace edit
}  // namespace restauro
