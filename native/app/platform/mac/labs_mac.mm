// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native (Mac): the window of a Lab (labs/labs.h): the web view with the page, served from the synced folder, and
// in the title bar where it plays. What the page says and is told goes through LabDesk; nothing here knows what is in it.
#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>
#import <Speech/Speech.h>
#import <WebKit/WebKit.h>

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>

#include "labs/labs.h"
#include "platform/mac/labs_mac.h"

using fn::labs::LabDesk;
using fn::labs::LabFolder;
using fn::labs::LabWindow;

static NSString* ns(const std::string& s) { return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @""; }
static NSString* const kScheme = @"fortuan-lab";

// the page's files, by their place in the folder's site/
@interface FNLabFiles : NSObject <WKURLSchemeHandler>
@property(nonatomic) std::shared_ptr<LabDesk> desk;
@end
@implementation FNLabFiles
- (void)webView:(WKWebView*)v startURLSchemeTask:(id<WKURLSchemeTask>)t {
  NSURL* u = t.request.URL;
  NSString* p = u.path.stringByRemovingPercentEncoding ?: u.path;
  while ([p hasPrefix:@"/"]) p = [p substringFromIndex:1];
  if (!p.length) p = @"index.html";
  const std::string file = _desk->folder().file(p.UTF8String);
  NSData* d = file.empty() ? nil : [NSData dataWithContentsOfFile:ns(file) options:NSDataReadingMappedIfSafe error:nil];
  NSMutableDictionary* h = [@{@"Cache-Control" : @"no-store", @"Content-Type" : ns(LabFolder::mime(p.UTF8String))} mutableCopy];
  NSInteger code = d ? 200 : 404;
  if (!d) d = NSData.data;
  if (NSString* r = [t.request valueForHTTPHeaderField:@"Range"]; code == 200 && [r hasPrefix:@"bytes="]) {  // an <audio> asks in parts
    NSArray<NSString*>* ab = [[r substringFromIndex:6] componentsSeparatedByString:@"-"];
    const long long all = (long long)d.length, a = ab[0].longLongValue, b = ab.count > 1 && ab[1].length ? MIN(ab[1].longLongValue, all - 1) : all - 1;
    if (ab[0].length && a <= b) {
      h[@"Content-Range"] = [NSString stringWithFormat:@"bytes %lld-%lld/%lld", a, b, all];
      d = [d subdataWithRange:NSMakeRange((NSUInteger)a, (NSUInteger)(b - a + 1))];
      code = 206;
    }
  }
  h[@"Accept-Ranges"] = @"bytes";
  h[@"Content-Length"] = [NSString stringWithFormat:@"%lu", (unsigned long)d.length];
  [t didReceiveResponse:[[NSHTTPURLResponse alloc] initWithURL:u statusCode:code HTTPVersion:@"HTTP/1.1" headerFields:h]];
  [t didReceiveData:d];
  [t didFinish];
}
- (void)webView:(WKWebView*)v stopURLSchemeTask:(id<WKURLSchemeTask>)t {}  // each one is answered at once
@end

// Talking into a page's note box: the microphone the Mac uses, and the Mac's own speech recognition, on the Mac itself where it
// can. Only while the page's button is on. Fortuan's own input and output are not touched.
@interface FNLabMic : NSObject <AVCaptureAudioDataOutputSampleBufferDelegate>
@property(nonatomic, copy) void (^say)(NSDictionary*);  // on the main thread: {state, reason} or {text, done}
- (void)start:(NSString*)lang;
- (void)stop;
- (void)drop;
@end
@implementation FNLabMic {
  AVCaptureSession* _session;
  SFSpeechRecognizer* _ears;
  SFSpeechAudioBufferRecognitionRequest* _ask;  // guarded by self
  SFSpeechRecognitionTask* _task;
  int _turn;      // answers of an earlier start are not for this one
  bool _on, _ending;
}
- (void)end:(NSString*)why {
  if (!_on) return;
  _on = false; _ending = false; ++_turn;
  [_session stopRunning]; _session = nil;
  @synchronized(self) { [_ask endAudio]; _ask = nil; }
  [_task cancel]; _task = nil;
  if (_say) _say(@{@"state" : @"idle", @"reason" : why});
}
- (void)start:(NSString*)lang {
  if (_on) return;
  _on = true; _ending = false;
  const int turn = ++_turn;
  __weak FNLabMic* me = self;
  [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus s) {
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL yes) {
      dispatch_async(dispatch_get_main_queue(), ^{ [me allowed:yes && s == SFSpeechRecognizerAuthorizationStatusAuthorized turn:turn lang:lang]; });
    }];
  }];
}
- (void)allowed:(BOOL)yes turn:(int)turn lang:(NSString*)lang {
  if (turn != _turn || !_on) return;
  if (!yes) { [self end:@"not_granted"]; return; }
  if ([lang isEqual:@"en"] || !lang.length) lang = @"en-US";
  _ears = [[SFSpeechRecognizer alloc] initWithLocale:[NSLocale localeWithLocaleIdentifier:lang]];
  if (!_ears.available) { [self end:@"unavailable"]; return; }
  AVCaptureDevice* d = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeAudio];
  AVCaptureDeviceInput* i = d ? [AVCaptureDeviceInput deviceInputWithDevice:d error:nil] : nil;
  AVCaptureAudioDataOutput* o = [AVCaptureAudioDataOutput new];
  _session = [AVCaptureSession new];
  if (!i || ![_session canAddInput:i] || ![_session canAddOutput:o]) { [self end:@"upstream_error"]; return; }
  [_session addInput:i];
  [_session addOutput:o];
  [o setSampleBufferDelegate:self queue:dispatch_queue_create("fortuan.lab.mic", DISPATCH_QUEUE_SERIAL)];
  [self listen];
  AVCaptureSession* s = _session;
  __weak FNLabMic* me = self;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{  // starting takes a moment, and would hold the window
    [s startRunning];
    dispatch_async(dispatch_get_main_queue(), ^{ [me running:turn]; });
  });
}
- (void)running:(int)turn {
  if (turn != _turn || !_on) return;
  if (!_session.running) { [self end:@"upstream_error"]; return; }
  _say(@{@"state" : @"listening"});
}
- (void)listen {
  SFSpeechAudioBufferRecognitionRequest* q = [SFSpeechAudioBufferRecognitionRequest new];
  q.shouldReportPartialResults = YES;
  q.taskHint = SFSpeechRecognitionTaskHintDictation;
  if (_ears.supportsOnDeviceRecognition) q.requiresOnDeviceRecognition = YES;
  if (@available(macOS 13.0, *)) q.addsPunctuation = YES;
  @synchronized(self) { _ask = q; }
  const int turn = _turn;
  __weak FNLabMic* me = self;
  _task = [_ears recognitionTaskWithRequest:q resultHandler:^(SFSpeechRecognitionResult* r, NSError* e) {
    NSString* t = r.bestTranscription.formattedString;
    const BOOL done = r.isFinal;
    dispatch_async(dispatch_get_main_queue(), ^{ [me heard:t done:done failed:e != nil turn:turn from:q]; });
  }];
}
- (void)heard:(NSString*)t done:(BOOL)done failed:(BOOL)failed turn:(int)turn from:(SFSpeechAudioBufferRecognitionRequest*)q {
  if (turn != _turn || !_on || q != _ask) return;
  if (t) _say(@{@"text" : t, @"done" : @(done)});
  if (!done && !failed) return;
  if (_ending) { [self end:@"stopped"]; return; }
  // it closes a text by itself after a long pause, or finds no words in a silence: it goes on listening until the button is pressed
  if (failed && !_session.running) { [self end:@"upstream_error"]; return; }
  __weak FNLabMic* me = self;
  @synchronized(self) { _ask = nil; }
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (failed ? 500 : 0) * (int64_t)NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [me again:turn]; });
}
- (void)again:(int)turn { if (turn == _turn && _on && !_ending) [self listen]; }
- (void)stop {
  if (!_on || _ending) return;
  _ending = true;
  [_session stopRunning];
  bool open;
  @synchronized(self) { open = _ask; [_ask endAudio]; }
  if (!open) { [self end:@"stopped"]; return; }
  const int turn = _turn;
  __weak FNLabMic* me = self;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * (int64_t)NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [me late:turn]; });  // the last words did not come
}
- (void)late:(int)turn { if (turn == _turn) [self end:@"stopped"]; }
- (void)drop { _say = nil; [self end:@"hidden"]; }
- (void)captureOutput:(AVCaptureOutput*)o didOutputSampleBuffer:(CMSampleBufferRef)b fromConnection:(AVCaptureConnection*)c {
  @synchronized(self) { [_ask appendAudioSampleBuffer:b]; }
}
@end

@class FNLab;
@interface FNLabWindow : NSWindow
@end
@interface FNLab : NSObject <NSWindowDelegate, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate>
@property(nonatomic, strong) FNLabWindow* window;
@property(nonatomic, strong) WKWebView* web;
@property(nonatomic, strong) NSButton* output;
@property(nonatomic, strong) NSTimer* timer;
@property(nonatomic, strong) FNLabMic* mic;
@property(nonatomic) LabWindow lab;
@end

@implementation FNLabWindow
// Its keys are the page's: none of them may reach the menu bar's commands, which work on the song behind.
- (BOOL)performKeyEquivalent:(NSEvent*)e {
  if (!(e.modifierFlags & NSEventModifierFlagCommand)) return [super performKeyEquivalent:e];
  NSString* k = e.charactersIgnoringModifiers.lowercaseString;
  if ([k isEqual:@"q"] || [k isEqual:@"h"]) return NO;
  if ([k isEqual:@"w"]) { [self performClose:nil]; return YES; }
  const bool shift = e.modifierFlags & NSEventModifierFlagShift;
  SEL s = [k isEqual:@"c"] ? @selector(copy:) : [k isEqual:@"v"] ? @selector(paste:) : [k isEqual:@"x"] ? @selector(cut:) : [k isEqual:@"a"] ? @selector(selectAll:)
        : [k isEqual:@"z"] ? (shift ? NSSelectorFromString(@"redo:") : NSSelectorFromString(@"undo:")) : nil;
  if (![super performKeyEquivalent:e] && s) [NSApp sendAction:s to:nil from:self];
  return YES;
}
@end

static std::map<std::string, FNLab*>& labsOpen() { static auto* m = new std::map<std::string, FNLab*>; return *m; }  // never taken down at the end of the app

@implementation FNLab
- (void)open {
  WKWebViewConfiguration* c = [WKWebViewConfiguration new];
  FNLabFiles* files = [FNLabFiles new];
  files.desk = _lab.desk;
  [c setURLSchemeHandler:files forURLScheme:kScheme];
  [c.userContentController addScriptMessageHandler:self name:@"lab"];
  [c.userContentController addUserScript:[[WKUserScript alloc] initWithSource:ns(_lab.before) injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
  c.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone;
  const NSRect room = NSScreen.mainScreen.visibleFrame;
  const NSRect r = NSMakeRect(0, 0, MIN(1240, room.size.width - 40), MIN(1010, room.size.height - 40));
  _window = [[FNLabWindow alloc] initWithContentRect:r styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                             backing:NSBackingStoreBuffered defer:NO];
  _window.releasedWhenClosed = NO;
  _window.title = ns(_lab.title);
  _window.delegate = self;
  _window.tabbingMode = NSWindowTabbingModeDisallowed;
  _window.collectionBehavior = NSWindowCollectionBehaviorFullScreenAuxiliary | NSWindowCollectionBehaviorMoveToActiveSpace;  // over Fortuan in full screen too
  _web = [[WKWebView alloc] initWithFrame:r configuration:c];
  _web.navigationDelegate = self;
  _web.UIDelegate = self;
  _window.contentView = _web;
  if (_lab.output) {
    _output = [NSButton buttonWithTitle:@"" target:self action:@selector(outputs:)];
    _output.bezelStyle = NSBezelStyleInline;
    _output.toolTip = @"Sound output";
    NSTitlebarAccessoryViewController* a = [NSTitlebarAccessoryViewController new];
    NSView* box = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 420, 24)];
    [box addSubview:_output];
    a.view = box;
    a.layoutAttribute = NSLayoutAttributeRight;
    [_window addTitlebarAccessoryViewController:a];
    __weak FNLab* me = self;
    _lab.watch((__bridge const void*)self, [me] { [me sayOutput]; });
    [self sayOutput];
  }
  [self sayStep];
  [_window center];
  [_window setFrameAutosaveName:[@"FortuanLab-" stringByAppendingString:ns(_lab.id)]];
  [_window makeKeyAndOrderFront:nil];
  [_window makeFirstResponder:_web];
  [_web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:[NSString stringWithFormat:@"%@://%@/index.html", kScheme, ns(_lab.id)]]]];
  __weak FNLab* me = self;
  _timer = [NSTimer timerWithTimeInterval:1.0 / 30 repeats:YES block:^(NSTimer*) { [me tick]; }];  // the page's clock and its picks: only while the window is open
  _timer.tolerance = 0.005;
  [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
}
- (void)tick {
  for (const std::string& js : _lab.desk->tick()) [_web evaluateJavaScript:ns(js) completionHandler:nil];
  static int n = 0;
  if (++n % 150 == 0) [self sayStep];
}
- (void)sayStep {
  if (@available(macOS 11.0, *)) _window.subtitle = ns(fn::labs::stepLine(_lab.desk->folder().linkAge()));
}
- (void)sayOutput {
  NSString* t = ns(_lab.output());
  _output.title = t.length ? t : @"Sound output";
  [_output sizeToFit];
  const CGFloat w = MIN(_output.frame.size.width, 412);
  _output.frame = NSMakeRect(420 - w - 8, 2, w, 20);
}
- (void)fill:(NSMenu*)m with:(const std::vector<fn::ui::MenuItem>&)items {
  m.autoenablesItems = NO;
  for (const fn::ui::MenuItem& it : items) {
    if (it.label == "-") { [m addItem:NSMenuItem.separatorItem]; continue; }
    NSMenuItem* i = [[NSMenuItem alloc] initWithTitle:ns(it.label) action:@selector(chosen:) keyEquivalent:@""];
    i.target = self;
    i.enabled = !it.head && !it.disabled && (it.run || !it.kids.empty());
    i.state = it.checked ? NSControlStateValueOn : NSControlStateValueOff;
    [m addItem:i];
    if (!it.sub.empty()) {
      NSMenuItem* s = [[NSMenuItem alloc] initWithTitle:ns(it.sub) action:nil keyEquivalent:@""];
      s.enabled = NO; s.indentationLevel = 1;
      [m addItem:s];
    }
    if (!it.kids.empty()) { i.submenu = [NSMenu new]; [self fill:i.submenu with:it.kids]; }
    else if (it.run) i.representedObject = [^{ it.run(); } copy];
  }
}
- (void)outputs:(id)sender {
  NSMenu* m = [NSMenu new];
  [self fill:m with:_lab.outputs()];
  [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, -4) inView:_output];
}
- (void)chosen:(NSMenuItem*)i { if (i.representedObject) ((void (^)(void))i.representedObject)(); }
- (void)userContentController:(WKUserContentController*)c didReceiveScriptMessage:(WKScriptMessage*)m {
  if (![m.body isKindOfClass:NSString.class]) return;
  NSString* s = m.body;
  if ([s hasPrefix:@"{\"mic\""]) { [self talk:[NSJSONSerialization JSONObjectWithData:[s dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil]]; return; }
  _lab.desk->message(s.UTF8String);
}
- (void)talk:(NSDictionary*)m {
  if ([m[@"mic"] isEqual:@"stop"]) { [_mic stop]; return; }
  if (!_mic) {
    _mic = [FNLabMic new];
    __weak FNLab* me = self;
    _mic.say = ^(NSDictionary* o) {
      NSData* d = [NSJSONSerialization dataWithJSONObject:o options:0 error:nil];
      if (d) [me.web evaluateJavaScript:[NSString stringWithFormat:@"window.__lab&&__lab.mic(%@)", [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding]] completionHandler:nil];
    };
  }
  NSString* lang = m[@"lang"];
  [_mic start:[lang isKindOfClass:NSString.class] ? lang : @""];
}
// the page stays the page; a link out of it opens in the browser
- (void)webView:(WKWebView*)v decidePolicyForNavigationAction:(WKNavigationAction*)a decisionHandler:(void (^)(WKNavigationActionPolicy))done {
  NSURL* u = a.request.URL;
  if ([u.scheme isEqual:kScheme] || [u.scheme isEqual:@"about"] || [u.scheme isEqual:@"blob"]) { done(WKNavigationActionPolicyAllow); return; }
  if (a.navigationType == WKNavigationTypeLinkActivated && [u.scheme isEqual:@"https"]) [NSWorkspace.sharedWorkspace openURL:u];
  done(WKNavigationActionPolicyCancel);
}
- (WKWebView*)webView:(WKWebView*)v createWebViewWithConfiguration:(WKWebViewConfiguration*)c forNavigationAction:(WKNavigationAction*)a windowFeatures:(WKWindowFeatures*)f {
  if ([a.request.URL.scheme isEqual:@"https"]) [NSWorkspace.sharedWorkspace openURL:a.request.URL];
  return nil;
}
- (void)webView:(WKWebView*)v runJavaScriptConfirmPanelWithMessage:(NSString*)t initiatedByFrame:(WKFrameInfo*)f completionHandler:(void (^)(BOOL))done {
  NSAlert* a = [NSAlert new];
  a.messageText = t;
  [a addButtonWithTitle:@"OK"];
  [a addButtonWithTitle:@"Cancel"];
  [a beginSheetModalForWindow:_window completionHandler:^(NSModalResponse r) { done(r == NSAlertFirstButtonReturn); }];
}
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)v { [_mic drop]; _mic = nil; [v reload]; }  // the page died: it comes back where its saved round stands
- (void)windowDidBecomeKey:(NSNotification*)n { _lab.desk->front(); }
- (void)windowWillClose:(NSNotification*)n {
  [_timer invalidate];
  [_mic drop];
  if (_lab.watch) _lab.watch((__bridge const void*)self, nullptr);
  [_web.configuration.userContentController removeScriptMessageHandlerForName:@"lab"];
  [_web stopLoading];
  FNLab* me = self;  // not while the window is still closing
  dispatch_async(dispatch_get_main_queue(), ^{ labsOpen().erase(me.lab.id); me.web = nil; me.window = nil; me.lab = {}; });
}
@end

namespace fn::mac {

// Fortuan Link, when it is installed and does not run: started behind Fortuan, so the picks go to the web without a thought
static bool checking = false;  // --lab-check: only the window
static void startLink() {
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wdeprecated-declarations"
  NSString* p = [NSWorkspace.sharedWorkspace fullPathForApplication:@"Fortuan Link"];  // the only way by name; its bundle id is Claude's to choose
  #pragma clang diagnostic pop
  if (!p) return;
  NSWorkspaceOpenConfiguration* c = [NSWorkspaceOpenConfiguration configuration];
  c.activates = NO;
  c.addsToRecentItems = NO;
  [NSWorkspace.sharedWorkspace openApplicationAtURL:[NSURL fileURLWithPath:p] configuration:c completionHandler:nil];
}

bool openLab(const LabWindow& w) {
  auto& all = labsOpen();
  if (auto it = all.find(w.id); it != all.end() && it->second.window) {
    if (it->second.window.miniaturized) [it->second.window deminiaturize:nil];
    [it->second.window makeKeyAndOrderFront:nil];
    return true;
  }
  if (const double age = w.desk->folder().linkAge(); !checking && (age < 0 || age > 90)) startLink();
  FNLab* l = [FNLab new];
  l.lab = w;
  all[w.id] = l;
  [l open];
  return true;
}

int labCheck(const std::string& dir, const std::string& labId, const std::string& out, const std::string& script) {
  [NSApplication sharedApplication];
  NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
  [NSFileManager.defaultManager createDirectoryAtPath:ns(out) withIntermediateDirectories:YES attributes:nil error:nil];
  struct Heard { std::mutex mx; labs::Render pull; double asked = 0; float peak = 0; long long loud = 0; };
  auto h = std::make_shared<Heard>();
  labs::LabOutput o;
  o.take = [h](double rate, labs::Render r, std::function<void(double)> done, std::function<void()>) {
    { std::lock_guard g(h->mx); h->pull = std::move(r); h->asked = rate; }
    done(rate);
  };
  o.give = [h] { std::lock_guard g(h->mx); h->pull = nullptr; };
  std::thread([h] {  // the sound card
    std::vector<float> L(512), R(512);
    for (;;) {
      double rate = 48000;
      {
        std::lock_guard g(h->mx);
        if (h->pull) {
          h->pull(L.data(), R.data(), 512);
          for (float x : L) { h->peak = std::max(h->peak, std::abs(x)); h->loud += std::abs(x) > 1e-4f; }
          rate = h->asked;
        }
      }
      std::this_thread::sleep_for(std::chrono::duration<double>(512 / rate));
    }
  }).detach();
  checking = true;
  LabWindow w;
  w.id = labId; w.title = "Lab"; w.before = LabDesk::before(48000, true);
  w.desk = std::make_shared<LabDesk>(dir, labId, true, std::move(o));
  w.output = [] { return std::string("48 kHz, 24 bit, straight to the DAC"); };
  w.outputs = [] { return std::vector<ui::MenuItem>(); };
  w.watch = [](const void*, std::function<void()>) {};
  openLab(w);
  [NSApp activateIgnoringOtherApps:YES];
  auto after = [](double s, void (^b)(void)) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * NSEC_PER_SEC)), dispatch_get_main_queue(), b); };
  after(4, ^{ if (!script.empty()) [labsOpen()[labId].web evaluateJavaScript:ns(script) completionHandler:^(id, NSError* e) { if (e) std::printf("script: %s\n", e.description.UTF8String); }]; });
  after(12, ^{
    [labsOpen()[labId].web takeSnapshotWithConfiguration:nil completionHandler:^(NSImage* i, NSError*) {
      if (NSData* t = i.TIFFRepresentation) [[[NSBitmapImageRep imageRepWithData:t] representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:ns(out + "/lab.png") atomically:YES];
      std::lock_guard g(h->mx);
      std::ofstream(out + "/lab.json") << "{\"rate\":" << h->asked << ",\"peak\":" << h->peak << ",\"loud\":" << h->loud << "}\n";
      std::printf("lab: rate %.0f, peak %.3f, %lld samples heard\n", h->asked, h->peak, h->loud);
      std::fflush(stdout);
      _exit(0);
    }];
  });
  [NSApp run];
  return 0;
}

}  // namespace fn::mac
