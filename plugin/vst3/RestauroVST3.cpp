// FCP RESTAURO - plugin VST3 (SDK Steinberg, licenza MIT), dal codice di FCP PRECISION. Un solo componente
// (processore + controller), stesso nucleo e stessa interfaccia dell'Audio Unit.
// Canali: da 1 a 16, stesso formato in ingresso e in uscita (mono, stereo, quad, 5.0, 5.1, 7.1, 7.1.4, ...).
// Mac e Windows: finestra HTML (WebEditor.mm, WebEditorWin.cpp). Linux: per ora i controlli generici della DAW.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#include <pthread.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <mutex>
#include <thread>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <string>

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"

#include "../core/RestauroCore.h"
#include "../ui/WebEditor.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using restauro::RestauroCore;

namespace {

// Identificativo unico del plugin (non cambiarlo: le DAW lo usano per ritrovare il plugin nei progetti)
const FUID kRestauroUid(0x56BD8A13, 0x8BBF4157, 0xAA822314, 0x38A1900D);
// moduli staccati: stesso identificativo con l'ultima parola per modulo (numero del modulo in restauro::Module, fisso)
FUID moduleUid(int m) { return FUID(0x56BD8A13, 0x8BBF4157, 0xAA822314, 0x52530001u + uint32(m)); }
const char* kModuleClass[] = {"FCP RESTAURO Clipping", "FCP RESTAURO Clicks", "FCP RESTAURO Crackle", "FCP RESTAURO Hum", "FCP RESTAURO Plosives",
                              "FCP RESTAURO Noise", "FCP RESTAURO Less Room", "FCP RESTAURO Breaths", "FCP RESTAURO Esses",
                              "FCP RESTAURO Mouth Noise", "FCP RESTAURO Tone", "FCP RESTAURO Steady Level", "FCP RESTAURO Pauses", "FCP RESTAURO Wind"};
static_assert(sizeof(kModuleClass) / sizeof(kModuleClass[0]) == restauro::kNumModules, "un nome per modulo");
constexpr ParamID kBypassTag = 1000;

std::u16string u16(const std::string& s) { return VST3::StringConvert::convert(s); }

// ---------- parametro con unita' reali; frequenze su scala logaritmica
class RealParam : public Parameter {
public:
    RealParam(ParamID tag, const restauro::ParamInfo& pi) : pi_(pi) {
        std::u16string title = u16(pi.name), unit = u16(pi.unit);
        info.id = tag;
        std::memset(info.title, 0, sizeof info.title);
        std::memset(info.shortTitle, 0, sizeof info.shortTitle);
        std::memset(info.units, 0, sizeof info.units);
        std::memcpy(info.title, title.data(), std::min(title.size(), size_t(127)) * sizeof(char16));
        std::memcpy(info.shortTitle, title.data(), std::min(title.size(), size_t(127)) * sizeof(char16));
        std::memcpy(info.units, unit.data(), std::min(unit.size(), size_t(127)) * sizeof(char16));
        // a scelte con un nome per valore: Off/On, LOW CUT Follow/Fixed/Off (non i numeri interi come HARMONICS)
        info.stepCount = (pi.steps == 2 || pi.steps == 3) && pi.unit[0] == 0 ? pi.steps - 1 : 0;
        info.flags = ParameterInfo::kCanAutomate;
        info.unitId = kRootUnitId;
        info.defaultNormalizedValue = toNormalized(pi.def);
        setNormalized(info.defaultNormalizedValue);
        precision = 2;
    }
    ParamValue toPlain(ParamValue n) const override {
        n = std::min(1.0, std::max(0.0, n));
        if (info.stepCount >= 1) return pi_.min + std::round(n * info.stepCount) * (pi_.max - pi_.min) / info.stepCount;
        if (pi_.log) return pi_.min * std::pow(pi_.max / pi_.min, n);
        return pi_.min + n * (pi_.max - pi_.min);
    }
    ParamValue toNormalized(ParamValue v) const override {
        v = std::min(pi_.max, std::max(pi_.min, v));
        if (pi_.log) return std::log(v / pi_.min) / std::log(pi_.max / pi_.min);
        return (v - pi_.min) / (pi_.max - pi_.min);
    }
    void toString(ParamValue n, String128 out) const override {
        double v = toPlain(n);
        char b[64];
        if (info.stepCount >= 1) std::snprintf(b, sizeof b, "%s", restauro::switchLabel(restauro::paramIndex(pi_.id), int(std::lround(v))));
        else if (std::string(pi_.unit) == "Hz" && v >= 1000) std::snprintf(b, sizeof b, "%.2f k", v / 1000.0);
        else if (std::fabs(v) >= 100) std::snprintf(b, sizeof b, "%.0f", v);
        else std::snprintf(b, sizeof b, "%.2f", v);
        VST3::StringConvert::convert(std::string(b), out);
    }
    bool fromString(const TChar* s, ParamValue& n) const override {
        std::string t = VST3::StringConvert::convert(std::u16string(reinterpret_cast<const char16_t*>(s)));
        double mul = 1;
        for (char& c : t) if (c == ',') c = '.';
        if (info.stepCount >= 1) {
            const int i = restauro::paramIndex(pi_.id);
            for (int k = 0; k <= info.stepCount; ++k)
                if (t == restauro::switchLabel(i, k)) { n = toNormalized(pi_.min + k); return true; }
        }
        if (t.find('k') != std::string::npos) mul = 1000;
        char* end = nullptr;
        double v = std::strtod(t.c_str(), &end);
        if (end == t.c_str()) return false;
        n = toNormalized(v * mul);
        return true;
    }

private:
    restauro::ParamInfo pi_;
};

// ---------- lavori da fare sul thread principale (gesti e valori che arrivano dall'interfaccia)
#if defined(_WIN32)
// finestra solo messaggi creata sul thread principale (initialize) e distrutta con l'ultima istanza
const UINT kMainTask = WM_APP + 42;
std::mutex gMainMx;
HWND gMainWnd = nullptr;
int gMainUsers = 0;
DWORD gMainThread = 0;
LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == kMainTask) {
        auto* f = reinterpret_cast<std::function<void()>*>(l);
        (*f)();
        delete f;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
void mainInit() {
    std::lock_guard<std::mutex> g(gMainMx);
    if (gMainUsers++ > 0) return;
    gMainThread = GetCurrentThreadId();
    HMODULE mod = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&mainProc, &mod);
    WNDCLASSEXW c = {};
    c.cbSize = sizeof c;
    c.lpfnWndProc = mainProc;
    c.hInstance = mod;
    c.lpszClassName = L"FCPRestauroMainVST3";
    RegisterClassExW(&c);
    gMainWnd = CreateWindowExW(0, c.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, mod, nullptr);
}
void mainDone() {
    std::lock_guard<std::mutex> g(gMainMx);
    if (--gMainUsers > 0) return;
    if (gMainWnd) {
        MSG m;  // lavori rimasti in coda: si liberano senza eseguirli
        while (PeekMessageW(&m, gMainWnd, kMainTask, kMainTask, PM_REMOVE)) delete reinterpret_cast<std::function<void()>*>(m.lParam);
        DestroyWindow(gMainWnd);
    }
    gMainWnd = nullptr;
}
void runOnMain(std::function<void()> f) {
    if (GetCurrentThreadId() == gMainThread) { f(); return; }
    std::lock_guard<std::mutex> g(gMainMx);
    if (!gMainWnd) return;
    auto* job = new std::function<void()>(std::move(f));
    if (!PostMessageW(gMainWnd, kMainTask, 0, (LPARAM)job)) delete job;
}
#elif defined(__APPLE__)
void mainInit() {}
void mainDone() {}
void runOnMain(std::function<void()> f) {
    if (pthread_main_np()) { f(); return; }
    auto* job = new std::function<void()>(std::move(f));
    dispatch_async_f(dispatch_get_main_queue(), job, [](void* j) {
        auto* fn = static_cast<std::function<void()>*>(j);
        (*fn)();
        delete fn;
    });
}
#else
// Linux: senza finestra; un cambio da un altro thread si scarta
std::thread::id gMainId;
void mainInit() { gMainId = std::this_thread::get_id(); }
void mainDone() {}
void runOnMain(std::function<void()> f) { if (std::this_thread::get_id() == gMainId) f(); }
#endif

#if defined(__APPLE__)
const char* const kViewType = kPlatformTypeNSView;
#elif defined(_WIN32)
const char* const kViewType = kPlatformTypeHWND;
#else
const char* const kViewType = nullptr;
#endif

// ---------- finestra
class RestauroView : public CPluginView {
public:
    explicit RestauroView(RestauroCore* core) : core_(core) {
        double w = 0, h = 0;
        restauroEditorSize(core, w, h, minW_, minH_);
        ViewRect r(0, 0, int32(w), int32(h));
        setRect(r);
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override {
        return kViewType && type && std::strcmp(type, kViewType) == 0 ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent, FIDString type) override {
        if (isPlatformTypeSupported(type) != kResultTrue) return kResultFalse;
        view_ = restauroCreateEditor(core_, restauroUiDir(), rect.getWidth(), rect.getHeight());
        restauroAttachEditor(view_, parent);
        return CPluginView::attached(parent, type);
    }
    tresult PLUGIN_API removed() override {
        restauroReleaseEditor(view_);
        view_ = nullptr;
        return CPluginView::removed();
    }
    tresult PLUGIN_API onSize(ViewRect* r) override {
        if (r && view_) restauroResizeEditor(view_, r->getWidth(), r->getHeight());
        return CPluginView::onSize(r);
    }
    tresult PLUGIN_API canResize() override { return kResultTrue; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override {
        if (!r) return kInvalidArgument;
        if (r->getWidth() < minW_) r->right = r->left + int32(minW_);
        if (r->getHeight() < minH_) r->bottom = r->top + int32(minH_);
        return kResultTrue;
    }

private:
    RestauroCore* core_;
    double minW_ = 700, minH_ = 420;
    void* view_ = nullptr;
};

// ---------- plugin
class RestauroVst : public SingleComponentEffect {
public:
    static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new RestauroVst(-1)); }
    template <int M> static FUnknown* createModule(void*) { return static_cast<IAudioProcessor*>(new RestauroVst(M)); }

    explicit RestauroVst(int module) : core_("VST3", module), alive_(std::make_shared<std::atomic<bool>>(true)) {}
    ~RestauroVst() override { alive_->store(false); }

    tresult PLUGIN_API initialize(FUnknown* context) override {
        tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk) return r;
        mainInit();
        mainReady_ = true;
        processContextRequirements.needTransportState().needContinousTimeSamples()  // CAPTURE e IN TRACK seguono la posizione nel progetto
            .needTempo().needTimeSignature().needProjectTimeMusic().needBarPositionMusic();  // righello in battute
        addAudioInput(STR16("Input"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Output"), SpeakerArr::kStereo);
        for (const int i : core_.hostParams()) {  // ordine per Ableton Live / Push (banchi da 8), id del motore
            parameters.addParameter(new RealParam(ParamID(i), restauro::paramInfo(i)));
        }
        parameters.addParameter(STR16("Bypass"), nullptr, 1, 0, ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, kBypassTag);

        auto alive = alive_;
        core_.onGesture = [this, alive](int i, bool begin) {
            runOnMain([this, alive, i, begin] {
                if (!alive->load()) return;
                if (begin) { if (editing_.insert(i).second) beginEdit(ParamID(i)); }
                else if (editing_.erase(i)) endEdit(ParamID(i));
            });
        };
        core_.onParamFromUi = [this, alive](int i, double v) {
            runOnMain([this, alive, i, v] {
                if (!alive->load()) return;
                Parameter* p = parameters.getParameter(ParamID(i));
                if (!p) return;
                const ParamValue n = p->toNormalized(v);
                setParamNormalized(ParamID(i), n);
                const bool inGesture = editing_.count(i) > 0;  // senza gesto (preset, memorie): inizio e fine qui
                if (!inGesture) beginEdit(ParamID(i));
                performEdit(ParamID(i), n);
                if (!inGesture) endEdit(ParamID(i));
            });
        };
        return kResultOk;
    }

    tresult PLUGIN_API terminate() override {
        alive_->store(false);
        core_.onParamFromUi = nullptr;
        core_.onGesture = nullptr;
        if (mainReady_) { mainDone(); mainReady_ = false; }
        return SingleComponentEffect::terminate();
    }

    // stesso formato in ingresso e in uscita, da 1 a 16 canali
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in, int32 nIn, SpeakerArrangement* out, int32 nOut) override {
        if (nIn == 1 && nOut == 1 && in[0] == out[0] && RestauroCore::channelsSupported(SpeakerArr::getChannelCount(in[0])))
            return SingleComponentEffect::setBusArrangements(in, nIn, out, nOut);
        return kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize(int32 s) override { return s == kSample32 ? kResultTrue : kResultFalse; }
    tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
        SpeakerArrangement a = SpeakerArr::kStereo;
        getBusArrangement(kOutput, 0, a);
        const int ch = std::max(1, SpeakerArr::getChannelCount(a));
        lastBlock_ = std::max(16, int(setup.maxSamplesPerBlock));
        core_.prepare(setup.sampleRate, lastBlock_, ch);
        return SingleComponentEffect::setupProcessing(setup);
    }
    tresult PLUGIN_API setActive(TBool state) override {
        if (state) {
            SpeakerArrangement a = SpeakerArr::kStereo;
            getBusArrangement(kOutput, 0, a);
            const int ch = std::max(1, SpeakerArr::getChannelCount(a));
            if (ch != core_.channels()) core_.prepare(core_.sampleRate(), lastBlock_, ch);
            core_.reset();
        }
        return SingleComponentEffect::setActive(state);
    }
    uint32 PLUGIN_API getLatencySamples() override { return uint32(core_.latency()); }
    uint32 PLUGIN_API getTailSamples() override { return uint32(core_.latency() + core_.sampleRate() * 0.02); }

    tresult PLUGIN_API process(ProcessData& d) override {
        if (IParameterChanges* pc = d.inputParameterChanges) {
            int32 n = pc->getParameterCount();
            for (int32 i = 0; i < n; ++i) {
                IParamValueQueue* q = pc->getParameterData(i);
                if (!q) continue;
                int32 pts = q->getPointCount();
                ParamValue v;
                int32 off;
                if (pts <= 0 || q->getPoint(pts - 1, off, v) != kResultTrue) continue;
                ParamID id = q->getParameterId();
                if (id == kBypassTag) { bypass_ = v >= 0.5; core_.setHostBypass(bypass_); }
                else if (id < ParamID(RestauroCore::paramCount())) {
                    if (Parameter* p = parameters.getParameter(id)) core_.setParamFromHost(int(id), p->toPlain(v));
                }
            }
        }
        if (d.numSamples <= 0 || d.numInputs < 1 || d.numOutputs < 1) return kResultOk;
        if (d.symbolicSampleSize != kSample32) return kResultFalse;
        AudioBusBuffers& in = d.inputs[0];
        AudioBusBuffers& out = d.outputs[0];
        const int nch = std::min(in.numChannels, out.numChannels);
        if (nch < 1 || nch > RestauroCore::kMaxCh) return kResultOk;
        if (nch != core_.channels()) {  // l'host ha cambiato i canali senza setupProcessing: si passa senza toccare
            for (int c = 0; c < nch; ++c)
                if (out.channelBuffers32[c] != in.channelBuffers32[c])
                    std::memmove(out.channelBuffers32[c], in.channelBuffers32[c], size_t(d.numSamples) * sizeof(float));
            return kResultOk;
        }
        lastBlock_ = std::max(lastBlock_, int(d.numSamples));
        if (const ProcessContext* pc = d.processContext) {
            restauro::HostMusic mu;
            if ((pc->state & ProcessContext::kTempoValid) && pc->tempo > 0 && (pc->state & ProcessContext::kProjectTimeMusicValid)) {
                mu.tempo = pc->tempo; mu.ppq = pc->projectTimeMusic; mu.hasPos = true;
            }
            if (pc->state & ProcessContext::kBarPositionValid) { mu.bar = pc->barPositionMusic; mu.hasBar = true; }
            if ((pc->state & ProcessContext::kTimeSigValid) && pc->timeSigNumerator > 0 && pc->timeSigDenominator > 0) {
                mu.num = pc->timeSigNumerator; mu.den = pc->timeSigDenominator; mu.hasSig = true;
            }
            core_.setTransport(true, (pc->state & ProcessContext::kPlaying) != 0, pc->projectTimeSamples, mu);
        } else core_.setTransport(false, false, 0);
        core_.process(in.channelBuffers32, out.channelBuffers32, nch, d.numSamples);
        out.silenceFlags = 0;
        return kResultOk;
    }

    tresult PLUGIN_API setState(IBStream* state) override {
        if (!state) return kInvalidArgument;
        std::string json;
        char buf[4096];
        int32 got = 0;
        while (state->read(buf, sizeof buf, &got) == kResultOk && got > 0) json.append(buf, size_t(got));
        if (!core_.loadState(json)) return kResultFalse;
        for (int i = 0; i < RestauroCore::paramCount(); ++i)
            if (Parameter* p = parameters.getParameter(ParamID(i))) setParamNormalized(ParamID(i), p->toNormalized(core_.param(i)));
        bypass_ = core_.hostBypass();
        setParamNormalized(kBypassTag, bypass_ ? 1 : 0);
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* state) override {
        if (!state) return kInvalidArgument;
        std::string json = core_.saveState();
        int32 wrote = 0;
        return state->write((void*)json.data(), int32(json.size()), &wrote) == kResultOk && wrote == int32(json.size()) ? kResultOk : kResultFalse;
    }

    IPlugView* PLUGIN_API createView(FIDString name) override {
        if (kViewType && name && std::strcmp(name, ViewType::kEditor) == 0) return new RestauroView(&core_);
        return nullptr;
    }

private:
    RestauroCore core_;
    std::shared_ptr<std::atomic<bool>> alive_;
    std::set<int> editing_;  // parametri con un gesto aperto (solo thread principale)
    bool bypass_ = false;
    bool mainReady_ = false;
    int lastBlock_ = 4096;
};

}  // namespace

static_assert(restauro::kNumModules == 14, "modulo nuovo: aggiungere qui sotto la sua DEF_CLASS2");
BEGIN_FACTORY_DEF("FCP Plugins", "https://felicianochiriaco.it", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kRestauroUid), PClassInfo::kManyInstances, kVstAudioEffectClass, "FCP RESTAURO",
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(0)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[0],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<0>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(1)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[1],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<1>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(2)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[2],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<2>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(3)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[3],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<3>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(4)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[4],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<4>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(5)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[5],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<5>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(6)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[6],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<6>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(7)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[7],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<7>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(8)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[8],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<8>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(9)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[9],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<9>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(10)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[10],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<10>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(11)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[11],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<11>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(12)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[12],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<12>)
DEF_CLASS2(INLINE_UID_FROM_FUID(moduleUid(13)), PClassInfo::kManyInstances, kVstAudioEffectClass, kModuleClass[13],
           0, "Fx|Restoration", restauro::kRestauroVersion, kVstVersionString, RestauroVst::createModule<13>)
END_FACTORY
