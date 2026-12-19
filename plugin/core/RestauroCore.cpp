// FCP RESTAURO - nucleo del plugin (vedi RestauroCore.h).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include "RestauroCore.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "Account.h"
#include "Spectrum.h"
#include "restauro/Json.h"
#include "restauro/Platform.h"
#include "restauro/Yamnet.h"

namespace restauro {

namespace {
std::string b64(const float* a, size_t first, size_t n, size_t mask) {
    // n campioni float32 (little endian) dal ring a, poi codificati in base64
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string raw(n * 4, '\0');
    for (size_t i = 0; i < n; ++i) std::memcpy(&raw[i * 4], &a[(first + i) & mask], 4);
    std::string o;
    o.reserve((raw.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < raw.size(); i += 3) {
        const unsigned v = (unsigned char)raw[i] << 16 | (unsigned char)raw[i + 1] << 8 | (unsigned char)raw[i + 2];
        o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += T[v & 63];
    }
    if (i < raw.size()) {
        const unsigned v = (unsigned char)raw[i] << 16 | (i + 1 < raw.size() ? (unsigned char)raw[i + 1] << 8 : 0);
        o += T[v >> 18]; o += T[(v >> 12) & 63];
        o += i + 1 < raw.size() ? T[(v >> 6) & 63] : '=';
        o += '=';
    }
    return o;
}
double toDb(double lin) { return lin > 1e-12 ? 20.0 * std::log10(lin) : -240.0; }
void atomicMax(std::atomic<double>& a, double v) {
    double cur = a.load(std::memory_order_relaxed);
    while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {}
}
const char* kStates[] = {"idle", "listening", "analyzing", "ready", "error"};
// la curva del profilo per l'interfaccia: 160 punti da 20 Hz a fs/2, in scala logaritmica (potenza per bin: il
// rumore bianco a -40 dBFS vale -40 in ogni punto)
std::string profileCurve(const NoiseProfile& p) {
    std::string s = "[";
    if (p.valid()) {
        const int B = int(p.db.size());
        const double top = p.fs / 2;
        for (int i = 0; i < 160; ++i) {
            const double f0 = 20 * std::pow(top / 20, i / 160.0), f1 = 20 * std::pow(top / 20, (i + 1) / 160.0);
            int k0 = std::clamp(int(f0 * p.n / p.fs), 1, B - 1), k1 = std::clamp(int(f1 * p.n / p.fs), k0, B - 1);
            double m = 0;
            for (int k = k0; k <= k1; ++k) m += std::pow(10.0, p.db[size_t(k)] / 10.0);
            m /= double(k1 - k0 + 1);
            char b[24];
            std::snprintf(b, sizeof b, "%s%.1f", i ? "," : "", m > 1e-30 ? 10 * std::log10(m) : -200.0);
            s += b;
        }
    }
    return s + "]";
}
int moduleAnchor() { return 0; }
}  // namespace

RestauroCore::RestauroCore(const std::string& format, int module) : format_(format), module_(module), link_(std::make_shared<UiLink>()) {
    Params def;
    for (int i = 0; i < kNumParams; ++i) vals_[i].store(def[i]);
    if (module_ >= 0) {
        vals_[moduleOnParam(module_)].store(1.0);
        host_ = moduleParams(module_);
        for (int i : {pMix, pOutput, pDelta}) host_.push_back(i);
        engine_.setOnly(module_);
    } else
        for (int k = 0; k < kNumParams; ++k) host_.push_back(hostOrder(k));
    for (int i : host_) has_[i] = true;
    for (auto& m : mod_) m.store(0.0);
    for (auto& e : ev_) e.store(0);
    rIL_.assign(kRing, 0.f); rIR_.assign(kRing, 0.f); rOL_.assign(kRing, 0.f); rOR_.assign(kRing, 0.f);
    link_->core = this;
    account::startupOnce(versionTag());
    timer_ = std::thread([this] { timerLoop(); });
}

RestauroCore::~RestauroCore() {
    {
        std::lock_guard<std::mutex> g(link_->m);
        link_->core = nullptr;
    }
    aCancel_.store(true);
    if (worker_.joinable()) worker_.join();
    running_.store(false);
    if (timer_.joinable()) timer_.join();
    spec_.store(nullptr);
    specOwner_.reset();
}

std::string RestauroCore::versionTag() const { return std::string(kRestauroVersion) + " (" + format_ + (module_ >= 0 ? std::string(" ") + moduleName(module_) : std::string()) + ")"; }

// ---------------------------------------------------------------- spettro
Spectrum* RestauroCore::spectrum() {
    if (module_ >= 0) return nullptr;
    std::lock_guard<std::mutex> g(specMx_);
    if (!specOwner_) {
        specOwner_ = std::make_unique<Spectrum>(platform::modulePath(reinterpret_cast<const void*>(&moduleAnchor)));
        specOwner_->prepare(fs_, nch_, std::max(16, maxBlock_));
        spec_.store(specOwner_.get(), std::memory_order_release);
    }
    return specOwner_.get();
}
void RestauroCore::attachEditor(std::function<void(const std::string&)> fn) {
    editorPage_.store(true);
    if (Spectrum* s = spectrum()) s->attach(std::move(fn));
}
void RestauroCore::detachEditor() {
    if (Spectrum* s = spec_.load()) s->detach();
}
void RestauroCore::handleEditor(const std::string& json) {
    if (Spectrum* s = spectrum()) s->handle(json, account::unlocked());
}

// ---------------------------------------------------------------- audio
void RestauroCore::prepare(double fs, int maxBlock, int channels) {
    fs_ = fs > 0 ? fs : 48000;
    maxBlock_ = std::max(16, maxBlock);
    nch_ = std::clamp(channels, 1, kMaxCh);
    layout_ = layoutFor(nch_);
    Params p0;  // parametri prima di prepare: il motore parte gia' fermo sui valori giusti (nessuna rampa all'avvio)
    for (int i = 0; i < kNumParams; ++i) p0[i] = vals_[i].load();
    engine_.setParams(p0);
    engine_.setBypass(!account::unlocked() || hostBypass_.load());
    engine_.prepare(fs_, layout_, maxBlock_);
    work_.assign(size_t(nch_) * size_t(maxBlock_), 0.f);
    ptr_.assign(size_t(nch_), nullptr);
    for (int c = 0; c < nch_; ++c) ptr_[size_t(c)] = work_.data() + size_t(c) * size_t(maxBlock_);
    // cattura per l'assistente: si ferma ogni ascolto in corso (la frequenza puo' essere cambiata)
    capturing_.store(false);
    if (aState_.load() == 1) aState_.store(0);
    capMax_ = size_t(kCaptureSecs * fs_);
    capL_.assign(capMax_, 0.f);
    capR_.assign(capMax_, 0.f);
    capN_.store(0);
    appliedGen_ = gen_.load();
    outMsAcc_ = 0;
    if (Spectrum* s = spec_.load()) s->prepare(fs_, nch_, maxBlock_);
    if (uiOpen_.load()) emitLayout();
}

void RestauroCore::reset() { engine_.reset(); outMsAcc_ = 0; }

void RestauroCore::process(const float* const* in, float* const* out, int nch, int n) {
    if (n <= 0) return;
    if (nch != nch_ || work_.empty()) {  // l'host non ha chiamato prepare con questi canali: passa senza toccare
        for (int c = 0; c < nch; ++c) if (out[c] != in[c]) std::memmove(out[c], in[c], size_t(n) * sizeof(float));
        return;
    }
    for (int done = 0; done < n;) {  // blocchi piu' lunghi di maxBlock: a pezzi
        const int len = std::min(n - done, maxBlock_);
        const unsigned g = gen_.load(std::memory_order_acquire);
        if (g != appliedGen_) {
            Params p;
            for (int i = 0; i < kNumParams; ++i) p[i] = vals_[i].load(std::memory_order_relaxed);
            engine_.setParams(p);
            appliedGen_ = g;
        }
        const bool locked = !account::unlocked();
        locked_.store(locked, std::memory_order_relaxed);
        const int* pi = orderPerm(inOrder_.load(std::memory_order_relaxed), nch_);
        const int* po = orderPerm(outOrder_.load(std::memory_order_relaxed), nch_);
        // ingresso nell'ordine interno (SMPTE)
        double ipk = 0;
        for (int c = 0; c < nch_; ++c) {
            const float* s = in[pi ? pi[c] : c] + done;
            float* d = ptr_[size_t(c)];
            std::memcpy(d, s, size_t(len) * sizeof(float));
            for (int i = 0; i < len; ++i) ipk = std::max(ipk, double(std::fabs(d[i])));
        }
        // SCOPE e assistente: ingresso della coppia frontale
        const unsigned long long w0 = ringW_.load(std::memory_order_relaxed);
        const int r = nch_ > 1 ? 1 : 0;
        for (int i = 0; i < len; ++i) {
            const size_t k = size_t((w0 + unsigned(i)) & (kRing - 1));
            rIL_[k] = ptr_[0][i]; rIR_[k] = ptr_[size_t(r)][i];
        }
        if (capturing_.load(std::memory_order_relaxed)) {
            const size_t c0 = capN_.load(std::memory_order_relaxed);
            const size_t m = std::min(size_t(len), capMax_ - c0);
            std::memcpy(capL_.data() + c0, ptr_[0], m * sizeof(float));
            std::memcpy(capR_.data() + c0, ptr_[size_t(r)], m * sizeof(float));
            capN_.store(c0 + m, std::memory_order_release);
            if (c0 + m >= capMax_) capturing_.store(false);  // pieno: l'orologio avvia l'analisi
        }
        const bool bypass = locked || hostBypass_.load(std::memory_order_relaxed);
        Spectrum* sp = spec_.load(std::memory_order_acquire);
        if (sp && !locked) {
            sp->transport(tValid_, tPlay_, tPos_ + done, tMus_.after(done / fs_));
            if (!hostBypass_.load(std::memory_order_relaxed)) sp->input(ptr_.data(), nch_, len);
        }
        // anche in bypass l'audio passa dal motore (Active forzato a 0): stessa latenza, nessun salto nella DAW
        engine_.setBypass(bypass);
        engine_.process(ptr_.data(), len);
        if (sp && !locked) sp->output(ptr_.data(), nch_, len);
        for (int c = 0; c < nch_; ++c) std::memcpy(out[po ? po[c] : c] + done, ptr_[size_t(c)], size_t(len) * sizeof(float));
        double ms = 0, opk = 0;
        for (int i = 0; i < len; ++i) {
            const size_t k = size_t((w0 + unsigned(i)) & (kRing - 1));
            const float L = ptr_[0][i], R = ptr_[size_t(r)][i];
            rOL_[k] = L; rOR_[k] = R;
            ms += 0.5 * (double(L) * L + double(R) * R);
            opk = std::max(opk, double(std::max(std::fabs(L), std::fabs(R))));
        }
        ringW_.store(w0 + unsigned(len), std::memory_order_release);
        {
            const Meters m = engine_.meters();
            if (!bypass)
                for (int k = 0; k < kNumModules; ++k) atomicMax(mod_[k], m.modDb[k]);
            for (int k = 0; k < kNumModules; ++k) ev_[k].store(m.events[k], std::memory_order_relaxed);
            humHz_.store(m.humHz, std::memory_order_relaxed);
            humDb_.store(m.humDb, std::memory_order_relaxed);
            noiseDb_.store(m.noiseDb, std::memory_order_relaxed);
            resDb_.store(m.residualDb, std::memory_order_relaxed);
            levelDb_.store(m.levelDb, std::memory_order_relaxed);
            peakDb_.store(m.peakDb, std::memory_order_relaxed);
            pauseDb_.store(m.pauseDb, std::memory_order_relaxed);
            loudLufs_.store(m.loudLufs, std::memory_order_relaxed);
            voiceHz_.store(m.voiceHz, std::memory_order_relaxed);
            cutHz_.store(m.cutHz, std::memory_order_relaxed);
            lowsDb_.store(m.lowsDb, std::memory_order_relaxed);
            highsDb_.store(m.highsDb, std::memory_order_relaxed);
            bandHz_.store(m.bandHz, std::memory_order_relaxed);
            learning_.store(m.learning, std::memory_order_relaxed);
            hasProfile_.store(m.profile, std::memory_order_relaxed);
            if (m.overload) over_.store(true, std::memory_order_relaxed);
        }
        const double a = std::exp(-double(len) / (0.3 * fs_));  // media di 300 ms (VU)
        outMsAcc_ = ms / len + a * (outMsAcc_ - ms / len);
        outMs_.store(outMsAcc_, std::memory_order_relaxed);
        atomicMax(inPk_, ipk);
        atomicMax(outPk_, opk);
        done += len;
    }
}

// ---------------------------------------------------------------- parametri
void RestauroCore::setParamFromHost(int i, double v) {
    if (i < 0 || i >= kNumParams || !std::isfinite(v)) return;
    const ParamInfo& pi = paramInfo(i);
    v = std::clamp(v, pi.min, pi.max);
    if (vals_[i].load(std::memory_order_relaxed) == v) return;
    vals_[i].store(v, std::memory_order_relaxed);
    gen_.fetch_add(1, std::memory_order_release);
    hostGen_.fetch_add(1, std::memory_order_relaxed);
}

void RestauroCore::setFromUi(int i, double v) {
    if (i < 0 || i >= kNumParams || !std::isfinite(v)) return;
    const ParamInfo& pi = paramInfo(i);
    v = std::clamp(v, pi.min, pi.max);
    vals_[i].store(v, std::memory_order_relaxed);
    gen_.fetch_add(1, std::memory_order_release);
    if (onParamFromUi) onParamFromUi(i, v);
}

// ---------------------------------------------------------------- stato
std::string RestauroCore::saveState() const {
    std::string s = std::string("{\"product\":\"restauro\",\"version\":\"") + kRestauroVersion + "\",\"module\":\"" +
                    (module_ >= 0 ? moduleKey(module_) : "") + "\",\"params\":{";
    for (int i = 0; i < kNumParams; ++i) {
        char b[64];
        std::snprintf(b, sizeof b, "%s\"%s\":%.10g", i ? "," : "", paramInfo(i).id, vals_[i].load());
        s += b;
    }
    s += std::string("},\"inOrder\":\"") + orderKey(inOrder_.load()) + "\",\"outOrder\":\"" + orderKey(outOrder_.load()) + "\",\"bypass\":" +
         (hostBypass_.load() ? "true" : "false");
    // profilo del rumore imparato (LEARN o assistente): resta col progetto
    const NoiseProfile np = engine_.profile();
    if (np.valid()) {
        char b[64];
        std::snprintf(b, sizeof b, ",\"profile\":{\"fs\":%.0f,\"n\":%d,\"db\":[", np.fs, np.n);
        s += b;
        for (size_t k = 0; k < np.db.size(); ++k) {
            std::snprintf(b, sizeof b, "%s%.2f", k ? "," : "", double(np.db[k]));
            s += b;
        }
        s += "]}";
    }
    {
        std::lock_guard<std::mutex> g(mx_);
        if (!uiJson_.empty()) s += ",\"ui\":" + uiJson_;
    }
    if (Spectrum* sp = spec_.load()) {
        const std::string t = sp->saveState();
        if (!t.empty()) s += ",\"spectrum\":" + t;
    }
    return s + "}";
}

bool RestauroCore::loadState(const std::string& json) {
    JsonValue v;
    std::string err;
    if (!JsonValue::parse(json, v, err) || v.type != JsonValue::Object) return false;
    const JsonValue* ps = v.get("params");
    Params def;
    for (int i = 0; i < kNumParams; ++i) {
        double x = def[i];
        if (ps && ps->type == JsonValue::Object) x = ps->number(paramInfo(i).id, def[i]);
        const ParamInfo& pi = paramInfo(i);
        vals_[i].store(std::clamp(x, pi.min, pi.max));
    }
    if (module_ >= 0) {  // il modulo e' sempre acceso, anche con uno stato di RESTAURO intero
        vals_[moduleOnParam(module_)].store(1.0);
        vals_[pActive].store(1.0);
    }
    if (const JsonValue* sp = v.get("spectrum")) if (Spectrum* s = spectrum()) s->loadState(*sp);
    inOrder_.store(orderFromKey(v.string("inOrder", "smpte")));
    outOrder_.store(orderFromKey(v.string("outOrder", "smpte")));
    if (const JsonValue* b = v.get("bypass")) hostBypass_.store(b->type == JsonValue::Bool && b->b);
    if (const JsonValue* pr = v.get("profile"); pr && pr->type == JsonValue::Object) {
        NoiseProfile np;
        np.fs = pr->number("fs", 0);
        np.n = int(pr->number("n", 0));
        if (const JsonValue* d = pr->get("db"); d && d->type == JsonValue::Array)
            for (const JsonValue& x : d->arr) np.db.push_back(float(x.type == JsonValue::Number ? x.num : -200.0));
        if (np.valid()) engine_.setProfile(np);
    }
    {
        std::lock_guard<std::mutex> g(mx_);
        const JsonValue* ui = v.get("ui");
        uiJson_ = ui && ui->type == JsonValue::Object ? jsonDump(*ui) : std::string();
    }
    gen_.fetch_add(1, std::memory_order_release);
    hostGen_.fetch_add(1);
    profileSent_ = false;
    if (uiOpen_.load()) { emitUi(); emitLayout(); }
    return true;
}

// ---------------------------------------------------------------- assistente
void RestauroCore::startAnalysis() {
    std::lock_guard<std::mutex> wg(workerMx_);  // dall'interfaccia e dall'orologio
    if (aState_.load() == 2) return;
    capturing_.store(false);
    const size_t n = capN_.load(std::memory_order_acquire);
    if (n < size_t(2 * fs_)) {
        std::lock_guard<std::mutex> g(aMx_);
        aError_ = "short";
        aState_.store(4);
        return;
    }
    if (worker_.joinable()) worker_.join();
    aCancel_.store(false);
    aProgress_.store(0);
    aState_.store(2);
    // copia della cattura: il thread audio puo' ricominciare ad ascoltare mentre si analizza
    Assistant::Request rq;
    rq.fs = fs_;
    rq.intent = aIntent_;
    rq.strength = aStrength_;
    const bool stereo = nch_ > 1;
    rq.audio.emplace_back(capL_.begin(), capL_.begin() + long(n));
    if (stereo) rq.audio.emplace_back(capR_.begin(), capR_.begin() + long(n));
    worker_ = std::thread([this, rq]() mutable {
        if (!yamnetTried_) {
            yamnetTried_ = true;
            const std::string path = findYamnetModel(platform::modulePath(reinterpret_cast<const void*>(&moduleAnchor)));
            if (!path.empty()) {
                auto y = std::make_unique<Yamnet>();
                std::string e;
                if (y->load(path, e)) yamnet_ = std::move(y);
            }
        }
        rq.yamnet = yamnet_.get();
        rq.progress = [this](double p) { aProgress_.store(p); return !aCancel_.load(); };
        Assistant::Report rep = Assistant::analyse(rq);
        std::lock_guard<std::mutex> g(aMx_);
        if (rep.ok) {
            report_ = std::move(rep);
            reportJson_ = report_.json();
            aState_.store(3);
        } else {
            aError_ = rep.error;
            aState_.store(rep.error == "cancelled" ? 0 : 4);
        }
    });
}

void RestauroCore::applyReport() {
    Assistant::Report rep;
    {
        std::lock_guard<std::mutex> g(aMx_);
        if (aState_.load() != 3) return;
        rep = report_;
    }
    if (rep.profile.valid() && rep.params[pNoiseMode] > 0.5) engine_.setProfile(rep.profile);
    // la catena intera, come un cambio dell'utente (la DAW la registra; Mix, Output e Active restano come sono,
    // tranne Output se l'assistente ha fatto spazio alle creste ricostruite)
    for (int i = 0; i < kNumParams; ++i) {
        if (i == pActive || i == pMix || i == pDelta) continue;
        if (i == pOutput && std::fabs(rep.params[i]) < 0.01) continue;
        if (onGesture) onGesture(i, true);
        setFromUi(i, rep.params[i]);
        if (onGesture) onGesture(i, false);
    }
    hostGen_.fetch_add(1);
    profileSent_ = false;
}

void RestauroCore::emitAssist() {
    std::string s;
    {
        std::lock_guard<std::mutex> g(aMx_);
        const int st = aState_.load();
        char b[256];
        std::snprintf(b, sizeof b, "{\"type\":\"assist\",\"state\":\"%s\",\"progress\":%.3f,\"seconds\":%.2f,\"max\":%.0f,\"intent\":\"%s\",\"strength\":%d",
                      kStates[std::clamp(st, 0, 4)], aProgress_.load(), double(capN_.load()) / fs_, kCaptureSecs, Assistant::intentKey(aIntent_), aStrength_);
        s = b;
        if (st == 3) s += ",\"report\":" + reportJson_;
        if (st == 4) s += ",\"error\":\"" + aError_ + "\"";
    }
    emit(s + "}");
}

// ---------------------------------------------------------------- interfaccia
void RestauroCore::emit(const std::string& json) {
    std::lock_guard<std::mutex> g(emitMx_);
    if (emit_) emit_(json);
}

void RestauroCore::emitParams() {
    std::string s = "{\"type\":\"params\",\"values\":{";
    for (int i = 0; i < kNumParams; ++i) {
        char b[64];
        std::snprintf(b, sizeof b, "%s\"%s\":%.10g", i ? "," : "", paramInfo(i).id, vals_[i].load());
        s += b;
    }
    emit(s + "}}");
}

void RestauroCore::emitLayout() {
    std::string s = std::string("{\"type\":\"layout\",\"key\":\"") + layout_.key + "\",\"channels\":" + std::to_string(nch_) +
                    ",\"inOrder\":\"" + orderKey(inOrder_.load()) + "\",\"outOrder\":\"" + orderKey(outOrder_.load()) + "\",\"orders\":[";
    for (int o = 0; o < kNumOrders; ++o) s += std::string(o ? "," : "") + "{\"key\":\"" + orderKey(o) + "\",\"name\":\"" + orderName(o) + "\"}";
    emit(s + "]}");
}

void RestauroCore::emitUi() {
    std::string ui;
    {
        std::lock_guard<std::mutex> g(mx_);
        ui = uiJson_;
    }
    if (!ui.empty()) emit("{\"type\":\"ui\",\"data\":" + ui + "}");
}

void RestauroCore::emitProfile() {
    const NoiseProfile np = engine_.profile();
    emit(std::string("{\"type\":\"profile\",\"valid\":") + (np.valid() ? "true" : "false") + ",\"learning\":" +
         (learning_.load() ? "true" : "false") + ",\"curve\":" + profileCurve(np) + "}");
}

void RestauroCore::attachUi(std::function<void(const std::string&)> fn) {
    editorPage_.store(false);
    {
        std::lock_guard<std::mutex> g(emitMx_);
        emit_ = std::move(fn);
    }
    hostGenSent_ = hostGen_.load();
    ringR_ = ringW_.load();
    emitParams();
    emitUi();
    emitLayout();
    emitProfile();
    aStateSent_ = -1;
    uiOpen_.store(true);
}

void RestauroCore::detachUi() {
    uiOpen_.store(false);
    std::lock_guard<std::mutex> g(emitMx_);
    emit_ = nullptr;
}

void RestauroCore::handle(const std::string& json) {
    JsonValue v;
    std::string err;
    if (!JsonValue::parse(json, v, err) || v.type != JsonValue::Object) return;
    const std::string type = v.string("type");
    if (type == "info") {
        emit("{\"type\":\"info\",\"params\":" + paramInfosJson() + "}");
        emitParams();
    } else if (type == "set") {
        setFromUi(paramIndex(v.string("id")), v.number("value", 0));
    } else if (type == "begin" || type == "end") {
        const int i = paramIndex(v.string("id"));
        if (i >= 0 && onGesture) onGesture(i, type == "begin");
    } else if (type == "ui") {
        const JsonValue* d = v.get("data");
        if (d && d->type == JsonValue::Object) {
            std::lock_guard<std::mutex> g(mx_);
            uiJson_ = jsonDump(*d);
        }
    } else if (type == "order") {
        if (v.get("in")) inOrder_.store(orderFromKey(v.string("in")));
        if (v.get("out")) outOrder_.store(orderFromKey(v.string("out")));
        emitLayout();
    } else if (type == "assist") {
        const std::string cmd = v.string("cmd");
        if (v.get("intent")) {
            const std::string k = v.string("intent");
            for (int i = 0; i < Assistant::kNumIntents; ++i) if (k == Assistant::intentKey(i)) aIntent_ = i;
        }
        if (v.get("strength")) aStrength_ = std::clamp(int(v.number("strength", 1)), 0, 2);
        if (cmd == "listen") {
            if (aState_.load() == 2) return;
            capN_.store(0);
            aState_.store(1);
            capturing_.store(true);
        } else if (cmd == "analyze") {
            startAnalysis();
        } else if (cmd == "apply") {
            applyReport();
        } else if (cmd == "cancel") {
            capturing_.store(false);
            aCancel_.store(true);
            if (aState_.load() != 2) aState_.store(0);
        }
        aStateSent_ = -1;
    } else if (type == "learn") {
        if (v.boolean("on", false)) engine_.startLearn();
        else engine_.stopLearn();
    } else if (type == "profile") {
        if (v.string("cmd") == "clear") {
            NoiseProfile empty;
            engine_.setProfile(empty);
        }
        profileSent_ = false;
    }
}

void RestauroCore::timerLoop() {
    using clock = std::chrono::steady_clock;
    auto next = clock::now();
    while (running_.load()) {
        next += std::chrono::milliseconds(33);
        std::this_thread::sleep_until(next);
        if (clock::now() > next + std::chrono::milliseconds(200)) next = clock::now();
        if (Spectrum* sp = spec_.load()) sp->tick();
        // ascolto finito (20 s pieni): parte l'analisi anche con l'interfaccia chiusa
        if (aState_.load() == 1 && !capturing_.load() && capN_.load() >= capMax_ && capMax_ > 0) startAnalysis();
        if (!uiOpen_.load()) { ringR_ = ringW_.load(); inPk_.store(0); outPk_.store(0); continue; }
        const unsigned hg = hostGen_.load();
        if (hg != hostGenSent_) { hostGenSent_ = hg; emitParams(); }
        // assistente: stato, avanzamento, secondi ascoltati
        {
            const int st = aState_.load();
            const double pr = st == 1 ? double(capN_.load()) / fs_ : aProgress_.load();
            if (st != aStateSent_ || ((st == 1 || st == 2) && std::fabs(pr - aProgSent_) > 0.01)) {
                aStateSent_ = st;
                aProgSent_ = pr;
                emitAssist();
            }
        }
        // profilo del rumore: quando cambia (LEARN finito, assistente, progetto)
        const bool lr = learning_.load(), hp = hasProfile_.load();
        if (!profileSent_ || lr != learningSent_ || hp != hpSent_) {
            learningSent_ = lr;
            hpSent_ = hp;
            profileSent_ = true;
            emitProfile();
        }
        // misure (picchi e lavoro dei moduli: massimo dall'ultima lettura)
        std::string s = "{\"type\":\"meters\",\"m\":{";
        char b[320];
        std::snprintf(b, sizeof b, "\"inPeakDb\":%.2f,\"outPeakDb\":%.2f,\"outRmsDb\":%.2f,\"latency\":%d,\"humHz\":%.3f,\"humDb\":%.1f,"
                      "\"noiseDb\":%.1f,\"residualDb\":%.1f,",
                      toDb(inPk_.exchange(0)), toDb(outPk_.exchange(0)), outMs_.load() > 1e-24 ? 10 * std::log10(outMs_.load()) : -240.0,
                      engine_.latency(), humHz_.load(), humDb_.load(), noiseDb_.load(), resDb_.load());
        s += b;
        // dinamica e timbro (LEVEL, PAUSES, TONE)
        std::snprintf(b, sizeof b, "\"levelDb\":%.2f,\"peakDb\":%.2f,\"pauseDb\":%.2f,\"loudLufs\":%.1f,\"voiceHz\":%.1f,\"cutHz\":%.1f,"
                      "\"lowsDb\":%.2f,\"highsDb\":%.2f,\"bandHz\":%.0f,",
                      levelDb_.load(), peakDb_.load(), pauseDb_.load(), loudLufs_.load(), voiceHz_.load(), cutHz_.load(), lowsDb_.load(),
                      highsDb_.load(), bandHz_.load());
        s += b;
        s += "\"mod\":[";
        for (int k = 0; k < kNumModules; ++k) {
            std::snprintf(b, sizeof b, "%s%.2f", k ? "," : "", mod_[k].exchange(0));
            s += b;
        }
        s += "],\"events\":[";
        for (int k = 0; k < kNumModules; ++k) {
            std::snprintf(b, sizeof b, "%s%lld", k ? "," : "", ev_[k].load());
            s += b;
        }
        std::snprintf(b, sizeof b, "],\"learning\":%s,\"profile\":%s,\"overload\":%s,\"locked\":%s}}", lr ? "true" : "false", hp ? "true" : "false",
                      over_.exchange(false) ? "true" : "false", locked_.load() ? "true" : "false");
        s += b;
        emit(s);
        // audio per lo SCOPE (al massimo mezzo secondo per volta; se l'interfaccia resta indietro si salta avanti)
        const unsigned long long w = ringW_.load(std::memory_order_acquire);
        if (w - ringR_ > kRing / 2) ringR_ = w - kRing / 4;
        const size_t n = size_t(std::min<unsigned long long>(w - ringR_, (unsigned long long)(fs_ * 0.5)));
        if (n > 0) {
            const size_t first = size_t(ringR_);
            std::string a = "{\"type\":\"audio\",\"sr\":" + std::to_string(int(fs_)) + ",\"il\":\"" + b64(rIL_.data(), first, n, kRing - 1) +
                            "\",\"ir\":\"" + b64(rIR_.data(), first, n, kRing - 1) + "\",\"ol\":\"" + b64(rOL_.data(), first, n, kRing - 1) +
                            "\",\"or\":\"" + b64(rOR_.data(), first, n, kRing - 1) + "\"}";
            ringR_ += n;
            emit(a);
        }
    }
}

}  // namespace restauro
