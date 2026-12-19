// FCP RESTAURO - Audio Unit v2 (effetto 'aufx'), scritta direttamente sull'API C di AudioToolbox, senza SDK esterni
// (dal codice di FCP PRECISION). Da 1 a 16 canali (ingressi = uscite: mono, stereo, quad, 5.0, 5.1, 7.1, 7.1.2, 7.1.4,
// 16 discreti), float 32 bit non interleaved a qualsiasi frequenza.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

#include "../core/RestauroCore.h"
#include "RestauroAU.h"

using restauro::RestauroCore;

namespace {

struct PropListener {
    AudioUnitPropertyID id;
    AudioUnitPropertyListenerProc proc;
    void* user;
};
struct RenderNotify {
    AURenderCallback proc;
    void* user;
};

AudioStreamBasicDescription makeFormat(double fs, UInt32 ch) {
    AudioStreamBasicDescription f = {};
    f.mSampleRate = fs;
    f.mFormatID = kAudioFormatLinearPCM;
    f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
    f.mBytesPerPacket = 4;
    f.mFramesPerPacket = 1;
    f.mBytesPerFrame = 4;
    f.mChannelsPerFrame = ch;
    f.mBitsPerChannel = 32;
    return f;
}

struct Instance {
    AudioComponentPlugInInterface iface;  // deve restare il primo campo
    AudioComponentInstance ci = nullptr;
    const OSType subtype;
    RestauroCore core;
    HostCallbackInfo host = {};
    UInt32 ch[2] = {2, 2};  // canali per ingresso (0) e uscita (1)
    double fs = 44100;
    UInt32 maxFrames = 4096;
    bool initialized = false;
    UInt32 bypass = 0, quality = 127, inPlace = 1;
    AURenderCallbackStruct input = {nullptr, nullptr};
    AudioUnitConnection conn = {nullptr, 0, 0};
    std::vector<PropListener> listeners;
    std::vector<RenderNotify> notifies;
    std::mutex lmx;
    std::vector<float> inBuf, outBuf;  // canali x maxFrames
    OSStatus lastError = noErr;
    AUPreset preset = {-1, nullptr};
    Float64 lastSampleTime = -1;

    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);

    static int moduleOf(OSType t) {
        for (int m = 0; m < restauro::kNumModules; ++m) if (t == kRestauroAUModuleSubtype[m]) return m;
        return -1;
    }
    explicit Instance(OSType t) : subtype(moduleOf(t) >= 0 ? t : OSType(kRestauroAUSubtype)), core("AU", moduleOf(t)) {
        preset.presetName = CFSTR("Default");
        core.onParamFromUi = [this](int i, double) { event(i, kAudioUnitEvent_ParameterValueChange); };
        core.onGesture = [this](int i, bool begin) {
            event(i, begin ? kAudioUnitEvent_BeginParameterChangeGesture : kAudioUnitEvent_EndParameterChangeGesture);
        };
        allocate();
    }
    void event(int i, AudioUnitEventType t) {
        if (!ci) return;
        AudioUnitEvent e = {};
        e.mEventType = t;
        e.mArgument.mParameter = {ci, AudioUnitParameterID(i), kAudioUnitScope_Global, 0};
        AUEventListenerNotify(nullptr, nullptr, &e);
    }
    void allocate() {
        inBuf.assign(size_t(RestauroCore::kMaxCh) * maxFrames, 0.0f);
        outBuf.assign(size_t(RestauroCore::kMaxCh) * maxFrames, 0.0f);
    }
    void notify(AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el) {
        std::vector<PropListener> ls;
        {
            std::lock_guard<std::mutex> g(lmx);
            ls = listeners;
        }
        for (auto& l : ls) if (l.id == id) l.proc(l.user, ci, id, scope, el);
    }
};

Instance* self(void* p) { return static_cast<Instance*>(p); }

// configurazioni proposte agli host (ingressi = uscite)
// {-1,-1}: stesso numero di canali in ingresso e in uscita, scelto dalla traccia (1-16, gli altri si rifiutano in StreamFormat).
// Con un elenco esplicito Ableton Live prendeva l'ultima voce (16 canali) anche sulle tracce stereo.
const AUChannelInfo kChannelConfigs[] = {{-1, -1}};

// ---------- parametri
// scelte con un nome per valore (Off/On, Adaptive/Learned, LOW CUT Follow Voice/Fixed/Off); non i numeri interi (HARMONICS)
bool isChoice(const restauro::ParamInfo& p) { return (p.steps == 2 || p.steps == 3) && p.unit[0] == 0; }
AudioUnitParameterUnit unitOf(const restauro::ParamInfo& p) {
    std::string u = p.unit;
    if (u == "dB") return kAudioUnitParameterUnit_Decibels;
    if (u == "Hz") return kAudioUnitParameterUnit_Hertz;
    if (u == "%") return kAudioUnitParameterUnit_Percent;
    if (isChoice(p)) return kAudioUnitParameterUnit_Indexed;  // Off / On, LOW CUT Follow / Fixed / Off (nomi in ParameterValueStrings: Live e Push li mostrano)
    return kAudioUnitParameterUnit_Generic;
}

// ---------- ClassInfo (stato salvato nel progetto)
CFDictionaryRef copyClassInfo(Instance* s) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto putInt = [&](CFStringRef k, SInt32 v) {
        CFNumberRef n = CFNumberCreate(nullptr, kCFNumberSInt32Type, &v);
        CFDictionarySetValue(d, k, n);
        CFRelease(n);
    };
    putInt(CFSTR(kAUPresetVersionKey), 0);
    putInt(CFSTR(kAUPresetTypeKey), SInt32(kRestauroAUType));
    putInt(CFSTR(kAUPresetSubtypeKey), SInt32(s->subtype));
    putInt(CFSTR(kAUPresetManufacturerKey), SInt32(kRestauroAUManufacturer));
    std::string st = s->core.saveState();
    CFDataRef data = CFDataCreate(nullptr, (const UInt8*)st.data(), CFIndex(st.size()));
    CFDictionarySetValue(d, CFSTR(kAUPresetDataKey), data);
    CFRelease(data);
    CFDictionarySetValue(d, CFSTR(kAUPresetNameKey), s->preset.presetName ? s->preset.presetName : CFSTR("Default"));
    return d;
}

OSStatus setClassInfo(Instance* s, CFPropertyListRef pl) {
    if (!pl || CFGetTypeID(pl) != CFDictionaryGetTypeID()) return kAudioUnitErr_InvalidPropertyValue;
    CFDictionaryRef d = (CFDictionaryRef)pl;
    auto getInt = [&](CFStringRef k, SInt32& out) {
        CFNumberRef n = (CFNumberRef)CFDictionaryGetValue(d, k);
        return n && CFGetTypeID(n) == CFNumberGetTypeID() && CFNumberGetValue(n, kCFNumberSInt32Type, &out);
    };
    SInt32 t = 0, st = 0, m = 0;
    if (getInt(CFSTR(kAUPresetTypeKey), t) && getInt(CFSTR(kAUPresetSubtypeKey), st) && getInt(CFSTR(kAUPresetManufacturerKey), m)) {
        if (UInt32(t) != kRestauroAUType || UInt32(st) != s->subtype || UInt32(m) != kRestauroAUManufacturer)
            return kAudioUnitErr_InvalidPropertyValue;
    }
    CFDataRef data = (CFDataRef)CFDictionaryGetValue(d, CFSTR(kAUPresetDataKey));
    if (data && CFGetTypeID(data) == CFDataGetTypeID()) {
        std::string json((const char*)CFDataGetBytePtr(data), size_t(CFDataGetLength(data)));
        if (!s->core.loadState(json)) return kAudioUnitErr_InvalidPropertyValue;
        s->core.setHostBypass(s->bypass != 0);  // in AU il bypass e' una proprieta' dell'host, non dello stato
    }
    CFStringRef name = (CFStringRef)CFDictionaryGetValue(d, CFSTR(kAUPresetNameKey));
    if (name && CFGetTypeID(name) == CFStringGetTypeID()) {
        if (s->preset.presetName) CFRelease(s->preset.presetName);
        s->preset.presetName = (CFStringRef)CFRetain(name);
    }
    // l'host deve rileggere tutti i parametri
    AudioUnitParameter p = {s->ci, kAUParameterListener_AnyParameter, kAudioUnitScope_Global, 0};
    if (s->ci) AUParameterListenerNotify(nullptr, nullptr, &p);
    return noErr;
}

// ---------- proprietà
OSStatus GetPropertyInfo(void* p, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, UInt32* outSize, Boolean* outWritable) {
    UInt32 size = 0;
    Boolean w = false;
    const RestauroCore& core = self(p)->core;
    const UInt32 nParams = UInt32(core.hostParams().size());
    switch (id) {
        case kAudioUnitProperty_ClassInfo: size = sizeof(CFPropertyListRef); w = true; break;
        case kAudioUnitProperty_MakeConnection:
            if (scope != kAudioUnitScope_Input) return kAudioUnitErr_InvalidScope;
            size = sizeof(AudioUnitConnection); w = true; break;
        case kAudioUnitProperty_SampleRate:
            if (scope != kAudioUnitScope_Input && scope != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
            size = sizeof(Float64); w = true; break;
        case kAudioUnitProperty_ParameterList:
            if (scope != kAudioUnitScope_Global) { size = 0; break; }
            size = nParams * sizeof(AudioUnitParameterID); break;
        case kAudioUnitProperty_ParameterInfo:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            if (!core.hasParam(int(el))) return kAudioUnitErr_InvalidElement;
            size = sizeof(AudioUnitParameterInfo); break;
        case kAudioUnitProperty_StreamFormat:
            if (scope != kAudioUnitScope_Input && scope != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
            if (el != 0) return kAudioUnitErr_InvalidElement;
            size = sizeof(AudioStreamBasicDescription); w = true; break;
        case kAudioUnitProperty_ElementCount: size = sizeof(UInt32); w = false; break;
        case kAudioUnitProperty_Latency:
        case kAudioUnitProperty_TailTime:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(Float64); break;
        case kAudioUnitProperty_SupportedNumChannels:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = UInt32(sizeof(kChannelConfigs)); break;
        case kAudioUnitProperty_ParameterValueStrings:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            if (!core.hasParam(int(el)) || !isChoice(restauro::paramInfo(int(el)))) return kAudioUnitErr_InvalidProperty;
            size = sizeof(CFArrayRef); break;
        case kAudioUnitProperty_MaximumFramesPerSlice:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_BypassEffect:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_LastRenderError:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(OSStatus); break;
        case kAudioUnitProperty_SetRenderCallback:
            if (scope != kAudioUnitScope_Input) return kAudioUnitErr_InvalidScope;
            size = sizeof(AURenderCallbackStruct); w = true; break;
        case kAudioUnitProperty_CocoaUI:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(AudioUnitCocoaViewInfo); break;
        case kAudioUnitProperty_PresentPreset:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(AUPreset); w = true; break;
        case kAudioUnitProperty_InPlaceProcessing:
        case kAudioUnitProperty_RenderQuality:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_ShouldAllocateBuffer:
            if (scope != kAudioUnitScope_Input && scope != kAudioUnitScope_Output) return kAudioUnitErr_InvalidScope;
            size = sizeof(UInt32); w = true; break;
        case kAudioUnitProperty_HostCallbacks:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(HostCallbackInfo); w = true; break;
        case kAudioUnitProperty_ContextName:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(CFStringRef); w = true; break;
        case kAudioUnitProperty_CPULoad:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(Float64); w = false; break;
        case kRestauroAUPropertyCore:
            if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
            size = sizeof(void*); break;
        default: return kAudioUnitErr_InvalidProperty;
    }
    if (outSize) *outSize = size;
    if (outWritable) *outWritable = w;
    return noErr;
}

OSStatus GetProperty(void* p, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, void* out, UInt32* ioSize) {
    Instance* s = self(p);
    UInt32 size = 0;
    Boolean w = false;
    OSStatus st = GetPropertyInfo(p, id, scope, el, &size, &w);
    if (st) return st;
    if (!ioSize) return kAudio_ParamError;
    if (!out) { *ioSize = size; return noErr; }
    if (*ioSize < size && id != kAudioUnitProperty_ParameterList) return kAudioUnitErr_InvalidPropertyValue;
    switch (id) {
        case kAudioUnitProperty_ClassInfo: *(CFPropertyListRef*)out = copyClassInfo(s); break;
        case kAudioUnitProperty_MakeConnection: *(AudioUnitConnection*)out = s->conn; break;
        case kAudioUnitProperty_SampleRate: *(Float64*)out = s->fs; break;
        case kAudioUnitProperty_ParameterList: {
            UInt32 n = std::min<UInt32>(*ioSize / sizeof(AudioUnitParameterID), size / sizeof(AudioUnitParameterID));
            for (UInt32 i = 0; i < n; ++i) ((AudioUnitParameterID*)out)[i] = AudioUnitParameterID(s->core.hostParams()[i]);
            size = n * sizeof(AudioUnitParameterID);
            break;
        }
        case kAudioUnitProperty_ParameterInfo: {
            const restauro::ParamInfo& pi = restauro::paramInfo(int(el));
            AudioUnitParameterInfo* info = (AudioUnitParameterInfo*)out;
            std::memset(info, 0, sizeof *info);
            std::strncpy(info->name, pi.name, sizeof(info->name) - 1);
            info->cfNameString = CFStringCreateWithCString(nullptr, pi.name, kCFStringEncodingUTF8);
            info->unit = unitOf(pi);
            info->minValue = AudioUnitParameterValue(pi.min);
            info->maxValue = AudioUnitParameterValue(pi.max);
            info->defaultValue = AudioUnitParameterValue(pi.def);
            info->flags = kAudioUnitParameterFlag_IsReadable | kAudioUnitParameterFlag_IsWritable |
                          kAudioUnitParameterFlag_HasCFNameString | kAudioUnitParameterFlag_CFNameRelease;
            if (pi.log) info->flags |= kAudioUnitParameterFlag_DisplayLogarithmic;
            break;
        }
        case kAudioUnitProperty_StreamFormat: *(AudioStreamBasicDescription*)out = makeFormat(s->fs, s->ch[scope == kAudioUnitScope_Output ? 1 : 0]); break;
        case kAudioUnitProperty_ElementCount: *(UInt32*)out = 1; break;
        case kAudioUnitProperty_Latency: *(Float64*)out = Float64(s->core.latency()) / (s->core.sampleRate() > 0 ? s->core.sampleRate() : 48000.0); break;
        case kAudioUnitProperty_TailTime: *(Float64*)out = 0.05; break;
        case kAudioUnitProperty_SupportedNumChannels: std::memcpy(out, kChannelConfigs, sizeof(kChannelConfigs)); break;
        case kAudioUnitProperty_ParameterValueStrings: {
            const int ns = std::min(restauro::paramInfo(int(el)).steps, 8);
            CFStringRef v[8];
            for (int k = 0; k < ns; ++k) v[k] = CFStringCreateWithCString(nullptr, restauro::switchLabel(int(el), k), kCFStringEncodingUTF8);
            *(CFArrayRef*)out = CFArrayCreate(nullptr, (const void**)v, ns, &kCFTypeArrayCallBacks);
            for (int k = 0; k < ns; ++k) CFRelease(v[k]);
            break;
        }
        case kAudioUnitProperty_MaximumFramesPerSlice: *(UInt32*)out = s->maxFrames; break;
        case kAudioUnitProperty_BypassEffect: *(UInt32*)out = s->bypass; break;
        case kAudioUnitProperty_LastRenderError: *(OSStatus*)out = s->lastError; s->lastError = noErr; break;
        case kAudioUnitProperty_SetRenderCallback: *(AURenderCallbackStruct*)out = s->input; break;
        case kAudioUnitProperty_CocoaUI: {
            CFBundleRef b = CFBundleGetBundleWithIdentifier(CFSTR(RESTAURO_AU_BUNDLE_ID));
            if (!b) return kAudioUnitErr_InvalidProperty;
            AudioUnitCocoaViewInfo* v = (AudioUnitCocoaViewInfo*)out;
            v->mCocoaAUViewBundleLocation = CFBundleCopyBundleURL(b);
            v->mCocoaAUViewClass[0] = CFStringCreateWithCString(nullptr, RESTAURO_AU_VIEW_CLASS, kCFStringEncodingUTF8);
            break;
        }
        case kAudioUnitProperty_PresentPreset: {
            AUPreset* pr = (AUPreset*)out;
            pr->presetNumber = s->preset.presetNumber;
            pr->presetName = s->preset.presetName ? (CFStringRef)CFRetain(s->preset.presetName) : nullptr;
            break;
        }
        case kAudioUnitProperty_InPlaceProcessing: *(UInt32*)out = s->inPlace; break;
        case kAudioUnitProperty_RenderQuality: *(UInt32*)out = s->quality; break;
        case kAudioUnitProperty_ShouldAllocateBuffer: *(UInt32*)out = 1; break;
        case kAudioUnitProperty_CPULoad: *(Float64*)out = 0; break;
        case kRestauroAUPropertyCore: *(void**)out = &s->core; break;
        default: return kAudioUnitErr_InvalidProperty;
    }
    *ioSize = size;
    return noErr;
}

OSStatus SetProperty(void* p, AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, const void* in, UInt32 inSize) {
    Instance* s = self(p);
    UInt32 size = 0;
    Boolean w = false;
    OSStatus st = GetPropertyInfo(p, id, scope, el, &size, &w);
    if (st) return st;
    if (!w) return kAudioUnitErr_PropertyNotWritable;
    if (!in) {
        if (id == kAudioUnitProperty_SetRenderCallback) { s->input = {nullptr, nullptr}; return noErr; }
        if (id == kAudioUnitProperty_MakeConnection) { s->conn = {nullptr, 0, 0}; return noErr; }
        return kAudio_ParamError;
    }
    if (inSize < size) return kAudioUnitErr_InvalidPropertyValue;
    switch (id) {
        case kAudioUnitProperty_ClassInfo: return setClassInfo(s, *(const CFPropertyListRef*)in);
        case kAudioUnitProperty_MakeConnection: {
            const AudioUnitConnection* c = (const AudioUnitConnection*)in;
            if (c->destInputNumber != 0) return kAudioUnitErr_InvalidElement;
            s->conn = *c;
            if (c->sourceAudioUnit) s->input = {nullptr, nullptr};
            break;
        }
        case kAudioUnitProperty_SampleRate: {
            Float64 fs = *(const Float64*)in;
            if (!(fs > 0)) return kAudioUnitErr_InvalidPropertyValue;
            if (s->initialized && fs != s->fs) return kAudioUnitErr_Initialized;
            if (fs != s->fs) {
                s->fs = fs;
                s->notify(kAudioUnitProperty_SampleRate, kAudioUnitScope_Input, 0);
                s->notify(kAudioUnitProperty_SampleRate, kAudioUnitScope_Output, 0);
                s->notify(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0);
                s->notify(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0);
            }
            break;
        }
        case kAudioUnitProperty_StreamFormat: {
            const AudioStreamBasicDescription* f = (const AudioStreamBasicDescription*)in;
            if (f->mFormatID != kAudioFormatLinearPCM || !RestauroCore::channelsSupported(int(f->mChannelsPerFrame)) || f->mBitsPerChannel != 32 ||
                !(f->mFormatFlags & kAudioFormatFlagIsFloat) || !(f->mFormatFlags & kAudioFormatFlagIsNonInterleaved) || !(f->mSampleRate > 0))
                return kAudioUnitErr_FormatNotSupported;
            if (s->initialized && (f->mSampleRate != s->fs || f->mChannelsPerFrame != s->ch[scope == kAudioUnitScope_Output ? 1 : 0]))
                return kAudioUnitErr_Initialized;
            if (f->mChannelsPerFrame != s->ch[scope == kAudioUnitScope_Output ? 1 : 0]) {
                s->ch[scope == kAudioUnitScope_Output ? 1 : 0] = f->mChannelsPerFrame;
                s->notify(kAudioUnitProperty_StreamFormat, scope, 0);
            }
            if (f->mSampleRate != s->fs) {
                s->fs = f->mSampleRate;
                s->notify(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0);
                s->notify(kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0);
                s->notify(kAudioUnitProperty_SampleRate, kAudioUnitScope_Input, 0);
                s->notify(kAudioUnitProperty_SampleRate, kAudioUnitScope_Output, 0);
            }
            break;
        }
        case kAudioUnitProperty_MaximumFramesPerSlice: {
            UInt32 m = *(const UInt32*)in;
            if (m == 0) return kAudioUnitErr_InvalidPropertyValue;
            if (s->initialized && m != s->maxFrames) return kAudioUnitErr_Initialized;
            s->maxFrames = m;
            s->allocate();
            s->notify(kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0);
            break;
        }
        case kAudioUnitProperty_BypassEffect: {
            UInt32 b = *(const UInt32*)in ? 1 : 0;
            if (b != s->bypass) {
                s->bypass = b;
                s->core.setHostBypass(b != 0);
                s->notify(kAudioUnitProperty_BypassEffect, kAudioUnitScope_Global, 0);
            }
            break;
        }
        case kAudioUnitProperty_SetRenderCallback:
            s->input = *(const AURenderCallbackStruct*)in;
            if (s->input.inputProc) s->conn = {nullptr, 0, 0};
            break;
        case kAudioUnitProperty_PresentPreset: {
            const AUPreset* pr = (const AUPreset*)in;
            if (s->preset.presetName) CFRelease(s->preset.presetName);
            s->preset.presetNumber = pr->presetNumber;
            s->preset.presetName = pr->presetName ? (CFStringRef)CFRetain(pr->presetName) : CFSTR("Default");
            s->notify(kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0);
            break;
        }
        case kAudioUnitProperty_RenderQuality: s->quality = *(const UInt32*)in; break;
        case kAudioUnitProperty_InPlaceProcessing: s->inPlace = *(const UInt32*)in ? 1 : 0; break;
        case kAudioUnitProperty_HostCallbacks: s->host = *(const HostCallbackInfo*)in; break;
        case kAudioUnitProperty_ShouldAllocateBuffer:
        case kAudioUnitProperty_ContextName:
            break;
        default: return kAudioUnitErr_InvalidProperty;
    }
    return noErr;
}

OSStatus AddPropertyListener(void* p, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void* user) {
    Instance* s = self(p);
    std::lock_guard<std::mutex> g(s->lmx);
    s->listeners.push_back({id, proc, user});
    return noErr;
}
OSStatus RemovePropertyListener(void* p, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc) {
    Instance* s = self(p);
    std::lock_guard<std::mutex> g(s->lmx);
    s->listeners.erase(std::remove_if(s->listeners.begin(), s->listeners.end(),
                                      [&](const PropListener& l) { return l.id == id && l.proc == proc; }), s->listeners.end());
    return noErr;
}
OSStatus RemovePropertyListenerWithUserData(void* p, AudioUnitPropertyID id, AudioUnitPropertyListenerProc proc, void* user) {
    Instance* s = self(p);
    std::lock_guard<std::mutex> g(s->lmx);
    s->listeners.erase(std::remove_if(s->listeners.begin(), s->listeners.end(),
                                      [&](const PropListener& l) { return l.id == id && l.proc == proc && l.user == user; }), s->listeners.end());
    return noErr;
}

OSStatus GetParameter(void* p, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement, AudioUnitParameterValue* out) {
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    if (!out) return kAudio_ParamError;
    RestauroCore& c = self(p)->core;
    if (!c.hasParam(int(id))) return kAudioUnitErr_InvalidParameter;
    *out = AudioUnitParameterValue(c.param(int(id)));
    return noErr;
}
OSStatus SetParameter(void* p, AudioUnitParameterID id, AudioUnitScope scope, AudioUnitElement, AudioUnitParameterValue v, UInt32) {
    if (scope != kAudioUnitScope_Global) return kAudioUnitErr_InvalidScope;
    RestauroCore& c = self(p)->core;
    if (!c.hasParam(int(id))) return kAudioUnitErr_InvalidParameter;
    c.setParamFromHost(int(id), v);
    return noErr;
}
OSStatus ScheduleParameters(void* p, const AudioUnitParameterEvent* ev, UInt32 n) {
    for (UInt32 i = 0; i < n; ++i) {
        const AudioUnitParameterEvent& e = ev[i];
        AudioUnitParameterValue v = e.eventType == kParameterEvent_Immediate ? e.eventValues.immediate.value : e.eventValues.ramp.endValue;
        OSStatus st = SetParameter(p, e.parameter, e.scope, e.element, v, 0);
        if (st) return st;
    }
    return noErr;
}

OSStatus Initialize(void* p) {
    Instance* s = self(p);
    if (s->initialized) return noErr;
    if (s->ch[0] != s->ch[1]) return kAudioUnitErr_FormatNotSupported;  // ingressi = uscite
    s->allocate();
    s->core.prepare(s->fs, int(s->maxFrames), int(s->ch[1]));
    s->initialized = true;
    s->notify(kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0);
    return noErr;
}
OSStatus Uninitialize(void* p) {
    self(p)->initialized = false;
    return noErr;
}
OSStatus Reset(void* p, AudioUnitScope, AudioUnitElement) {
    self(p)->core.reset();
    return noErr;
}

OSStatus AddRenderNotify(void* p, AURenderCallback proc, void* user) {
    Instance* s = self(p);
    std::lock_guard<std::mutex> g(s->lmx);
    s->notifies.push_back({proc, user});
    return noErr;
}
OSStatus RemoveRenderNotify(void* p, AURenderCallback proc, void* user) {
    Instance* s = self(p);
    std::lock_guard<std::mutex> g(s->lmx);
    s->notifies.erase(std::remove_if(s->notifies.begin(), s->notifies.end(),
                                     [&](const RenderNotify& r) { return r.proc == proc && r.user == user; }), s->notifies.end());
    return noErr;
}

OSStatus Render(void* p, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* ts, UInt32 bus, UInt32 n, AudioBufferList* io) {
    Instance* s = self(p);
    if (!s->initialized) return kAudioUnitErr_Uninitialized;
    if (bus != 0) return kAudioUnitErr_InvalidElement;
    if (n > s->maxFrames) { s->lastError = kAudioUnitErr_TooManyFramesToProcess; return kAudioUnitErr_TooManyFramesToProcess; }
    const UInt32 nch = s->ch[1];
    if (!io || io->mNumberBuffers != nch) return kAudio_ParamError;

    AudioUnitRenderActionFlags tmpFlags = 0;
    if (!flags) flags = &tmpFlags;
    // notifiche di render: se la lista sta cambiando proprio ora si salta questo blocco (niente attese nel thread audio)
    const bool notifyOk = s->lmx.try_lock();
    if (notifyOk) {
        for (auto& r : s->notifies) {
            AudioUnitRenderActionFlags f = *flags | kAudioUnitRenderAction_PreRender;
            r.proc(r.user, &f, ts, bus, n, io);
        }
    }

    // ingresso: stesso tempo, buffer nostri (chi fornisce l'audio puo' sostituire i puntatori)
    struct { AudioBufferList l; AudioBuffer extra[RestauroCore::kMaxCh]; } in;
    in.l.mNumberBuffers = nch;
    bool useOut = s->inPlace != 0;
    for (UInt32 c = 0; c < nch; ++c) useOut = useOut && io->mBuffers[c].mData;
    for (UInt32 c = 0; c < nch; ++c)
        in.l.mBuffers[c] = {1, n * 4, useOut ? io->mBuffers[c].mData : s->inBuf.data() + size_t(c) * s->maxFrames};
    AudioUnitRenderActionFlags inFlags = 0;
    OSStatus st;
    if (s->conn.sourceAudioUnit) st = AudioUnitRender(s->conn.sourceAudioUnit, &inFlags, ts, s->conn.sourceOutputNumber, n, &in.l);
    else if (s->input.inputProc) st = s->input.inputProc(s->input.inputProcRefCon, &inFlags, ts, 0, n, &in.l);
    else st = kAudioUnitErr_NoConnection;
    if (st) { s->lastError = st; if (notifyOk) s->lmx.unlock(); return st; }
    const float* inp[RestauroCore::kMaxCh];
    float* outp[RestauroCore::kMaxCh];
    for (UInt32 c = 0; c < nch; ++c) {
        inp[c] = (const float*)in.l.mBuffers[c].mData;
        if (!inp[c]) { if (notifyOk) s->lmx.unlock(); return kAudioUnitErr_NoConnection; }
        if (!io->mBuffers[c].mData) io->mBuffers[c].mData = s->outBuf.data() + size_t(c) * s->maxFrames;
        outp[c] = (float*)io->mBuffers[c].mData;
        io->mBuffers[c].mDataByteSize = n * 4;
        io->mBuffers[c].mNumberChannels = 1;
    }
    Boolean playing = false, changed = false, cycling = false;
    Float64 pos = 0, c0 = 0, c1 = 0;
    const bool tr = s->host.transportStateProc && s->host.transportStateProc(s->host.hostUserData, &playing, &changed, &pos, &cycling, &c0, &c1) == noErr;
    restauro::HostMusic mu;  // tempo, metro e battute: il righello dello SPETTRO segue la griglia della DAW
    Float64 beat = 0, bpm = 0;
    if (tr && s->host.beatAndTempoProc && s->host.beatAndTempoProc(s->host.hostUserData, &beat, &bpm) == noErr && bpm > 0) {
        mu.tempo = bpm; mu.ppq = beat; mu.hasPos = true;
    }
    UInt32 toBeat = 0, den = 0;
    Float32 num = 0;
    Float64 down = 0;
    if (mu.hasPos && s->host.musicalTimeLocationProc &&
        s->host.musicalTimeLocationProc(s->host.hostUserData, &toBeat, &num, &den, &down) == noErr && num > 0 && den > 0) {
        mu.num = int(num + 0.5f); mu.den = int(den); mu.hasSig = true; mu.bar = down; mu.hasBar = true;
    }
    s->core.setTransport(tr, playing, (long long)std::llround(pos), mu);
    s->core.process(inp, outp, int(nch), int(n));
    *flags &= ~kAudioUnitRenderAction_OutputIsSilence;

    if (notifyOk) {
        for (auto& r : s->notifies) {
            AudioUnitRenderActionFlags f = *flags | kAudioUnitRenderAction_PostRender;
            r.proc(r.user, &f, ts, bus, n, io);
        }
        s->lmx.unlock();
    }
    return noErr;
}

// ---------- tabella dei selettori
OSStatus Open(void* p, AudioComponentInstance ci) {
    self(p)->ci = ci;
    return noErr;
}
OSStatus Close(void* p) {
    Instance* s = self(p);
    s->alive->store(false);
    if (s->preset.presetName) CFRelease(s->preset.presetName);
    delete s;
    return noErr;
}

AudioComponentMethod Lookup(SInt16 sel) {
    switch (sel) {
        case kAudioUnitInitializeSelect: return (AudioComponentMethod)Initialize;
        case kAudioUnitUninitializeSelect: return (AudioComponentMethod)Uninitialize;
        case kAudioUnitGetPropertyInfoSelect: return (AudioComponentMethod)GetPropertyInfo;
        case kAudioUnitGetPropertySelect: return (AudioComponentMethod)GetProperty;
        case kAudioUnitSetPropertySelect: return (AudioComponentMethod)SetProperty;
        case kAudioUnitAddPropertyListenerSelect: return (AudioComponentMethod)AddPropertyListener;
        case kAudioUnitRemovePropertyListenerSelect: return (AudioComponentMethod)RemovePropertyListener;
        case kAudioUnitRemovePropertyListenerWithUserDataSelect: return (AudioComponentMethod)RemovePropertyListenerWithUserData;
        case kAudioUnitGetParameterSelect: return (AudioComponentMethod)GetParameter;
        case kAudioUnitSetParameterSelect: return (AudioComponentMethod)SetParameter;
        case kAudioUnitScheduleParametersSelect: return (AudioComponentMethod)ScheduleParameters;
        case kAudioUnitRenderSelect: return (AudioComponentMethod)Render;
        case kAudioUnitResetSelect: return (AudioComponentMethod)Reset;
        case kAudioUnitAddRenderNotifySelect: return (AudioComponentMethod)AddRenderNotify;
        case kAudioUnitRemoveRenderNotifySelect: return (AudioComponentMethod)RemoveRenderNotify;
        default: return nullptr;
    }
}

}  // namespace

extern "C" __attribute__((visibility("default"))) void* RestauroAUFactory(const AudioComponentDescription* d) {
    Instance* s = new (std::nothrow) Instance(d ? d->componentSubType : OSType(kRestauroAUSubtype));
    if (!s) return nullptr;
    s->iface.Open = Open;
    s->iface.Close = Close;
    s->iface.Lookup = Lookup;
    s->iface.reserved = nullptr;
    return &s->iface;
}
