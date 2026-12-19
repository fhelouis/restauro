// FCP RESTAURO - finestra del plugin (WKWebView), dal codice di FCP PRECISION. Compilato con ARC.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
// I nomi delle classi Objective-C finiscono con RESTAURO_UI_SUFFIX (AU / VST3): due formati dello stesso
// plugin caricati nella stessa DAW non devono avere classi con lo stesso nome.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include <dlfcn.h>

#include <memory>
#include <string>

#include "WebEditor.h"
#include "../core/Account.h"
#include "../core/RestauroCore.h"
#include "restauro/Json.h"

#ifndef RESTAURO_UI_SUFFIX
#define RESTAURO_UI_SUFFIX _Dev
#endif
#define HOM_CAT2(a, b) a##b
#define HOM_CAT(a, b) HOM_CAT2(a, b)
#define HOM_CLASS(n) HOM_CAT(n, RESTAURO_UI_SUFFIX)

#define SchemeHandler HOM_CLASS(FCPRestauroScheme)
#define Bridge HOM_CLASS(FCPRestauroBridge)
#define EditorView HOM_CLASS(FCPRestauroEditorView)
#define WebView HOM_CLASS(FCPRestauroWebView)

using restauro::RestauroCore;

// Server delle licenze dell'ecosistema FCP (Google Apps Script, sola lettura con action "status").
static NSString* const kLicenseUrl =
    @"https://script.google.com/macros/s/AKfycbzcNs9qtD67_cmCjNOPdhsZIZLbBZHByu_RTJFM9QLEScBsRMWdf1kpXIr1FefgTRA/exec";
// La finestra di sostegno compare una volta per sessione della DAW (per processo), alla prima apertura del plugin.
static bool gNagShown = false;
// Messaggi di Feliciano agli utenti (stesso file di VIXER e FCP Factory, sola lettura, nessun dato inviato).
static NSString* const kMessagesUrl = @"https://felicianochiriaco.it/factory/messages.json";

// File condivisi dalle istanze del plugin: ~/Library/Application Support/FCP RESTAURO/<nome>.json
static NSString* storePath(NSString* name) {
    if (![name isEqualToString:@"lang"] && ![name isEqualToString:@"license"] && ![name isEqualToString:@"presets"] &&
        ![name isEqualToString:@"msgseen"] && ![name isEqualToString:@"guide"] && ![name isEqualToString:@"guide-editor"] && ![name isEqualToString:@"editor"] && ![name isEqualToString:@"chains"]) return nil;
    // stessa cartella di account.json (FCP_RESTAURO_DIR nelle prove)
    NSString* dir = [NSString stringWithUTF8String:restauro::account::dir().c_str()];
    if (!dir.length) return nil;
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    return [dir stringByAppendingPathComponent:[name stringByAppendingString:@".json"]];
}
using Link = std::shared_ptr<RestauroCore::UiLink>;

// Ponte JavaScript: window.restauro (vedi ui/app.js e ui/about.js)
static NSString* const kBridgeJs =
    @"(() => {\n"
     "  const h = window.webkit.messageHandlers.restauro;\n"
     "  const ls = [], es = [];\n"
     "  window.__pe = ev => { for (const f of ls) { try { f(ev); } catch (e) { console.error(e); } } };\n"
     "  window.__ed = ev => { for (const f of es) { try { f(ev); } catch (e) { console.error(e); } } };\n"
     "  const call = (kind, data) => h.postMessage({ kind, data: data == null ? '' : data });\n"
     "  window.restauro = {\n"
     "    plugin: true,\n"
     "    editor: { send: cmd => call('esend', JSON.stringify(cmd)), onEvent: fn => { es.push(fn); call('eready'); }, save: name => call('saveDialog', name) },\n"
     "    send: cmd => call('send', JSON.stringify(cmd)),\n"
     "    info: () => call('version').then(v => ({ plugin: true, version: v })),\n"
     "    messagesText: () => call('messages'),\n"
     "    onEvent: fn => { ls.push(fn); call('ready'); },\n"
     "    store: name => call('storeGet', name),\n"
     "    storeSet: (name, text) => call('storeSet', JSON.stringify({ name, text })),\n"
     "    licensePost: body => call('licensePost', JSON.stringify(body)),\n"
     "    openUrl: u => call('openUrl', u),\n"
     "    nagState: () => call('nagState').then(v => v === '1'),\n"
     "    nagDone: () => call('nagDone'),\n"
     "    account: () => call('accountGet').then(t => { try { return JSON.parse(t); } catch (e) { return { email: '', valid: false }; } }),\n"
     "    setAccount: (email, lang) => call('accountSet', JSON.stringify({ email, lang })).then(t => { try { return JSON.parse(t); } catch (e) { return { ok: false, error: 'failed' }; } })\n"
     "  };\n"
     "})();\n";

// ---------- file dell'interfaccia serviti come restauro://ui/...
@interface SchemeHandler : NSObject <WKURLSchemeHandler>
@property(nonatomic, copy) NSString* root;
@end

@implementation SchemeHandler
- (void)webView:(WKWebView*)webView startURLSchemeTask:(id<WKURLSchemeTask>)task {
    NSString* rel = task.request.URL.path;
    if (rel.length == 0 || [rel isEqualToString:@"/"]) rel = @"/index.html";
    NSData* data = nil;
    if (![rel containsString:@".."]) data = [NSData dataWithContentsOfFile:[self.root stringByAppendingString:rel]];
    if (!data) {
        [task didFailWithError:[NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorFileDoesNotExist userInfo:nil]];
        return;
    }
    NSString* ext = rel.pathExtension.lowercaseString;
    NSString* mime = @"application/octet-stream";
    if ([ext isEqualToString:@"html"]) mime = @"text/html";
    else if ([ext isEqualToString:@"js"]) mime = @"text/javascript";
    else if ([ext isEqualToString:@"css"]) mime = @"text/css";
    else if ([ext isEqualToString:@"svg"]) mime = @"image/svg+xml";
    else if ([ext isEqualToString:@"png"]) mime = @"image/png";
    NSURLResponse* r = [[NSURLResponse alloc] initWithURL:task.request.URL MIMEType:mime
                                    expectedContentLength:(NSInteger)data.length textEncodingName:@"utf-8"];
    [task didReceiveResponse:r];
    [task didReceiveData:data];
    [task didFinish];
}
- (void)webView:(WKWebView*)webView stopURLSchemeTask:(id<WKURLSchemeTask>)task {}
@end

// ---------- messaggi dalla pagina
@interface Bridge : NSObject <WKScriptMessageHandlerWithReply> {
  @public
    Link link;
}
@property(nonatomic, weak) WKWebView* web;
@end

@implementation Bridge
- (void)userContentController:(WKUserContentController*)ucc
      didReceiveScriptMessage:(WKScriptMessage*)message
                 replyHandler:(void (^)(id _Nullable, NSString* _Nullable))reply {
    NSDictionary* body = [message.body isKindOfClass:[NSDictionary class]] ? message.body : @{};
    NSString* kind = [body[@"kind"] isKindOfClass:[NSString class]] ? body[@"kind"] : @"";
    NSString* data = [body[@"data"] isKindOfClass:[NSString class]] ? body[@"data"] : @"";
    std::string d = data.UTF8String ? data.UTF8String : "";

    if ([kind isEqualToString:@"storeGet"]) {
        NSString* f = storePath(data);
        reply(f ? [NSString stringWithContentsOfFile:f encoding:NSUTF8StringEncoding error:nil] : nil, nil);
        return;
    }
    if ([kind isEqualToString:@"storeSet"]) {
        NSDictionary* o = [NSJSONSerialization JSONObjectWithData:[data dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        NSString* f = [o isKindOfClass:[NSDictionary class]] && [o[@"name"] isKindOfClass:[NSString class]] ? storePath(o[@"name"]) : nil;
        if (f && [o[@"text"] isKindOfClass:[NSString class]])
            [(NSString*)o[@"text"] writeToFile:f atomically:YES encoding:NSUTF8StringEncoding error:nil];
        reply(nil, nil);
        return;
    }
    if ([kind isEqualToString:@"licensePost"]) {  // solo verso il server delle licenze, risposta come testo
        NSMutableURLRequest* rq = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:kLicenseUrl]
                                                          cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:10];
        rq.HTTPMethod = @"POST";
        [rq setValue:@"text/plain;charset=utf-8" forHTTPHeaderField:@"Content-Type"];
        rq.HTTPBody = [data dataUsingEncoding:NSUTF8StringEncoding];
        [[[NSURLSession sharedSession] dataTaskWithRequest:rq completionHandler:^(NSData* body, NSURLResponse* r, NSError* e) {
            NSString* t = (!e && body) ? [[NSString alloc] initWithData:body encoding:NSUTF8StringEncoding] : nil;
            dispatch_async(dispatch_get_main_queue(), ^{ reply(t, nil); });
        }] resume];
        return;
    }
    if ([kind isEqualToString:@"openUrl"]) {  // solo indirizzi web (sito, PayPal per la donazione)
        NSURL* u = [NSURL URLWithString:data];
        if (u && [u.scheme isEqualToString:@"https"]) [[NSWorkspace sharedWorkspace] openURL:u];
        reply(nil, nil);
        return;
    }
    if ([kind isEqualToString:@"accountGet"]) {  // email obbligatoria: rilegge account.json (anche se inserita nell'app)
        restauro::account::refresh();
        restauro::account::Data a = restauro::account::load();
        bool ok = restauro::account::validEmail(a.email);
        std::string j = std::string("{\"email\":") + restauro::JsonWriter::quote(ok ? a.email : std::string()) +
                        ",\"valid\":" + (ok ? "true" : "false") + "}";
        reply([NSString stringWithUTF8String:j.c_str()], nil);
        return;
    }
    if ([kind isEqualToString:@"accountSet"]) {  // controllo, invio al server (fuori dal thread principale), salvataggio
        NSDictionary* o = [NSJSONSerialization JSONObjectWithData:[data dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
        NSString* em = [o isKindOfClass:[NSDictionary class]] && [o[@"email"] isKindOfClass:[NSString class]] ? o[@"email"] : @"";
        NSString* lg = [o isKindOfClass:[NSDictionary class]] && [o[@"lang"] isKindOfClass:[NSString class]] ? o[@"lang"] : @"en";
        std::string email = em.UTF8String ? em.UTF8String : "", lang = [lg isEqualToString:@"it"] ? "it" : "en";
        std::string tag;
        {
            std::lock_guard<std::mutex> g(link->m);
            tag = link->core ? link->core->versionTag() : std::string("plugin");
        }
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            restauro::account::Reply r = restauro::account::submit(email, tag, lang);
            NSString* t = r == restauro::account::Reply::Ok ? @"{\"ok\":true}"
                        : r == restauro::account::Reply::InvalidEmail ? @"{\"ok\":false,\"error\":\"invalid_email\"}"
                        : @"{\"ok\":true,\"offline\":true}";
            dispatch_async(dispatch_get_main_queue(), ^{ reply(t, nil); });
        });
        return;
    }
    if ([kind isEqualToString:@"messages"]) {  // solo il file dei messaggi sul sito, risposta come testo
        if (getenv("FCP_NOMSG")) { reply(nil, nil); return; }
        NSURLRequest* rq = [NSURLRequest requestWithURL:[NSURL URLWithString:kMessagesUrl]
                                            cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:6];
        [[[NSURLSession sharedSession] dataTaskWithRequest:rq completionHandler:^(NSData* body, NSURLResponse* r, NSError* e) {
            NSInteger code = [r isKindOfClass:[NSHTTPURLResponse class]] ? ((NSHTTPURLResponse*)r).statusCode : 0;
            NSString* t = (!e && body && code == 200) ? [[NSString alloc] initWithData:body encoding:NSUTF8StringEncoding] : nil;
            dispatch_async(dispatch_get_main_queue(), ^{ reply(t, nil); });
        }] resume];
        return;
    }
    if ([kind isEqualToString:@"version"]) {
        std::string v;
        {
            std::lock_guard<std::mutex> g(link->m);
            v = link->core ? link->core->versionTag() : std::string();
        }
        reply([NSString stringWithUTF8String:v.c_str()], nil);
        return;
    }
    if ([kind isEqualToString:@"saveDialog"]) {  // EXPORT dall'editor
        NSSavePanel* sp = [NSSavePanel savePanel];
        sp.nameFieldStringValue = data.length ? data : @"restored.wav";
        sp.title = @"Export";
        void (^fin)(NSModalResponse) = ^(NSModalResponse r) { reply(r == NSModalResponseOK ? sp.URL.path : nil, nil); };
        NSWindow* w = self.web.window;
        if (w) [sp beginSheetModalForWindow:w completionHandler:fin];
        else [sp beginWithCompletionHandler:fin];
        return;
    }
    if ([kind isEqualToString:@"nagState"]) { reply(gNagShown ? @"1" : @"0", nil); return; }
    if ([kind isEqualToString:@"nagDone"]) { gNagShown = true; reply(nil, nil); return; }

    std::lock_guard<std::mutex> g(link->m);
    RestauroCore* core = link->core;
    if (!core) { reply(nil, nil); return; }
    if ([kind isEqualToString:@"ready"] || [kind isEqualToString:@"eready"]) {  // pannello (e moduli) o editor con lo spettro
        __weak WKWebView* weakWeb = self.web;
        const bool ed = [kind isEqualToString:@"eready"];
        auto sink = [weakWeb, ed](const std::string& json) {
            // UTF-8 esplicito: stringWithFormat con %s userebbe la codifica di sistema (MacRoman) e rovinerebbe "·" e accenti
            NSString* body = [[NSString alloc] initWithBytes:json.data() length:json.size() encoding:NSUTF8StringEncoding];
            if (!body) return;
            NSString* js = [NSString stringWithFormat:ed ? @"window.__ed&&window.__ed(%@)" : @"window.__pe(%@)", body];
            dispatch_async(dispatch_get_main_queue(), ^{
                WKWebView* w = weakWeb;
                if (w) [w evaluateJavaScript:js completionHandler:nil];
            });
        };
        if (ed) { core->detachUi(); core->attachEditor(sink); }
        else { core->detachEditor(); core->attachUi(sink); }
        reply(nil, nil);
    } else if ([kind isEqualToString:@"send"]) {
        core->handle(d);
        reply(nil, nil);
    } else if ([kind isEqualToString:@"esend"]) {
        core->handleEditor(d);
        reply(nil, nil);
    } else {
        reply(nil, nil);
    }
}
@end

// ---------- WKWebView che accetta il primo clic: nella finestra FX della DAW (non attiva) il primo clic
// altrimenti serve solo ad attivare la finestra e i pulsanti sembrano non rispondere.
@interface WebView : WKWebView
@end
@implementation WebView
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
@end

// ---------- vista contenitore
@interface EditorView : NSView {
  @public
    Link link;
}
@property(nonatomic, strong) WKWebView* web;
@property(nonatomic, strong) Bridge* bridge;
- (void)detach;
@end

@implementation EditorView
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (void)detach {
    if (link) {
        std::lock_guard<std::mutex> g(link->m);
        if (link->core) { link->core->detachUi(); link->core->detachEditor(); }
    }
    if (self.web) {
        [self.web.configuration.userContentController removeScriptMessageHandlerForName:@"restauro"];
        [self.web stopLoading];
    }
}
- (void)dealloc { [self detach]; }
@end

void* restauroCreateEditor(RestauroCore* core, const char* uiDir, double width, double height) {
    @autoreleasepool {
        NSRect frame = NSMakeRect(0, 0, width, height);
        EditorView* view = [[EditorView alloc] initWithFrame:frame];
        view->link = core->uiLink();
        view.autoresizesSubviews = YES;

        WKWebViewConfiguration* cfg = [[WKWebViewConfiguration alloc] init];
        SchemeHandler* sh = [[SchemeHandler alloc] init];
        sh.root = [NSString stringWithUTF8String:uiDir ? uiDir : ""];
        [cfg setURLSchemeHandler:sh forURLScheme:@"restauro"];
        Bridge* bridge = [[Bridge alloc] init];
        bridge->link = core->uiLink();
        WKUserContentController* ucc = cfg.userContentController;
        [ucc addUserScript:[[WKUserScript alloc] initWithSource:kBridgeJs
                                                  injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                               forMainFrameOnly:YES]];
        [ucc addScriptMessageHandlerWithReply:bridge contentWorld:WKContentWorld.pageWorld name:@"restauro"];

        WKWebView* web = [[WebView alloc] initWithFrame:view.bounds configuration:cfg];
        web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [web setValue:@NO forKey:@"drawsBackground"];
        bridge.web = web;
        view.web = web;
        view.bridge = bridge;
        [view addSubview:web];
        NSString* page = core->module() >= 0 ? [NSString stringWithFormat:@"restauro://ui/editor/mini/index.html?m=%s", restauro::moduleKey(core->module())]
                       : core->editorPage() ? @"restauro://ui/editor/index.html" : @"restauro://ui/index.html";
        [web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:page]]];
        return (__bridge_retained void*)view;
    }
}

void restauroReleaseEditor(void* v) {
    if (!v) return;
    EditorView* view = (__bridge_transfer EditorView*)v;
    [view detach];
    [view removeFromSuperview];
    view = nil;
}

void restauroAttachEditor(void* v, void* parent) {
    if (!v || !parent) return;
    NSView* view = (__bridge NSView*)v;
    NSView* p = (__bridge NSView*)parent;
    [p addSubview:view];
}

void restauroResizeEditor(void* v, double width, double height) {
    if (!v) return;
    NSView* view = (__bridge NSView*)v;
    [view setFrame:NSMakeRect(0, 0, width, height)];
}

static void uiAnchor() {}
const char* restauroUiDir() {
    static std::string dir = [] {
        Dl_info info;
        if (!dladdr((const void*)&uiAnchor, &info) || !info.dli_fname) return std::string();
        std::string exe = info.dli_fname;            // .../Contents/MacOS/binario
        size_t s = exe.rfind('/');
        if (s == std::string::npos) return std::string();
        return exe.substr(0, s) + "/../Resources/ui";
    }();
    return dir.c_str();
}
