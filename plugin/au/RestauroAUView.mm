// FCP RESTAURO - finestra dell'Audio Unit: l'host chiede la vista a questa classe (kAudioUnitProperty_CocoaUI).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <Cocoa/Cocoa.h>

#include "../core/RestauroCore.h"
#include "../ui/WebEditor.h"
#include "RestauroAU.h"

@interface FCPRestauroAUViewFactory : NSObject <AUCocoaUIBase>
@end

@implementation FCPRestauroAUViewFactory
- (unsigned)interfaceVersion { return 0; }
- (NSString*)description { return @"FCP RESTAURO"; }
- (NSView*)uiViewForAudioUnit:(AudioUnit)au withSize:(NSSize)size {
    void* core = nullptr;
    UInt32 sz = sizeof core;
    if (AudioUnitGetProperty(au, kRestauroAUPropertyCore, kAudioUnitScope_Global, 0, &core, &sz) || !core) return nil;
    // il rack si scala da solo; sotto la misura predefinita le scritte diventano troppo piccole
    double w, h, mw, mh;
    restauroEditorSize((restauro::RestauroCore*)core, w, h, mw, mh);
    if (((restauro::RestauroCore*)core)->module() < 0) { w = MAX(w, size.width); h = MAX(h, size.height); }  // i moduli restano piccoli
    void* v = restauroCreateEditor((restauro::RestauroCore*)core, restauroUiDir(), w, h);
    return (__bridge_transfer NSView*)v;
}
@end
