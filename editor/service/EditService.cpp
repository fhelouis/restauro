// FCP RESTAURO - servizio dell'EDITOR (vedi EditService.h). Comandi e risposte in JSON.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only (vedi LICENSE.txt e NOTICE.txt)
//
// Comandi:  hello | open {path} | view {id,t0,t1,cols,rows,ch,scale} | play {from,to?} | stop | seek {t}
//           apply {module, params?, sel, label} | preview {module, params?, sel} | undo | redo | jump {pos}
//           sources (le altre tracce catturate nella stessa DAW: riferimento di bleed) | learn {sel, what: noise|ambience|eq} | cancel | assist {intent, strength, sel?} | save {path, bits} | quit
// Eventi:   hello, loaded, view, pos, state, busy, progress, history, learned, assist, saved, error
//
// sel = {t0, t1, f0, f1, shapes:[[[t,f],...],...], ch:[...]} (vedi edit::Selection)
// Moduli di apply/preview: engine (i 14 moduli del motore, "params": {id: valore}), repair {mode, strength},
// gain {db}, normalize {peak}, fadein, fadeout, silence, invert; isolate {voice, rest}, ambience {mode, level},
// rustle {sens, red, top}, bleed {ref: percorso del file o "#n" di sources, amount, red}, center {center, sides, focus},
// deconstruct {tonal, noise, hits}, wow {mode, amount}, recovery {mode, cut, top, level}, timepitch {time, pitch, mode},
// eqmatch {ref: 54 valori, amount, range}, interpolate, loudness {target, ceiling}, azimuth {mode, delay, level},
// phase {mode, angle}; feedback {sens, red}, dropouts {sens, max}, guitar {squeak, pick, amp, sens}, contour {start, mid, end, range},
// align {ref, mode, offset}, eq {lowCut, lowHz, lowDb, midHz, midDb, midOct, highHz, highDb, highCut}, channels {mode, width, balance},
// signal {kind, mode, hz, level}. Comando similar {sel, sens}: evento similar {list:[[spostamento, somiglianza],...]}. assist con "isolate": true isola la voce, riascolta e poi pulisce.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#elif defined(RESTAURO_MINIAUDIO)
// servizio dell'app su Windows e Linux: uscita audio e lettura di MP3 e FLAC con miniaudio (MIT-0 / pubblico dominio)
#ifdef _WIN32
#define NOMINMAX
#endif
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#include "miniaudio.h"
#endif

#include "EditService.h"
#include "restauro/Assistant.h"
#include "restauro/Edit.h"
#include "restauro/Json.h"
#include "restauro/Platform.h"
#include "restauro/Restauro.h"
#include "restauro/Separate.h"
#include "restauro/Wav.h"
#include "restauro/Yamnet.h"


namespace restauro {

struct EditService::Impl {
std::function<void(const std::string&)> out_;
std::mutex outMx;
void emit(const std::string& line) {
    std::lock_guard<std::mutex> g(outMx);
    if (out_) out_(line);
}
static std::string q(const std::string& s) { return JsonWriter::quote(s); }
static std::string num(double v) {
    if (!std::isfinite(v)) return "0";
    char b[40];
    std::snprintf(b, sizeof b, "%.10g", v);  // i tempi dei file lunghi vogliono tante cifre
    return b;
}
void error(const std::string& msg, const std::string& cmd = "") {
    emit("{\"type\":\"error\",\"cmd\":" + q(cmd) + ",\"message\":" + q(msg) + "}");
}

static std::string base64(const unsigned char* d, size_t n) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve((n + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < n; i += 3) {
        const unsigned v = (unsigned(d[i]) << 16) | (unsigned(d[i + 1]) << 8) | d[i + 2];
        o += t[v >> 18]; o += t[(v >> 12) & 63]; o += t[(v >> 6) & 63]; o += t[v & 63];
    }
    if (i < n) {
        unsigned v = unsigned(d[i]) << 16;
        if (i + 1 < n) v |= unsigned(d[i + 1]) << 8;
        o += t[v >> 18]; o += t[(v >> 12) & 63];
        o += i + 1 < n ? t[(v >> 6) & 63] : '=';
        o += '=';
    }
    return o;
}

// ---------------------------------------------------------------- lettura dei file
static bool readAny(const std::string& path, WavData& w, std::string& err) {
    std::string ext;
    const size_t dot = path.find_last_of('.');
    if (dot != std::string::npos) ext = path.substr(dot + 1);
    for (auto& c : ext) c = char(std::tolower((unsigned char)c));
    if (ext == "wav" || ext == "wave") return readWav(path, w, err);
#ifdef __APPLE__
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, (const UInt8*)path.c_str(), CFIndex(path.size()), false);
    ExtAudioFileRef f = nullptr;
    OSStatus st = ExtAudioFileOpenURL(url, &f);
    CFRelease(url);
    if (st || !f) { err = "this file cannot be read"; return false; }
    AudioStreamBasicDescription src = {};
    UInt32 sz = sizeof src;
    ExtAudioFileGetProperty(f, kExtAudioFileProperty_FileDataFormat, &sz, &src);
    const int nch = int(src.mChannelsPerFrame);
    if (nch < 1 || src.mSampleRate <= 0) { ExtAudioFileDispose(f); err = "this file has no audio"; return false; }
    AudioStreamBasicDescription dst = {};
    dst.mSampleRate = src.mSampleRate;
    dst.mFormatID = kAudioFormatLinearPCM;
    dst.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    dst.mChannelsPerFrame = UInt32(nch);
    dst.mBitsPerChannel = 32;
    dst.mFramesPerPacket = 1;
    dst.mBytesPerFrame = dst.mBytesPerPacket = UInt32(4 * nch);
    ExtAudioFileSetProperty(f, kExtAudioFileProperty_ClientDataFormat, sizeof dst, &dst);
    w.sampleRate = src.mSampleRate;
    w.ch.assign(size_t(nch), {});
    w.bits = src.mBitsPerChannel ? int(src.mBitsPerChannel) : 24;
    std::vector<float> buf(size_t(4096 * nch));
    for (;;) {
        AudioBufferList bl;
        bl.mNumberBuffers = 1;
        bl.mBuffers[0].mNumberChannels = UInt32(nch);
        bl.mBuffers[0].mDataByteSize = UInt32(buf.size() * 4);
        bl.mBuffers[0].mData = buf.data();
        UInt32 frames = 4096;
        if (ExtAudioFileRead(f, &frames, &bl) || frames == 0) break;
        for (int c = 0; c < nch; ++c)
            for (UInt32 i = 0; i < frames; ++i) w.ch[size_t(c)].push_back(buf[size_t(i) * size_t(nch) + size_t(c)]);
    }
    ExtAudioFileDispose(f);
    if (w.frames() == 0) { err = "this file has no audio"; return false; }
    return true;
#elif defined(RESTAURO_MINIAUDIO)
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 0, 0);
    ma_decoder dec;
#ifdef _WIN32
    const ma_result opened = ma_decoder_init_file_w(platform::fsPath(path).c_str(), &cfg, &dec);
#else
    const ma_result opened = ma_decoder_init_file(path.c_str(), &cfg, &dec);
#endif
    if (opened != MA_SUCCESS) { err = "this file cannot be read (WAV, MP3 and FLAC on this system)"; return false; }
    const int nch = int(dec.outputChannels);
    w.sampleRate = double(dec.outputSampleRate);
    w.ch.assign(size_t(nch), {});
    w.bits = 24;
    std::vector<float> buf(size_t(4096 * nch));
    for (;;) {
        ma_uint64 got = 0;
        const ma_result r = ma_decoder_read_pcm_frames(&dec, buf.data(), 4096, &got);
        for (int c = 0; c < nch; ++c)
            for (ma_uint64 i = 0; i < got; ++i) w.ch[size_t(c)].push_back(buf[size_t(i) * size_t(nch) + size_t(c)]);
        if (r != MA_SUCCESS || got == 0) break;
    }
    ma_decoder_uninit(&dec);
    if (w.frames() == 0) { err = "this file has no audio"; return false; }
    return true;
#else
    err = "only WAV files on this system for now";
    return false;
#endif
}

// ---------------------------------------------------------------- riproduzione
struct Player {
    std::mutex mx;                                   // protegge src (il thread audio prova senza aspettare)
    std::shared_ptr<const std::vector<std::vector<float>>> src;  // audio che suona
    double fs = 48000, offset = 0;                   // offset: secondi del documento dove comincia src
    std::atomic<long long> pos{0}, end{-1};
    std::atomic<bool> playing{false};
    std::atomic<float> peakL{0}, peakR{0};
    void render(float* l, float* r, int n) {
        std::unique_lock<std::mutex> g(mx, std::try_to_lock);
        if (!g.owns_lock() || !playing.load() || !src || src->empty()) {
            std::memset(l, 0, sizeof(float) * size_t(n));
            if (r != l) std::memset(r, 0, sizeof(float) * size_t(n));
            return;
        }
        const auto& a = *src;
        const long long N = (long long)a[0].size(), e = end.load() >= 0 ? std::min(end.load(), N) : N;
        long long p = pos.load();
        float pl = peakL.load(), pr = peakR.load();
        for (int i = 0; i < n; ++i, ++p) {
            float L = 0, R = 0;
            if (p < e) {
                L = a[0][size_t(p)];
                R = a.size() > 1 ? a[1][size_t(p)] : L;
            }
            l[i] = L;
            if (r != l) r[i] = R;
            pl = std::max(pl, std::fabs(L));
            pr = std::max(pr, std::fabs(R));
        }
        peakL.store(pl); peakR.store(pr);
        pos.store(p);
        if (p >= e) playing.store(false);
    }
};

#ifdef __APPLE__
class Output {
public:
    explicit Output(Player& p) : p_(p) {}
    ~Output() { close(); }
    bool open(double fs) {
        if (unit_ && fs == fs_) return true;
        close();
        AudioComponentDescription d = {kAudioUnitType_Output, kAudioUnitSubType_DefaultOutput, kAudioUnitManufacturer_Apple, 0, 0};
        AudioComponent c = AudioComponentFindNext(nullptr, &d);
        if (!c || AudioComponentInstanceNew(c, &unit_) != noErr) { unit_ = nullptr; return false; }
        AudioStreamBasicDescription f = {};
        f.mSampleRate = fs;
        f.mFormatID = kAudioFormatLinearPCM;
        f.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
        f.mBytesPerPacket = 4; f.mFramesPerPacket = 1; f.mBytesPerFrame = 4; f.mChannelsPerFrame = 2; f.mBitsPerChannel = 32;
        AURenderCallbackStruct cb = {&Output::cb, this};
        if (AudioUnitSetProperty(unit_, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f) ||
            AudioUnitSetProperty(unit_, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb) ||
            AudioUnitInitialize(unit_) || AudioOutputUnitStart(unit_)) {
            close();
            return false;
        }
        fs_ = fs;
        return true;
    }
    void close() {
        if (!unit_) return;
        AudioOutputUnitStop(unit_);
        AudioUnitUninitialize(unit_);
        AudioComponentInstanceDispose(unit_);
        unit_ = nullptr;
    }

private:
    static OSStatus cb(void* self, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 n, AudioBufferList* io) {
        auto* o = static_cast<Output*>(self);
        float* l = static_cast<float*>(io->mBuffers[0].mData);
        float* r = io->mNumberBuffers > 1 ? static_cast<float*>(io->mBuffers[1].mData) : l;
        o->p_.render(l, r, int(n));
        return noErr;
    }
    Player& p_;
    AudioUnit unit_ = nullptr;
    double fs_ = 0;
};
#elif defined(RESTAURO_MINIAUDIO)
class Output {
public:
    explicit Output(Player& p) : p_(p) {}
    ~Output() { close(); }
    bool open(double fs) {
        if (open_ && fs == fs_) return true;
        close();
        ma_device_config c = ma_device_config_init(ma_device_type_playback);
        c.playback.format = ma_format_f32;
        c.playback.channels = 2;
        c.sampleRate = ma_uint32(fs);
        c.dataCallback = &Output::cb;
        c.pUserData = this;
        if (ma_device_init(nullptr, &c, &dev_) != MA_SUCCESS) return false;
        open_ = true;
        if (ma_device_start(&dev_) != MA_SUCCESS) { close(); return false; }
        fs_ = fs;
        return true;
    }
    void close() {
        if (open_) ma_device_uninit(&dev_);
        open_ = false;
    }

private:
    static void cb(ma_device* d, void* out, const void*, ma_uint32 n) {
        auto* o = static_cast<Output*>(d->pUserData);
        float* io = static_cast<float*>(out);
        float l[512], r[512];
        for (ma_uint32 done = 0; done < n;) {
            const int len = int(std::min<ma_uint32>(n - done, 512));
            o->p_.render(l, r, len);
            for (int i = 0; i < len; ++i) {
                io[2 * (done + ma_uint32(i))] = l[i];
                io[2 * (done + ma_uint32(i)) + 1] = r[i];
            }
            done += ma_uint32(len);
        }
    }
    Player& p_;
    ma_device dev_;
    bool open_ = false;
    double fs_ = 0;
};
#else
class Output {
public:
    explicit Output(Player&) {}
    bool open(double) { return false; }
    void close() {}
};
#endif

// null output: il tempo scorre con un orologio interno
class NullOutput {
public:
    explicit NullOutput(Player& p) : p_(p) {}
    ~NullOutput() { run_ = false; if (th_.joinable()) th_.join(); }
    bool open(double fs) {
        if (th_.joinable()) return true;
        run_ = true;
        th_ = std::thread([this, fs] {
            float l[512], r[512];
            while (run_) {
                p_.render(l, r, 512);
                std::this_thread::sleep_for(std::chrono::microseconds(long(512e6 / fs)));
            }
        });
        return true;
    }

private:
    Player& p_;
    std::atomic<bool> run_{false};
    std::thread th_;
};

// ---------------------------------------------------------------- stato
struct Service {
    edit::Document doc;
    std::mutex docMx;              // il documento: worker e comandi
    std::string path;
    int bits = 24;
    NoiseProfile profile;
    edit::Ambience ambience;
    std::string refKey;            // ultimo riferimento di DE-BLEED letto da file
    std::shared_ptr<const edit::Reference> ref;
    std::shared_ptr<edit::VoiceCache> voice = std::make_shared<edit::VoiceCache>();  // ultima voce separata
    Player player;
    std::unique_ptr<Output> out;
    std::unique_ptr<NullOutput> nullOut;
    bool nullOutput = false, host = false;
    std::atomic<bool> hostRunning{false}, viaDevice{false};  // plugin: da dove esce l'ascolto
    std::atomic<bool> cancel{false};
    Yamnet yamnet;
    bool yamOk = false, yamTried = false;
    std::thread worker;
    std::atomic<bool> busy{false};
};
Service S;
std::string exe_;

static edit::Selection parseSel(const JsonValue* v) {
    edit::Selection s;
    if (!v || v->type != JsonValue::Object) return s;
    s.t0 = v->number("t0", 0); s.t1 = v->number("t1", 0);
    s.f0 = v->number("f0", 0); s.f1 = v->number("f1", 0);
    if (const JsonValue* sh = v->get("shapes"))
        for (auto& poly : sh->arr) {
            std::vector<std::pair<double, double>> p;
            for (auto& pt : poly.arr)
                if (pt.arr.size() >= 2) p.emplace_back(pt.arr[0].num, pt.arr[1].num);
            if (p.size() >= 3) s.shapes.push_back(std::move(p));
        }
    if (const JsonValue* ch = v->get("ch"))
        for (auto& c : ch->arr) s.channels.push_back(int(c.num));
    return s;
}

std::string historyJson() {
    std::string s = "{\"type\":\"history\",\"pos\":" + std::to_string(S.doc.pos()) + ",\"steps\":[";
    for (size_t i = 0; i < S.doc.history().size(); ++i) s += (i ? "," : "") + q(S.doc.history()[i].label);
    auto lc = S.doc.lastChange();
    s += "],\"seconds\":" + num(S.doc.empty() ? 0 : double(S.doc.frames()) / S.doc.fs()) + ",\"frames\":" + std::to_string(S.doc.frames());
    s += ",\"changed\":[" + num(lc.first) + "," + num(lc.second) + "],\"profile\":" + (S.profile.valid() ? "true" : "false") +
         ",\"ambience\":" + (S.ambience.valid() ? "true" : "false") + "}";
    return s;
}

edit::Progress progress(double from = 0, double to = 1) {
    return [this, from, to](double p) {
        emit("{\"type\":\"progress\",\"value\":" + num(from + (to - from) * p) + "}");
        return !S.cancel.load();
    };
}
// selezione disegnata: si tiene solo da quando a quando
static void flatten(edit::Selection& sel) {
    double a = 1e30, b = -1e30;
    for (auto& sh : sel.shapes) for (auto& pt : sh) { a = std::min(a, pt.first); b = std::max(b, pt.first); }
    sel.t0 = std::max(0.0, a); sel.t1 = b; sel.shapes.clear();
}

// ---- tracce catturate nella stessa DAW: ogni plugin con un documento si vede dagli altri
struct Shared { std::mutex mx; std::map<int, Impl*> all; int next = 1; };
static Shared& shared() { static Shared* s = new Shared; return *s; }
int id_ = 0;
std::atomic<double> start_{-1};  // secondi del progetto dove comincia il documento
std::string sourcesJson() {
    Shared& sh = shared();
    std::lock_guard<std::mutex> g(sh.mx);
    std::string s = "{\"type\":\"sources\",\"list\":[";
    bool first = true;
    for (auto& kv : sh.all) {
        if (kv.second == this) continue;
        std::lock_guard<std::mutex> a(kv.second->audioMx);
        if (!kv.second->docAudio || kv.second->docAudio->empty() || (*kv.second->docAudio)[0].empty()) continue;
        s += std::string(first ? "" : ",") + "{\"id\":\"#" + std::to_string(kv.first) + "\",\"seconds\":" +
             num(double((*kv.second->docAudio)[0].size()) / kv.second->docFs) + ",\"start\":" + num(kv.second->start_.load()) + "}";
        first = false;
    }
    return s + "]}";
}
std::shared_ptr<const edit::Reference> reference(const std::string& key, std::string& err) {
    if (key.empty()) { err = "choose the other track first"; return nullptr; }
    if (key[0] == '#') {
        Shared& sh = shared();
        std::lock_guard<std::mutex> g(sh.mx);
        const auto it = sh.all.find(std::atoi(key.c_str() + 1));
        if (it == sh.all.end() || it->second == this) { err = "that track is not open any more: choose another one"; return nullptr; }
        std::lock_guard<std::mutex> a(it->second->audioMx);
        auto r = std::make_shared<edit::Reference>();
        if (it->second->docAudio) r->audio = *it->second->docAudio;
        r->fs = it->second->docFs;
        const double me = start_.load(), he = it->second->start_.load();
        r->start = me >= 0 && he >= 0 ? me - he : 0;
        return r;
    }
    if (S.ref && S.refKey == key) return S.ref;
    WavData w;
    if (!readAny(key, w, err)) return nullptr;
    auto r = std::make_shared<edit::Reference>();
    r->audio = std::move(w.ch);
    r->fs = w.sampleRate;
    S.ref = r;
    S.refKey = key;
    return r;
}
// secondo in cui comincia il blocco dato al modulo: serve a chi legge un'altra traccia allo stesso tempo
static double blockStart(const edit::Selection& sel, double before) {
    double t0 = sel.t1 > sel.t0 ? sel.t0 : 0;
    if (!sel.shapes.empty()) { t0 = 1e30; for (auto& sh : sel.shapes) for (auto& pt : sh) t0 = std::min(t0, pt.first); }
    return std::max(0.0, t0 - before);
}
bool makeProcessor(const JsonValue& c, edit::Selection& sel, edit::Processor& proc, std::string& label, double& ctxB, double& ctxA,
                   edit::Note& note, std::string& err) {
    const std::string m = c.string("module");
    const JsonValue* pv = c.get("params");
    auto P = [&](const char* k, double def) { return pv ? pv->number(k, def) : def; };
    ctxB = 0; ctxA = 0;
    if (m == "engine") {
        Params p;
        for (int k = 0; k < kNumModules; ++k) p[moduleOnParam(k)] = 0;
        p[pDelta] = 0; p[pMix] = 100; p[pOutput] = 0; p[pActive] = 1;
        if (pv)
            for (auto& kv : pv->obj)
                { if (kv.second.type == JsonValue::Number) p.set(kv.first, kv.second.num);
                  else if (kv.second.type == JsonValue::Bool) p.set(kv.first, kv.second.b ? 1 : 0); }
        const bool useProf = p[pNoiseOn] >= 0.5 && p[pNoiseMode] >= 0.5;
        if (useProf && !S.profile.valid()) { err = "learn the noise first: select a piece with only noise and press LEARN"; return false; }
        proc = edit::engineProcessor(p, useProf ? &S.profile : nullptr);
        ctxB = p[pLevelOn] >= 0.5 || p[pPauseOn] >= 0.5 ? 4.0 : 2.5;
        ctxA = 1.0;
    } else if (m == "isolate") {
        proc = edit::voiceIsolate(exe_, P("voice", 0), P("rest", -60), S.voice, progress());
        ctxB = ctxA = 3.0;  // la rete capisce meglio con un po' di contesto
    } else if (m == "rustle") {
        note = std::make_shared<std::string>();
        proc = edit::deRustle(exe_, P("sens", 50) / 100, P("red", 24), P("top", 6000), S.voice, progress(), note);
        ctxB = ctxA = 3.0;
    } else if (m == "bleed") {
        const auto ref = reference(pv ? pv->string("ref") : "", err);
        if (!ref) return false;
        note = std::make_shared<std::string>();
        ctxB = ctxA = 1.0;
        proc = edit::deBleed(ref, P("amount", 100) / 100, P("red", 24), blockStart(sel, ctxB), progress(), note);
    } else if (m == "align") {
        const auto ref = reference(pv ? pv->string("ref") : "", err);
        if (!ref) return false;
        note = std::make_shared<std::string>();
        if (!sel.shapes.empty()) flatten(sel);
        sel.f0 = sel.f1 = 0; sel.channels.clear();  // si sposta il tempo: tutte le frequenze, tutti i canali
        ctxB = ctxA = 1.2;
        proc = edit::alignTo(ref, P("mode", 0) < 0.5, P("offset", 0), blockStart(sel, ctxB), note);
    } else if (m == "feedback") {
        note = std::make_shared<std::string>();
        proc = edit::deFeedback(P("sens", 50) / 100, P("red", 40), note, progress(), sel.t1 > sel.t0 || !sel.shapes.empty());
        ctxB = ctxA = 2.0;
    } else if (m == "dropouts") {
        note = std::make_shared<std::string>();
        proc = edit::dropouts(P("sens", 50) / 100, P("max", 60), note);
        ctxB = ctxA = 0.2;
    } else if (m == "guitar") {
        note = std::make_shared<std::string>();
        proc = edit::guitarDenoise(P("squeak", 18), P("pick", 0), P("amp", 0), P("sens", 50) / 100, note);
        ctxB = ctxA = P("amp", 0) > 0.05 ? 2.5 : 0.5;
    } else if (m == "contour") {
        note = std::make_shared<std::string>();
        sel.f0 = sel.f1 = 0;
        if (!sel.shapes.empty()) flatten(sel);
        ctxB = ctxA = 0.5;
        proc = edit::pitchContour(P("start", 0), P("mid", 0), P("end", 0), P("range", 100) / 100, note, progress());
    } else if (m == "eq") {
        edit::EqCurve e;
        e.lowCut = P("lowCut", 20); e.lowHz = P("lowHz", 150); e.lowDb = P("lowDb", 0); e.midHz = P("midHz", 1000); e.midDb = P("midDb", 0);
        e.midOct = P("midOct", 1); e.highHz = P("highHz", 6000); e.highDb = P("highDb", 0); e.highCut = P("highCut", 20000);
        proc = edit::equalizer(e);
        ctxB = ctxA = 0.2;
    } else if (m == "channels") {
        if (S.doc.channels() != 2) { err = "this module needs a stereo file"; return false; }
        sel.channels.clear();
        proc = edit::channels(int(P("mode", 0)), P("width", 100) / 100, P("balance", 0));
    } else if (m == "signal") {
        if (sel.t1 <= sel.t0 && sel.shapes.empty()) { err = "select where to put it"; return false; }
        if (!sel.shapes.empty()) flatten(sel);
        sel.f0 = sel.f1 = 0; sel.fade = 0.003;
        proc = edit::signal(int(P("kind", 0)), P("hz", 1000), P("level", -20), P("mode", 0) >= 0.5, unsigned(S.doc.pos()) + 1);
    } else if (m == "center") {
        if (S.doc.channels() != 2) { err = "this module needs a stereo file"; return false; }
        proc = edit::centerExtract(P("center", 0), P("sides", -60), P("focus", 50) / 100);
        ctxB = ctxA = 0.5;
    } else if (m == "deconstruct") {
        proc = edit::deconstruct(P("tonal", 0), P("noise", 0), P("hits", 0));
        ctxB = ctxA = 0.5;
    } else if (m == "wow") {
        note = std::make_shared<std::string>();
        proc = edit::wowFlutter(int(P("mode", 0)), P("amount", 100) / 100, note, progress());
        sel.f0 = sel.f1 = 0;  // la velocita' si raddrizza su tutte le frequenze
        if (!sel.shapes.empty()) flatten(sel);
    } else if (m == "recovery") {
        note = std::make_shared<std::string>();
        proc = edit::spectralRecovery(P("mode", 0) < 0.5 ? 0 : P("cut", 8000), P("top", 16000), P("level", 0), note);
        ctxB = ctxA = 0.3;
        // quello che si aggiunge sta sopra il taglio: una selezione di frequenze lo butterebbe via
        sel.f0 = sel.f1 = 0;
        if (!sel.shapes.empty()) flatten(sel);
    } else if (m == "timepitch") {
        const double st = S.host ? 1 : P("time", 100) / 100, pi = P("pitch", 0);  // nella DAW la durata la decide il progetto
        sel.f0 = sel.f1 = 0;
        if (!sel.shapes.empty()) flatten(sel);
        if (std::fabs(st - 1) > 1e-9) { sel.stretch = st; sel.channels.clear(); }
        proc = edit::timePitch(st, pi, P("mode", 0) < 0.5, progress());
        ctxB = ctxA = 0.3;
        note = std::make_shared<std::string>();
        char t[60] = "";
        if (st != 1) std::snprintf(t, sizeof t, "%.4g%%", st * 100);
        if (pi != 0) std::snprintf(t + std::strlen(t), sizeof t - std::strlen(t), "%s%+.4g st", st != 1 ? ", " : "", pi);
        *note = t;
    } else if (m == "ambience") {
        const bool add = P("mode", 0) >= 0.5;
        if (!add && sel.t1 <= sel.t0 && sel.shapes.empty()) { err = "select the hole to fill with room tone"; return false; }
        proc = edit::ambience(add, P("level", 0), S.ambience.valid() ? &S.ambience : nullptr, unsigned(S.doc.pos()) + 1);
        ctxB = ctxA = S.ambience.valid() ? 0 : 12;
    } else if (m == "eqmatch") {
        std::vector<double> ref;
        if (const JsonValue* r = pv ? pv->get("ref") : nullptr) for (auto& x : r->arr) ref.push_back(x.num);
        note = std::make_shared<std::string>();
        proc = edit::eqMatch(ref, P("amount", 100) / 100, P("range", 12), note);
    } else if (m == "interpolate") {
        if (sel.t1 <= sel.t0 && sel.shapes.empty()) { err = "zoom in and select the damaged samples (up to 80 ms)"; return false; }
        if (!sel.shapes.empty()) flatten(sel);
        sel.f0 = sel.f1 = 0; sel.fade = 0;  // il pezzo rotto si rifa' intero
        proc = edit::interpolate();
        ctxB = ctxA = 0.15;
    } else if (m == "loudness") {
        note = std::make_shared<std::string>();
        proc = edit::loudnessTo(P("target", -16), P("ceiling", -1), note);
    } else if (m == "azimuth") {
        note = std::make_shared<std::string>();
        proc = edit::azimuth(P("mode", 0) < 0.5, P("delay", 0), P("level", 0), note);
        ctxB = ctxA = 0.1;
    } else if (m == "phase") {
        note = std::make_shared<std::string>();
        proc = edit::phaseRotate(P("mode", 0) < 0.5, P("angle", 0), note);
        ctxB = ctxA = 0.2;
    } else if (m == "repair") {
        proc = edit::spectralRepair(int(P("mode", 0)), P("strength", 100) / 100.0, P("ref", 250) / 1000.0);
        ctxB = ctxA = std::max(0.3, P("ref", 250) / 1000.0 + 0.2);
        const double len = c.get("sel") ? (c.get("sel")->number("t1", 0) - c.get("sel")->number("t0", 0)) : 0;
        if (int(P("mode", 0)) == edit::kPattern) ctxB = ctxA = std::max(0.3, len + 0.1);
    } else if (m == "gain") proc = edit::gain(P("db", 0));
    else if (m == "normalize") proc = edit::normalize(P("peak", -1));
    else if (m == "fadein") proc = edit::fade(true);
    else if (m == "fadeout") proc = edit::fade(false);
    else if (m == "silence") proc = edit::silence();
    else if (m == "invert") proc = edit::invert();
    else { err = "unknown module " + m; return false; }
    label = c.string("label", m);
    return true;
}

// nel worker. Il calcolo non blocca il documento (finche' busy e' acceso nessuno lo scrive): la vista, l'ascolto e STOP
// continuano anche mentre la rete lavora. Il blocco serve solo per scrivere il risultato.
bool applyStep(const std::string& label, const edit::Selection& sel, const edit::Processor& proc, double ctxB, double ctxA,
               const edit::Note& note, std::string& e) {
    std::vector<std::vector<float>> out;
    size_t s0 = 0, removed = 0;
    if (!S.doc.preview(sel, proc, ctxB, ctxA, out, s0, e, &removed)) return false;
    std::lock_guard<std::mutex> g(S.docMx);
    S.doc.commit(note && !note->empty() ? label + ": " + *note : label, std::move(out), s0, removed);
    refreshDocAudio();
    return true;
}
void startWorker(std::function<void()> fn) {
    if (S.worker.joinable()) S.worker.join();
    S.busy.store(true);
    S.cancel.store(false);
    emit("{\"type\":\"busy\",\"on\":true}");
    S.worker = std::thread([this, fn] {
        fn();
        S.busy.store(false);
        emit("{\"type\":\"busy\",\"on\":false}");
    });
}

void stopPlay() { S.player.playing.store(false); }

void playBuffer(std::shared_ptr<const std::vector<std::vector<float>>> a, double offset, long long from, long long to) {
    {
        std::lock_guard<std::mutex> g(S.player.mx);
        S.player.src = std::move(a);
        S.player.offset = offset;
        S.player.fs = S.doc.fs();
        S.player.pos.store(from);
        S.player.end.store(to);
        S.player.peakL.store(0); S.player.peakR.store(0);
    }
    bool ok = true;
    if (S.host) {
        const bool dev = !S.hostRunning.load();
        if (dev) { if (!S.out) S.out = std::make_unique<Output>(S.player); ok = S.out->open(S.doc.fs()); }
        else if (S.out) S.out->close();
        S.viaDevice.store(dev);
    } else ok = S.nullOutput ? S.nullOut->open(S.doc.fs()) : S.out->open(S.doc.fs());
    if (!ok) { error("audio output not available", "play"); return; }
    S.player.playing.store(true);
}

// copia condivisa dell'audio del documento (si rifa' dopo ogni modifica)
std::shared_ptr<const std::vector<std::vector<float>>> docAudio;
std::mutex audioMx;
double docFs = 48000;
std::atomic<unsigned> rev_{0};
void refreshDocAudio() {
    auto a = std::make_shared<const std::vector<std::vector<float>>>(S.doc.audio());
    std::lock_guard<std::mutex> g(audioMx);
    docAudio = std::move(a);
    docFs = S.doc.fs();
    ++rev_;
}
void setDoc(std::vector<std::vector<float>>&& ch, double fs, const std::string& path, int bits) {
    stopPlay();
    S.cancel.store(true);  // una cattura nuova ferma il lavoro in corso: mentre calcola, il documento non si tocca
    if (S.worker.joinable()) S.worker.join();
    {
        std::lock_guard<std::mutex> g(S.docMx);
        S.doc.set(std::move(ch), fs);
        S.path = path;
        S.bits = bits;
        S.profile = NoiseProfile();
        S.ambience = edit::Ambience();
        *S.voice = edit::VoiceCache();
        refreshDocAudio();
    }
    emitLoaded();
}
void emitLoaded() {
    emit("{\"type\":\"loaded\",\"path\":" + q(S.path) + ",\"fs\":" + num(S.doc.fs()) + ",\"channels\":" +
         std::to_string(S.doc.channels()) + ",\"frames\":" + std::to_string(S.doc.frames()) + ",\"seconds\":" +
         num(double(S.doc.frames()) / S.doc.fs()) + ",\"bits\":" + std::to_string(S.bits) + "}");
    emit(historyJson());
}

static std::string infos() {
    std::string ps = "[";
    for (int i = 0; i < kNumParams; ++i) {
        const ParamInfo& in = paramInfo(i);
        ps += std::string(i ? "," : "") + "{\"id\":" + q(in.id) + ",\"name\":" + q(in.name) + ",\"min\":" + num(in.min) +
              ",\"max\":" + num(in.max) + ",\"def\":" + num(in.def) + ",\"unit\":" + q(in.unit) + ",\"steps\":" +
              std::to_string(in.steps) + ",\"log\":" + (in.log ? "true" : "false");
        if (in.steps >= 2 && in.steps <= 3 && !*in.unit) {
            ps += ",\"labels\":[";
            for (int k = 0; k < in.steps; ++k) ps += std::string(k ? "," : "") + q(switchLabel(i, k));
            ps += "]";
        }
        ps += "}";
    }
    ps += "]";
    return ps;
}
void handle(const JsonValue& c) {
    const std::string cmd = c.string("cmd");
    if (cmd == "hello") {
        emit(std::string("{\"type\":\"hello\",\"version\":\"1.4.1\",\"yamnet\":") + (findYamnetModel(exe_).empty() ? "false" : "true") +
             ",\"params\":" + paramInfosJson() + "}");
    } else if (cmd == "open") {
        if (S.busy.load()) { error("still working", cmd); return; }
        const std::string path = c.string("path");
        WavData w;
        std::string err;
        if (!readAny(path, w, err)) { error(err, cmd); return; }
        setDoc(std::move(w.ch), w.sampleRate, path, w.isFloat ? 32 : (w.bits == 16 ? 16 : 24));
    } else if (cmd == "reload") {  // l'interfaccia si e' riaperta: rimanda lo stato
        if (!S.doc.empty()) emitLoaded();
    } else if (cmd == "view") {
        edit::View v;
        {
            std::unique_lock<std::mutex> g(S.docMx, std::try_to_lock);
            if (!g.owns_lock()) { emit("{\"type\":\"view\",\"id\":" + num(c.number("id", 0)) + ",\"busy\":true}"); return; }
            v = S.doc.view(c.number("t0", 0), c.number("t1", 1), int(c.number("cols", 800)), int(c.number("rows", 256)),
                           int(c.number("ch", -1)), int(c.number("scale", 0)), c.number("fmin", 20));
        }
        std::vector<unsigned char> wave;
        for (size_t ch = 0; ch < v.wmin.size(); ++ch)
            for (int i = 0; i < v.cols; ++i) {
                auto enc = [](float x) { return (unsigned char)std::clamp(int(std::lround(x * 127.0f)) + 128, 0, 255); };
                wave.push_back(enc(v.wmin[ch][size_t(i)]));
                wave.push_back(enc(v.wmax[ch][size_t(i)]));
            }
        emit("{\"type\":\"view\",\"id\":" + num(c.number("id", 0)) + ",\"t0\":" + num(v.t0) + ",\"t1\":" + num(v.t1) +
             ",\"cols\":" + std::to_string(v.cols) + ",\"rows\":" + std::to_string(v.rows) + ",\"scale\":" +
             std::to_string(v.scale) + ",\"channels\":" + std::to_string(v.wmin.size()) + ",\"spec\":\"" +
             base64(v.spec.data(), v.spec.size()) + "\",\"wave\":\"" + base64(wave.data(), wave.size()) + "\"}");
    } else if (cmd == "play") {
        if (S.doc.empty()) return;
        const double fs = S.doc.fs();
        const long long from = std::llround(std::max(0.0, c.number("from", 0)) * fs);
        const double to = c.number("to", -1);
        playBuffer(docAudio, 0, from, to > 0 ? std::llround(to * fs) : -1);
    } else if (cmd == "stop") {
        stopPlay();
    } else if (cmd == "apply" || cmd == "preview") {
        if (S.doc.empty()) { error("open a file first", cmd); return; }
        if (S.busy.load()) { error("still working", cmd); return; }
        edit::Processor proc;
        std::string label, err;
        double ctxB, ctxA;
        edit::Selection sel = parseSel(c.get("sel"));
        edit::Note note;
        if (!makeProcessor(c, sel, proc, label, ctxB, ctxA, note, err)) { error(err, cmd); return; }
        const bool prev = cmd == "preview";
        if (!prev) stopPlay();
        startWorker([=] {
            std::string e;
            if (prev) {
                std::vector<std::vector<float>> out;
                size_t s0 = 0, len = 0;  // len: quanto originale sostituisce (TIME cambia la durata)
                if (!S.doc.preview(sel, proc, ctxB, ctxA, out, s0, e, &len)) { error(e, "preview"); return; }
                // si sente un secondo prima, l'anteprima, mezzo secondo dopo
                const double fs = S.doc.fs();
                const size_t pre = std::min(s0, size_t(fs));
                const size_t post = std::min(S.doc.frames() - (s0 + len), size_t(fs / 2));
                auto buf = std::make_shared<std::vector<std::vector<float>>>(size_t(S.doc.channels()));
                for (int ch = 0; ch < S.doc.channels(); ++ch) {
                    auto& b = (*buf)[size_t(ch)];
                    const auto& a = S.doc.audio()[size_t(ch)];
                    b.assign(a.begin() + long(s0 - pre), a.begin() + long(s0));
                    b.insert(b.end(), out[size_t(ch)].begin(), out[size_t(ch)].end());
                    b.insert(b.end(), a.begin() + long(s0 + len), a.begin() + long(s0 + len + post));
                }
                playBuffer(buf, double(s0 - pre) / fs, 0, -1);
                emit("{\"type\":\"state\",\"preview\":true,\"offset\":" + num(double(s0 - pre) / fs) + "}");
            } else {
                if (!applyStep(label, sel, proc, ctxB, ctxA, note, e)) { error(e, "apply"); return; }
                emit(historyJson());
            }
        });
    } else if (cmd == "undo" || cmd == "redo" || cmd == "jump") {
        if (S.busy.load()) { error("still working", cmd); return; }
        stopPlay();
        std::lock_guard<std::mutex> g(S.docMx);
        if (cmd == "undo") S.doc.undo();
        else if (cmd == "redo") S.doc.redo();
        else S.doc.jump(size_t(std::max(0.0, c.number("pos", 0))));
        refreshDocAudio();
        emit(historyJson());
    } else if (cmd == "similar") {  // i suoni che somigliano alla selezione
        if (S.doc.empty()) { error("open a file first", cmd); return; }
        if (S.busy.load()) { error("still working", cmd); return; }
        const edit::Selection sel = parseSel(c.get("sel"));
        const double sens = c.number("sens", 50) / 100;
        startWorker([=] {
            std::string e, l;
            const auto f = edit::findSimilar(S.doc, sel, sens, e, progress());
            if (!e.empty()) { error(e, "similar"); return; }
            for (auto& x : f) l += (l.empty() ? "[" : ",[") + num(x.first) + "," + num(x.second) + "]";
            emit("{\"type\":\"similar\",\"list\":[" + l + "]}");
        });
    } else if (cmd == "sources") {
        emit(sourcesJson());
    } else if (cmd == "cancel") {
        S.cancel.store(true);
    } else if (cmd == "learn") {
        if (S.busy.load()) { error("still working", cmd); return; }
        std::lock_guard<std::mutex> g(S.docMx);
        const std::string what = c.string("what", "noise");
        if (what == "ambience") {
            const edit::Ambience a = edit::learnAmbience(S.doc, parseSel(c.get("sel")));
            if (!a.valid()) { error("select at least a tenth of a second of room tone", cmd); return; }
            S.ambience = a;
            emit("{\"type\":\"learned\",\"what\":\"ambience\"}");
            return;
        }
        if (what == "eq") {  // l'interfaccia lo tiene e lo manda con eqmatch: vale anche per gli altri file aperti
            const std::vector<double> r = edit::eqSpectrum(S.doc, parseSel(c.get("sel")));
            if (r.empty()) { error("select at least half a second of the sound you want", cmd); return; }
            std::string l = "{\"type\":\"learned\",\"what\":\"eq\",\"ref\":[";
            for (size_t i = 0; i < r.size(); ++i) l += (i ? "," : "") + num(r[i]);
            emit(l + "]}");
            return;
        }
        NoiseProfile np = edit::learnProfile(S.doc, parseSel(c.get("sel")));
        if (!np.valid()) { error("select at least a tenth of a second with only noise", cmd); return; }
        S.profile = np;
        double avg = 0;
        for (float d : np.db) avg += d;
        emit("{\"type\":\"learned\",\"what\":\"noise\",\"db\":" + num(avg / double(np.db.size())) + "}");
        emit(historyJson());
    } else if (cmd == "assist") {
        if (S.doc.empty()) { error("open a file first", cmd); return; }
        if (S.busy.load()) { error("still working", cmd); return; }
        const edit::Selection sel = parseSel(c.get("sel"));
        const int intent = int(c.number("intent", 0)), strength = int(c.number("strength", 1));
        const bool applyIt = c.boolean("apply", false), isolate = c.boolean("isolate", false);
        const double seconds = c.number("seconds", 30);
        stopPlay();
        startWorker([=] {
            bool isolated = false;
        listen:
            Assistant::Request rq;
            {
                std::lock_guard<std::mutex> g(S.docMx);
                const double fs = S.doc.fs();
                size_t a = 0, b = S.doc.frames();
                if (sel.t1 > sel.t0) { a = size_t(std::max(0.0, sel.t0) * fs); b = std::min(b, size_t(sel.t1 * fs)); }
                // il pezzo piu' ricco di seconds secondi dentro il tratto
                const size_t len = std::min(b - a, size_t(seconds * fs));
                size_t best = a;
                if (len < b - a) {
                    double be = -1;
                    for (size_t st = a; st + len <= b; st += size_t(fs)) {
                        double e = 0;
                        for (auto& ch : S.doc.audio()) for (size_t i = st; i < st + len; i += 16) e += double(ch[i]) * ch[i];
                        if (e > be) { be = e; best = st; }
                    }
                }
                rq.fs = fs;
                for (auto& ch : S.doc.audio()) rq.audio.emplace_back(ch.begin() + long(best), ch.begin() + long(best + len));
            }
            if (!S.yamTried) {  // il riconoscimento si carica al primo uso: aprire un file resta immediato
                S.yamTried = true;
                const std::string model = findYamnetModel(exe_);
                std::string e;
                S.yamOk = !model.empty() && S.yamnet.load(model, e);
            }
            rq.intent = intent;
            rq.strength = strength;
            rq.yamnet = S.yamOk ? &S.yamnet : nullptr;
            rq.progress = [this](double p) {
                emit("{\"type\":\"progress\",\"value\":" + num(p * 0.7) + "}");
                return !S.cancel.load();
            };
            Assistant::Report r = Assistant::analyse(rq);
            if (!r.ok) { error(r.error == "too short" ? "the audio is too short: at least 2 seconds" : r.error, "assist"); return; }
            // musica sotto la voce: con DIALOGUE scelto a mano (o se lo chiede l'interfaccia) prima si isola la voce e si
            // riascolta; altrimenti si propone
            const bool voiceAndMusic = !isolated && (r.speech >= 0.02 || r.singing >= 0.02 || intent == Assistant::kDialogue) && r.music >= 0.1 && !findDemucsModel(exe_).empty();
            if (applyIt && !isolated && (isolate || (voiceAndMusic && intent == Assistant::kDialogue))) {
                std::string e;
                isolated = applyStep("Voice Only", sel, edit::voiceIsolate(exe_, 0, -60, S.voice, progress()), 3, 3, nullptr, e);
                if (!isolated) { error(e, "assist"); return; }
                emit(historyJson());
                goto listen;
            }
            // acuti tagliati: si propone LOST HIGHS. Un taglio vero sta fermo per tutto il pezzo; dove finiscono le armoniche di una
            // voce o di uno strumento, invece, cambia con le note
            double cut = edit::findCutoff(rq.audio, rq.fs, 0, rq.audio[0].size());
            if (cut > 0 && rq.audio[0].size() > size_t(6 * rq.fs)) {
                const size_t q = rq.audio[0].size() / 4;
                int same = 0;
                for (int i = 0; i < 4; ++i) { const double c = edit::findCutoff(rq.audio, rq.fs, q * i, q * (i + 1)); same += c > 0 && std::fabs(c / cut - 1) < 0.08; }
                if (same < 3) cut = 0;
            }
            if (r.profile.valid()) S.profile = r.profile;
            bool applied = false;
            if (applyIt) {
                std::string e;
                const bool useProf = r.params[pNoiseOn] >= 0.5 && r.params[pNoiseMode] >= 0.5 && r.profile.valid();
                applied = applyStep("Assistant", sel, edit::engineProcessor(r.params, useProf ? &r.profile : nullptr), 4.0, 1.0, nullptr, e);
                if (!applied) error(e, "assist");
            }
            std::string params = "{";
            for (int i = 0; i < kNumParams; ++i) params += std::string(i ? "," : "") + q(paramInfo(i).id) + ":" + num(r.params[i]);
            params += "}";
            emit("{\"type\":\"assist\",\"applied\":" + std::string(applied ? "true" : "false") + ",\"isolated\":" + (isolated ? "true" : "false") +
                 ",\"voiceAndMusic\":" + (voiceAndMusic ? "true" : "false") + ",\"cutoff\":" + num(cut) + ",\"report\":" + r.json() +
                 ",\"params\":" + params + "}");
            if (applied) emit(historyJson());
        });
    } else if (cmd == "save") {
        if (S.doc.empty()) { error("open a file first", cmd); return; }
        std::lock_guard<std::mutex> g(S.docMx);
        WavData w;
        w.sampleRate = S.doc.fs();
        w.ch = S.doc.audio();
        const int bits = int(c.number("bits", S.bits));
        std::string err;
        if (!writeWav(c.string("path"), w, bits == 16 || bits == 32 ? bits : 24, err)) { error(err, cmd); return; }
        emit("{\"type\":\"saved\",\"path\":" + q(c.string("path")) + "}");
    }
}


// posizione e picchi mentre suona
std::atomic<bool> run_{true};
std::thread ticker_;
void tick() {
    bool was = false;
    while (run_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
        const bool on = S.player.playing.load();
        if (on || was) {
            const double t = S.player.offset + double(S.player.pos.load()) / S.player.fs;
            emit("{\"type\":\"pos\",\"t\":" + num(t) + ",\"playing\":" + (on ? "true" : "false") + ",\"pl\":" +
                 num(S.player.peakL.exchange(0)) + ",\"pr\":" + num(S.player.peakR.exchange(0)) + "}");
        }
        was = on;
    }
}
};

std::string EditService::infos() { return Impl::infos(); }
std::string paramInfosJson() { return EditService::infos(); }

EditService::EditService(std::function<void(const std::string&)> emit, const std::string& exePath, Audio audio) : p_(new Impl) {
    p_->out_ = std::move(emit);
    p_->exe_ = exePath;
    p_->S.nullOutput = audio == kNull;
    p_->S.host = audio == kHost;
    if (audio == kNull) p_->S.nullOut = std::make_unique<Impl::NullOutput>(p_->S.player);
    if (audio == kDevice) p_->S.out = std::make_unique<Impl::Output>(p_->S.player);
    p_->refreshDocAudio();
    if (audio == kHost) { auto& sh = Impl::shared(); std::lock_guard<std::mutex> g(sh.mx); p_->id_ = sh.next++; sh.all[p_->id_] = p_.get(); }
    p_->ticker_ = std::thread([this] { p_->tick(); });
}

EditService::~EditService() {
    if (p_->id_) { auto& sh = Impl::shared(); std::lock_guard<std::mutex> g(sh.mx); sh.all.erase(p_->id_); }
    p_->S.player.playing.store(false);
    p_->run_.store(false);
    p_->ticker_.join();
    p_->S.cancel.store(true);
    if (p_->S.worker.joinable()) p_->S.worker.join();
    if (p_->S.out) p_->S.out->close();
}

void EditService::handle(const std::string& line) {
    JsonValue v;
    std::string err;
    if (!JsonValue::parse(line, v, err)) { p_->error("bad command: " + err); return; }
    p_->handle(v);
}

bool EditService::renderAudition(float* l, float* r, int n) {
    if (!p_->S.player.playing.load() || p_->S.viaDevice.load()) return false;
    p_->S.player.render(l, r, n);
    return true;
}
std::shared_ptr<const std::vector<std::vector<float>>> EditService::audio() const {
    std::lock_guard<std::mutex> g(p_->audioMx);
    return p_->docAudio;
}
double EditService::sampleRate() const { return p_->S.doc.fs(); }
void EditService::setHostRunning(bool on) { p_->S.hostRunning.store(on); }
unsigned EditService::revision() const { return p_->rev_.load(); }
bool EditService::busy() const { return p_->S.busy.load(); }
void EditService::setAudio(std::vector<std::vector<float>>&& ch, double fs, const std::string& name, double start) { p_->start_.store(start); p_->setDoc(std::move(ch), fs, name, 32); }

}  // namespace restauro
