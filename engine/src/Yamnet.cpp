#include "restauro/Yamnet.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <thread>

#include "restauro/Platform.h"
#include "restauro/Fft.h"

namespace restauro {

namespace {

const double kPiY = 3.14159265358979323846;
// Strati 1..14: passo della convoluzione (MobileNet v1 come in YAMNet)
const int kStride[15] = {0, 2, 1, 2, 1, 2, 1, 2, 1, 1, 1, 1, 1, 2, 1};
const int kOut[15] = {0, 32, 64, 128, 128, 256, 256, 512, 512, 512, 512, 512, 512, 1024, 1024};

bool fileExists(const std::string& p) { return platform::isFile(p); }
std::string dirOf(const std::string& p) { return platform::dirOf(p); }

// Riempimento "SAME" di TensorFlow per kernel 3: quante righe/colonne prima del bordo.
int padBefore(int n, int s) { int out = (n + s - 1) / s; int t = std::max((out - 1) * s + 3 - n, 0); return t / 2; }

double besselI0(double x) {
    double s = 1, t = 1;
    for (int k = 1; k < 40; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; if (t < 1e-12 * s) break; }
    return s;
}

}  // namespace

std::string findYamnetModel(const std::string& exePath) {
    if (const char* e = std::getenv("RESTAURO_MODEL")) if (fileExists(e)) return e;
    std::string d = dirOf(exePath);
    for (const std::string& c : {d + "/yamnet.fcpm", d + "/../models/yamnet.fcpm", d + "/../Resources/yamnet.fcpm"})
        if (fileExists(c)) return c;
    // copia condivisa: quella di RESTAURO, poi quella di FCP PRECISION (stesso modello)
    std::vector<std::string> dirs;
    const std::string dd = platform::dataDir();
    if (!dd.empty()) dirs.push_back(dd);
#if defined(__APPLE__)
    dirs.push_back("/Library/Application Support/FCP RESTAURO");
    if (const char* h = std::getenv("HOME")) dirs.push_back(std::string(h) + "/Library/Application Support/FCP PRECISION");
    dirs.push_back("/Library/Application Support/FCP PRECISION");
#endif
#if defined(_WIN32)
    if (const char* pf = std::getenv("ProgramFiles")) dirs.push_back(std::string(pf) + "/FCP RESTAURO/app/resources");
#elif !defined(__APPLE__)
    if (const char* u = std::getenv("HOME")) dirs.push_back(std::string(u) + "/.local/share/fcp-restauro/app/resources");
#endif
    for (const std::string& m : dirs)
        if (fileExists(m + "/yamnet.fcpm")) return m + "/yamnet.fcpm";
    return "";
}

int Yamnet::index(const std::string& name) const {
    for (size_t i = 0; i < names_.size(); ++i) if (names_[i] == name) return int(i);
    return -1;
}

bool Yamnet::load(const std::string& path, std::string& err) {
    ok_ = false;
    std::ifstream f(platform::fsPath(path), std::ios::binary);
    if (!f) { err = "model not found: " + path; return false; }
    auto u32 = [&f]() { uint32_t v = 0; f.read(reinterpret_cast<char*>(&v), 4); return v; };  // little endian (Mac, PC)
    char magic[4];
    f.read(magic, 4);
    if (!f || std::memcmp(magic, "FCPM", 4) != 0 || u32() != 1) { err = "invalid model format"; return false; }
    uint32_t count = u32();
    std::map<std::string, std::vector<float>> T;
    for (uint32_t i = 0; i < count && f; ++i) {
        uint32_t nl = u32();
        if (nl > 256) { err = "damaged model"; return false; }
        std::string name(nl, '\0');
        f.read(&name[0], nl);
        uint32_t nd = u32();
        size_t n = 1;
        for (uint32_t k = 0; k < nd; ++k) n *= u32();
        if (n > 4u * 1024 * 1024) { err = "damaged model"; return false; }
        std::vector<float> v(n);
        f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n * 4));
        T[name] = std::move(v);
    }
    if (!f) { err = "incomplete model"; return false; }
    auto take = [&](const std::string& k, size_t n, std::vector<float>& dst) {
        auto it = T.find(k);
        if (it == T.end() || it->second.size() != n) { err = "missing or wrong-size tensor: " + k; return false; }
        dst = std::move(it->second);
        return true;
    };
    if (!take("l1.w", 9 * 32, w1_) || !take("l1.b", 32, b1_)) return false;
    layers_.clear();
    for (int i = 2; i <= 14; ++i) {
        Layer L;
        L.stride = kStride[i]; L.cin = kOut[i - 1]; L.cout = kOut[i];
        std::string p = "l" + std::to_string(i) + ".";
        if (!take(p + "dw", size_t(9 * L.cin), L.dw) || !take(p + "dwb", size_t(L.cin), L.dwb) ||
            !take(p + "pw", size_t(L.cin) * size_t(L.cout), L.pw) || !take(p + "pwb", size_t(L.cout), L.pwb)) return false;
        layers_.push_back(std::move(L));
    }
    if (!take("logits.w", size_t(1024) * kClasses, lw_) || !take("logits.b", kClasses, lb_)) return false;

    names_.clear();
    std::ifstream nf(platform::fsPath(dirOf(path) + "/yamnet-classes.txt"));
    for (std::string line; std::getline(nf, line);) { if (!line.empty() && line.back() == '\r') line.pop_back(); names_.push_back(line); }
    if (names_.size() != size_t(kClasses)) { err = "missing class names (yamnet-classes.txt)"; return false; }
    ok_ = true;
    return true;
}

// Ricampionamento a 16 kHz: interpolazione sinc con finestra di Kaiser (beta 10), taglio a 7,6 kHz.
std::vector<float> Yamnet::resampleTo16k(const AudioBuffer& in) {
    const size_t n = in.frames();
    std::vector<float> mono(n);
    for (size_t i = 0; i < n; ++i) mono[i] = 0.5f * (in.l[i] + in.r[i]);
    const double fs = in.sampleRate, ratio = fs / 16000.0;
    if (std::fabs(ratio - 1) < 1e-9) return mono;
    const double fc = 7600.0 / fs;                  // frequenza di taglio normalizzata all'ingresso
    const int half = int(std::ceil(16.0 / fc));     // 32 attraversamenti dello zero per lato
    const double beta = 10, i0b = besselI0(beta);
    // tabella del nucleo a passo fine (1/256 di campione) per non calcolare sin e Bessel per ogni prodotto
    const int R = 256;
    std::vector<float> table(size_t(half * R + 1));
    for (int k = 0; k <= half * R; ++k) {
        double d = double(k) / R, x = 2 * fc * d;
        double sinc = d == 0 ? 1 : std::sin(kPiY * x) / (kPiY * x);
        double r = d / half, w = r < 1 ? besselI0(beta * std::sqrt(1 - r * r)) / i0b : 0;
        table[size_t(k)] = float(2 * fc * sinc * w);
    }
    const size_t m = size_t(double(n) / ratio);
    std::vector<float> out(m);
    for (size_t o = 0; o < m; ++o) {
        double t = double(o) * ratio;
        long c = long(std::floor(t));
        double acc = 0;
        for (long k = c - half + 1; k <= c + half; ++k) {
            if (k < 0 || k >= long(n)) continue;
            double d = std::fabs(t - double(k)) * R;
            size_t a = size_t(d);
            if (a >= size_t(half * R)) continue;
            double fr = d - double(a);
            acc += mono[size_t(k)] * (table[a] + (table[a + 1] - table[a]) * fr);
        }
        out[o] = float(acc);
    }
    return out;
}

// Log-mel come YAMNet: finestre da 25 ms (400 campioni, Hann periodica), passo 10 ms, FFT 512,
// 64 bande mel (scala HTK) fra 125 e 7500 Hz, log(mel + 0,001).
std::vector<float> Yamnet::logMel(const std::vector<float>& x, int& frames) {
    frames = x.size() < 400 ? 0 : int(1 + (x.size() - 400) / 160);
    std::vector<float> out(size_t(frames) * 64);
    if (!frames) return out;
    auto hz2mel = [](double f) { return 1127.0 * std::log(1 + f / 700.0); };
    std::vector<double> W(257 * 64, 0.0);
    const double lo = hz2mel(125), hi = hz2mel(7500);
    for (int b = 1; b < 257; ++b) {
        double sm = hz2mel(8000.0 * b / 256);
        for (int m = 0; m < 64; ++m) {
            double e0 = lo + (hi - lo) * m / 65, e1 = lo + (hi - lo) * (m + 1) / 65, e2 = lo + (hi - lo) * (m + 2) / 65;
            W[size_t(b * 64 + m)] = std::max(0.0, std::min((sm - e0) / (e1 - e0), (e2 - sm) / (e2 - e1)));
        }
    }
    std::vector<double> win(400);
    for (int i = 0; i < 400; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2 * kPiY * i / 400);
    Fft fft(512);
    std::vector<std::complex<double>> buf(512);
    double mag[257];
    for (int fI = 0; fI < frames; ++fI) {
        const float* s = x.data() + size_t(fI) * 160;
        for (int i = 0; i < 512; ++i) buf[size_t(i)] = i < 400 ? std::complex<double>(s[i] * win[size_t(i)], 0) : 0.0;
        fft.transform(buf.data());
        for (int b = 0; b < 257; ++b) mag[b] = std::abs(buf[size_t(b)]);
        for (int m = 0; m < 64; ++m) {
            double e = 0;
            for (int b = 1; b < 257; ++b) e += mag[b] * W[size_t(b * 64 + m)];
            out[size_t(fI) * 64 + size_t(m)] = float(std::log(e + 0.001));
        }
    }
    return out;
}

// Rete: conv 3x3 passo 2 (32), 13 blocchi depthwise 3x3 + pointwise 1x1 (normalizzazione gia' fusa, ReLU),
// media globale, classificatore lineare 1024 -> 521, sigmoide.
void Yamnet::infer(const float* patch, float* out) const {
    int H = 96, Wd = 64;
    int oh = (H + 1) / 2, ow = (Wd + 1) / 2;
    std::vector<float> a(size_t(oh) * size_t(ow) * 32), b;
    {
        int ph = padBefore(H, 2), pw = padBefore(Wd, 2);
        for (int y = 0; y < oh; ++y)
            for (int x = 0; x < ow; ++x) {
                float* o = &a[(size_t(y) * size_t(ow) + size_t(x)) * 32];
                for (int c = 0; c < 32; ++c) o[c] = b1_[size_t(c)];
                for (int i = 0; i < 3; ++i) {
                    int iy = y * 2 + i - ph; if (iy < 0 || iy >= H) continue;
                    for (int j = 0; j < 3; ++j) {
                        int ix = x * 2 + j - pw; if (ix < 0 || ix >= Wd) continue;
                        float v = patch[iy * Wd + ix];
                        const float* w = &w1_[size_t(i * 3 + j) * 32];
                        for (int c = 0; c < 32; ++c) o[c] += v * w[c];
                    }
                }
                for (int c = 0; c < 32; ++c) o[c] = std::max(0.0f, o[c]);
            }
        H = oh; Wd = ow;
    }
    std::vector<float> d;
    for (const Layer& L : layers_) {
        const int s = L.stride, C = L.cin;
        oh = (H + s - 1) / s; ow = (Wd + s - 1) / s;
        int ph = padBefore(H, s), pw = padBefore(Wd, s);
        d.assign(size_t(oh) * size_t(ow) * size_t(C), 0.0f);
        for (int y = 0; y < oh; ++y)
            for (int x = 0; x < ow; ++x) {
                float* o = &d[(size_t(y) * size_t(ow) + size_t(x)) * size_t(C)];
                std::memcpy(o, L.dwb.data(), size_t(C) * 4);
                for (int i = 0; i < 3; ++i) {
                    int iy = y * s + i - ph; if (iy < 0 || iy >= H) continue;
                    for (int j = 0; j < 3; ++j) {
                        int ix = x * s + j - pw; if (ix < 0 || ix >= Wd) continue;
                        const float* v = &a[(size_t(iy) * size_t(Wd) + size_t(ix)) * size_t(C)];
                        const float* w = &L.dw[size_t(i * 3 + j) * size_t(C)];
                        for (int c = 0; c < C; ++c) o[c] += v[c] * w[c];
                    }
                }
                for (int c = 0; c < C; ++c) o[c] = std::max(0.0f, o[c]);
            }
        const int P = oh * ow, CO = L.cout;
        b.assign(size_t(P) * size_t(CO), 0.0f);
        for (int p = 0; p < P; ++p) {
            float* o = &b[size_t(p) * size_t(CO)];
            std::memcpy(o, L.pwb.data(), size_t(CO) * 4);
            const float* v = &d[size_t(p) * size_t(C)];
            for (int ci = 0; ci < C; ++ci) {
                float x = v[ci];
                if (x == 0.0f) continue;  // dopo la ReLU molti valori sono zero
                const float* w = &L.pw[size_t(ci) * size_t(CO)];
                for (int co = 0; co < CO; ++co) o[co] += x * w[co];
            }
            for (int co = 0; co < CO; ++co) o[co] = std::max(0.0f, o[co]);
        }
        a.swap(b);
        H = oh; Wd = ow;
    }
    float emb[1024];
    const int P = H * Wd;
    for (int c = 0; c < 1024; ++c) { double s = 0; for (int p = 0; p < P; ++p) s += a[size_t(p) * 1024 + size_t(c)]; emb[c] = float(s / P); }
    for (int k = 0; k < kClasses; ++k) out[k] = lb_[size_t(k)];
    for (int c = 0; c < 1024; ++c) {
        float x = emb[c];
        if (x == 0.0f) continue;
        const float* w = &lw_[size_t(c) * kClasses];
        for (int k = 0; k < kClasses; ++k) out[k] += x * w[k];
    }
    for (int k = 0; k < kClasses; ++k) out[k] = float(1.0 / (1.0 + std::exp(-double(out[k]))));
}

Yamnet::Result Yamnet::classify(const AudioBuffer& in, int maxPatches, int threads) const {
    Result r;
    r.mean.assign(kClasses, 0.0f);
    r.max.assign(kClasses, 0.0f);
    if (!ok_) return r;
    int frames = 0;
    std::vector<float> mel = logMel(resampleTo16k(in), frames);
    int total = frames / 96;
    if (total == 0 && frames > 0) total = 1;  // brano piu' corto di 0,96 s: una finestra completata con il minimo
    if (total == 0) return r;
    std::vector<int> starts;
    int use = maxPatches > 0 ? std::min(total, maxPatches) : total;
    for (int k = 0; k < use; ++k) starts.push_back(int(int64_t(k) * total / use) * 96);
    r.patches = use;
    r.perPatch.assign(size_t(use) * kClasses, 0.0f);
    float floorV = std::log(0.001f);
    auto work = [&](int t, int nt) {
        std::vector<float> patch(96 * 64);
        for (int k = t; k < use; k += nt) {
            for (int f = 0; f < 96; ++f)
                for (int m = 0; m < 64; ++m) {
                    int src = starts[size_t(k)] + f;
                    patch[size_t(f * 64 + m)] = src < frames ? mel[size_t(src) * 64 + size_t(m)] : floorV;
                }
            infer(patch.data(), &r.perPatch[size_t(k) * kClasses]);
        }
    };
    int nt = threads > 0 ? threads : int(std::max(1u, std::thread::hardware_concurrency()));
    nt = std::min(nt, use);
    std::vector<std::thread> pool;
    for (int t = 1; t < nt; ++t) pool.emplace_back(work, t, nt);
    work(0, nt);
    for (auto& th : pool) th.join();
    for (int k = 0; k < use; ++k)
        for (int c = 0; c < kClasses; ++c) {
            float v = r.perPatch[size_t(k) * kClasses + size_t(c)];
            r.mean[size_t(c)] += v / float(use);
            r.max[size_t(c)] = std::max(r.max[size_t(c)], v);
        }
    return r;
}

}  // namespace restauro
