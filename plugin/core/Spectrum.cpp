// FCP RESTAURO - lo SPETTRO dentro la DAW (vedi Spectrum.h).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include "Spectrum.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <random>

#include "Account.h"
#include "restauro/Wav.h"

namespace restauro {

namespace {
constexpr double kMaxMinutes = 60;  // oltre, la registrazione si ferma da sola
namespace fs = std::filesystem;
fs::path captureDir() { return fs::u8path(account::dir()) / "Captures"; }
}  // namespace

Spectrum::Spectrum(const std::string& modulePath) {
    svc_ = std::make_unique<EditService>([this](const std::string& s) { emit(s); }, modulePath, EditService::kHost);
    std::random_device rd;
    char b[40];
    std::snprintf(b, sizeof b, "%08x%08x", rd(), rd());
    uid_ = b;
}

Spectrum::~Spectrum() {
    detach();
    svc_.reset();
    delete pending_.exchange(nullptr);
    delete trash_.exchange(nullptr);
    delete cur_;
}

void Spectrum::prepare(double rate, int channels, int maxBlock) {
    if (armed_.load() && (rate != fs_.load() || channels != nch_.load())) { armed_.store(false); rec_.store(false); }
    fs_.store(rate);
    nch_.store(channels);
    aud_.assign(size_t(std::max(16, maxBlock)) * 2, 0.f);
}

// ---------------------------------------------------------------- thread audio
void Spectrum::input(float* const* ch, int nch, int n) {
    blocks_.fetch_add(1, std::memory_order_relaxed);
    hValid_.store(tValid_, std::memory_order_relaxed);
    hPlay_.store(tValid_ && tPlay_, std::memory_order_relaxed);
    hPos_.store(tPos_, std::memory_order_relaxed);

    if (armed_.load(std::memory_order_acquire)) {
        bool rec = rec_.load(std::memory_order_relaxed);
        const bool go = tValid_ ? tPlay_ : true;  // una DAW senza trasporto: si registra finche' non si preme STOP
        if (rec && (!go || (tValid_ && tPos_ != expect_) || nch != int(ring_.size()))) {
            armed_.store(false);
            done_.store(true, std::memory_order_release);
        } else if (go) {
            if (!rec) {
                rec = true;
                recStart_.store(tValid_ ? tPos_ : kNoPos);
                recMus_ = tValid_ ? tMus_ : HostMusic();
                rec_.store(true);
            }
            const size_t w = ringW_.load(std::memory_order_relaxed), r = ringR_.load(std::memory_order_acquire);
            if (ringMask_ + 1 - (w - r) >= size_t(n)) {
                for (int c = 0; c < nch; ++c)
                    for (int i = 0; i < n; ++i) ring_[size_t(c)][(w + size_t(i)) & ringMask_] = ch[c][i];
                ringW_.store(w + size_t(n), std::memory_order_release);
            } else {  // rendering molto piu' veloce del tempo reale: meglio fermarsi che lasciare un buco
                gap_.store(true);
                armed_.store(false);
                done_.store(true, std::memory_order_release);
            }
            expect_ = tPos_ + n;
        }
        return;
    }

    // documento nuovo: si prende solo se il vecchio si puo' posare (lo libera l'orologio)
    Doc* old = nullptr;
    if (pending_.load(std::memory_order_relaxed) && !trash_.load(std::memory_order_acquire)) {
        if (Doc* d = pending_.exchange(nullptr, std::memory_order_acq_rel)) { old = cur_; cur_ = d; }
    }
    const long long st = start_.load(std::memory_order_relaxed);
    const bool on = inTrack_.load(std::memory_order_relaxed) && cur_ && cur_->a && !cur_->a->empty() && cur_->fs == fs_.load(std::memory_order_relaxed) &&
                    st != kNoPos && tValid_ && tPlay_;
    if (on || mix_ > 0) {
        const double step = 1.0 / (0.003 * fs_.load(std::memory_order_relaxed));
        const auto& a = *cur_->a;
        const long long len = (long long)a[0].size(), p0 = tPos_ - st;
        const std::vector<std::vector<float>>* b = old && old->a && !old->a->empty() && old->a->size() == a.size() ? old->a.get() : nullptr;
        const int m = std::min(nch, int(a.size()));
        double mix = mix_;
        for (int i = 0; i < n; ++i) {
            const long long p = p0 + i;
            const bool in = on && p >= 0 && p < len;
            mix = in ? std::min(1.0, mix + step) : std::max(0.0, mix - step);
            if (p < 0 || p >= len) { mix = 0; continue; }
            if (mix <= 0) continue;
            const float g = float(mix), k = b ? float(i) / float(n) : 1.f;  // modifica appena applicata: dissolvenza nel blocco
            for (int c = 0; c < m; ++c) {
                float x = a[size_t(c)][size_t(p)];
                if (b && size_t(p) < (*b)[size_t(c)].size()) x = (*b)[size_t(c)][size_t(p)] * (1 - k) + x * k;
                ch[c][i] += g * (x - ch[c][i]);
            }
        }
        mix_ = mix;
    }
    if (old) trash_.store(old, std::memory_order_release);
}

void Spectrum::output(float* const* ch, int nch, int n) {
    if (size_t(n) * 2 > aud_.size()) return;
    float* l = aud_.data();
    float* r = l + aud_.size() / 2;
    if (!svc_->renderAudition(l, r, n)) return;
    for (int c = 0; c < nch; ++c) {
        if (nch == 1) for (int i = 0; i < n; ++i) ch[0][i] = 0.5f * (l[i] + r[i]);
        else if (c < 2) std::memcpy(ch[c], c ? r : l, size_t(n) * sizeof(float));
        else std::memset(ch[c], 0, size_t(n) * sizeof(float));
    }
}

// ---------------------------------------------------------------- fuori dal thread audio
void Spectrum::emit(const std::string& s) {
    std::lock_guard<std::mutex> g(emitMx_);
    if (emit_) emit_(s);
}
void Spectrum::attach(std::function<void(const std::string&)> f) {
    {
        std::lock_guard<std::mutex> g(emitMx_);
        emit_ = std::move(f);
        hostSent_.clear();
    }
}
void Spectrum::detach() {
    std::lock_guard<std::mutex> g(emitMx_);
    emit_ = nullptr;
}

double Spectrum::recordedSeconds() const { return rec_.load() ? double(ringW_.load()) / fs_.load() : 0; }

void Spectrum::arm() {
    if (armed_.load() || rec_.load()) return;
    const double rate = fs_.load();
    size_t len = 1;
    while (double(len) < rate * 8) len <<= 1;  // 8 secondi di margine
    ring_.assign(size_t(std::max(1, nch_.load())), std::vector<float>(len, 0.f));
    ringMask_ = len - 1;
    ringW_.store(0);
    ringR_.store(0);
    take_.assign(ring_.size(), {});
    recStart_.store(kNoPos);
    done_.store(false);
    gap_.store(false);
    armed_.store(true, std::memory_order_release);
}

void Spectrum::finish() {
    done_.store(false);
    rec_.store(false);
    const size_t n = take_.empty() ? 0 : take_[0].size();
    if (gap_.exchange(false)) emit("{\"type\":\"error\",\"cmd\":\"capture\",\"message\":\"the DAW was rendering faster than real time: play the track normally to capture it\"}");
    if (n < size_t(fs_.load() * 0.1)) {
        take_.clear();
        if (n) emit("{\"type\":\"error\",\"cmd\":\"capture\",\"message\":\"nothing captured: press CAPTURE, then play the track\"}");
        return;
    }
    start_.store(recStart_.load());
    { std::lock_guard<std::mutex> g(gridMx_); grid_ = recMus_; }
    missing_.store(false);
    inTrack_.store(true);
    svc_->setAudio(std::move(take_), fs_.load(), "Captured track", start_.load() == kNoPos ? -1 : double(start_.load()) / fs_.load());
    take_.clear();
}

void Spectrum::publish() {
    const unsigned rev = svc_->revision();
    if (rev == revSent_) return;
    revSent_ = rev;
    auto* d = new Doc{svc_->audio(), svc_->sampleRate()};
    delete pending_.exchange(d, std::memory_order_acq_rel);
}

void Spectrum::tick() {
    delete trash_.exchange(nullptr, std::memory_order_acq_rel);
    const unsigned b = blocks_.load();
    idle_ = b == blocksSeen_ ? idle_ + 1 : 0;
    blocksSeen_ = b;
    svc_->setHostRunning(idle_ < 10);
    if (rec_.load() || done_.load()) {
        const bool end = done_.load(std::memory_order_acquire);
        const size_t w = ringW_.load(std::memory_order_acquire);
        size_t r = ringR_.load();
        for (size_t c = 0; c < take_.size() && c < ring_.size(); ++c)
            for (size_t i = r; i < w; ++i) take_[c].push_back(ring_[c][i & ringMask_]);
        ringR_.store(w, std::memory_order_release);
        if (end) finish();
        else if (!take_.empty() && double(take_[0].size()) > kMaxMinutes * 60 * fs_.load()) { armed_.store(false); finish(); }
        else if (idle_ > 15) { armed_.store(false); finish(); }  // alcune DAW, da ferme, non chiamano piu' il plugin
    }
    publish();
    emitHost(false);
}

// griglia della cattura: tempo, posizione in semiminime al primo campione, una battuta, metro. null se la DAW non li da'
std::string Spectrum::gridJson() {
    HostMusic m;
    { std::lock_guard<std::mutex> g(gridMx_); m = grid_; }
    if (!m.valid()) return "null";
    char b[200];
    std::snprintf(b, sizeof b, "{\"tempo\":%.6f,\"ppq\":%.9f,\"bar\":%.9f,\"num\":%d,\"den\":%d}", m.tempo, m.ppq, m.hasBar ? m.bar : 0.0,
                  m.hasSig ? m.num : 4, m.hasSig ? m.den : 4);
    return b;
}

void Spectrum::emitHost(bool force) {
    const double rate = fs_.load();
    const long long st = start_.load();
    const bool play = hPlay_.load() && idle_ < 10;
    char b[400], at[40] = "null";  // start: secondo del progetto dove comincia la cattura (il righello dell'editor)
    if (st != kNoPos) std::snprintf(at, sizeof at, "%.6f", double(st) / rate);
    std::snprintf(b, sizeof b,
                  "{\"type\":\"host\",\"armed\":%s,\"recording\":%s,\"seconds\":%.1f,\"inTrack\":%s,\"timeline\":%s,\"playing\":%s,\"t\":%.3f,\"missing\":%s,\"rate\":%s,\"start\":%s,\"grid\":",
                  armed_.load() || rec_.load() ? "true" : "false", rec_.load() ? "true" : "false", recordedSeconds(), inTrack_.load() ? "true" : "false",
                  st != kNoPos ? "true" : "false", play ? "true" : "false", st != kNoPos && play ? double(hPos_.load() - st) / rate : -1.0,
                  missing_.load() ? "true" : "false", svc_->sampleRate() == rate ? "true" : "false", at);
    const std::string s = std::string(b) + gridJson() + "}";
    if (!force && hostSent_ == s) return;
    hostSent_ = s;
    emit(s);
}

void Spectrum::handle(const std::string& json, bool unlocked) {
    JsonValue v;
    std::string err;
    if (!JsonValue::parse(json, v, err)) return;
    const std::string cmd = v.string("cmd");
    if (cmd == "hello") { svc_->handle(json); svc_->handle("{\"cmd\":\"reload\"}"); hostSent_.clear(); return; }
    if (!unlocked) return;
    if (cmd == "capture") {
        if (v.boolean("on", true)) arm();
        else if (rec_.load()) { armed_.store(false); done_.store(true); }
        else armed_.store(false);
    } else if (cmd == "inTrack") inTrack_.store(v.boolean("on", true));
    else svc_->handle(json);
}

// ---------------------------------------------------------------- stato nel progetto
// L'audio lavorato sta in un file a parte (Captures/), nel progetto c'e' il suo nome: i progetti restano leggeri.
// Un file nuovo per ogni versione, mai cancellati da soli: un progetto salvato prima deve ritrovare il suo.
std::string Spectrum::saveState() {
    std::lock_guard<std::mutex> g(stMx_);
    const unsigned rev = svc_->revision();
    auto a = svc_->audio();
    if ((!a || a->empty() || (*a)[0].empty()) && file_.empty()) return "";
    if (a && !a->empty() && !(*a)[0].empty() && (file_.empty() || rev != fileRev_)) {
        std::error_code ec;
        fs::create_directories(captureDir(), ec);
        const std::string name = uid_ + "-" + std::to_string(rev) + ".wav";
        WavData w;
        w.sampleRate = svc_->sampleRate();
        w.ch = *a;
        w.bits = 32;
        w.isFloat = true;
        std::string err;
        if (writeWav((captureDir() / name).u8string(), w, 32, err)) { file_ = name; fileRev_ = rev; }
    }
    char b[120], at[40] = "null";  // null: registrata senza posizione nel progetto
    if (start_.load() != kNoPos) std::snprintf(at, sizeof at, "%lld", start_.load());
    std::snprintf(b, sizeof b, "\",\"start\":%s,\"inTrack\":%s,\"grid\":", at, inTrack_.load() ? "true" : "false");
    return "{\"file\":\"" + file_ + b + gridJson() + "}";
}

void Spectrum::loadState(const JsonValue& v) {
    if (v.type != JsonValue::Object) return;
    const std::string name = v.string("file");
    if (name.empty() || name.find_first_of("/\\:") != std::string::npos || name.find("..") != std::string::npos) return;
    std::lock_guard<std::mutex> g(stMx_);
    const JsonValue* at = v.get("start");
    start_.store(at && at->type == JsonValue::Number ? (long long)at->num : kNoPos);
    inTrack_.store(v.boolean("inTrack", true));
    {
        HostMusic m;  // progetti salvati prima della griglia: niente, il righello resta in minuti e secondi
        const JsonValue* gr = v.get("grid");
        auto num = [&](const char* k, double d) { const JsonValue* x = gr->get(k); return x && x->type == JsonValue::Number ? x->num : d; };
        if (gr && gr->type == JsonValue::Object && num("tempo", 0) > 0) {
            m.tempo = num("tempo", 0); m.ppq = num("ppq", 0); m.bar = num("bar", 0);
            m.num = std::max(1, int(num("num", 4))); m.den = std::max(1, int(num("den", 4)));
            m.hasPos = m.hasBar = m.hasSig = true;
        }
        std::lock_guard<std::mutex> g(gridMx_);
        grid_ = m;
    }
    if (name == file_ && svc_->revision() == fileRev_) return;  // e' gia' quello aperto: la cronologia resta
    WavData w;
    std::string err;
    file_ = name;
    if (!readWav((captureDir() / name).u8string(), w, err) || w.frames() == 0) { missing_.store(true); fileRev_ = svc_->revision(); return; }
    missing_.store(false);
    svc_->setAudio(std::move(w.ch), w.sampleRate, "Captured track", start_.load() == kNoPos ? -1 : double(start_.load()) / w.sampleRate);
    fileRev_ = svc_->revision();
    publish();
}

}  // namespace restauro
