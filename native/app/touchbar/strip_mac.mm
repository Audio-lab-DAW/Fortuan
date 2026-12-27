// Fortuan Native: the way to the Touch Bar on macOS (touchbar/strip.h), through Apple's NSTouchBar: one item that is a view over the
// whole width Fortuan gets. macOS keeps its own Esc at the left and its own volume and brightness at the right, and shows what the
// person chose in System Settings while Fn is held; so this strip is plain(). A Mac without a Touch Bar never asks for the view:
// size() stays empty and nothing is drawn. Everything here runs on the main thread, which is Fortuan's UI thread.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <deque>

#include "include/core/SkImageInfo.h"
#include "touchbar/strip.h"

namespace fn::tbar { namespace { struct Glass; } }

@interface FortuanTouchView : NSView
@property(nonatomic) fn::tbar::Glass* glass;
@end
@interface FortuanTouchBar : NSObject <NSTouchBarDelegate>
@property(nonatomic, strong) FortuanTouchView* view;
@end

namespace fn::tbar {
namespace {
constexpr CGFloat kHighPt = 30;
NSString* const kItem = @"com.fortuan.421.touchbar.pages";

struct Glass {  // what the view tells the strip
  std::function<void()> tell;
  std::deque<Input> said;
  NSMutableArray* ids = [NSMutableArray array];  // the fingers on the glass, each keeps its place in the list
  SkISize size = SkISize::MakeEmpty();
  int count = 0;
  void call() { if (tell) tell(); }
};
}  // namespace
}  // namespace fn::tbar

@implementation FortuanTouchView
- (instancetype)init {
  if ((self = [super initWithFrame:NSMakeRect(0, 0, 685, fn::tbar::kHighPt)])) {
    self.wantsLayer = YES;
    self.layer.contentsGravity = kCAGravityResize;
    self.layer.backgroundColor = NSColor.blackColor.CGColor;
    self.allowedTouchTypes = NSTouchTypeMaskDirect;
    [self setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [self setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
  }
  return self;
}
- (NSSize)intrinsicContentSize { return NSMakeSize(3000, fn::tbar::kHighPt); }  // as wide as macOS lets it be
- (BOOL)acceptsFirstTouch:(NSEvent*)e { return YES; }
- (void)measure {
  fn::tbar::Glass* g = self.glass;
  if (!g) return;
  const CGFloat s = self.window ? self.window.backingScaleFactor : 0;
  const SkISize now = SkISize::Make((int)std::lround(self.bounds.size.width * s), (int)std::lround(self.bounds.size.height * s));
  if (now == g->size) return;
  g->size = now.isEmpty() ? SkISize::MakeEmpty() : now;
  ++g->count;
  g->call();
}
- (void)viewDidMoveToWindow { [super viewDidMoveToWindow]; [self measure]; }
- (void)viewDidChangeBackingProperties { [super viewDidChangeBackingProperties]; [self measure]; }
- (void)setFrameSize:(NSSize)size { [super setFrameSize:size]; [self measure]; }
- (void)fingers:(NSEvent*)e {
  fn::tbar::Glass* g = self.glass;
  if (!g) return;
  const CGFloat s = self.window ? self.window.backingScaleFactor : 2;
  fn::tbar::Input in;
  NSSet<NSTouch*>* now = [e touchesMatchingPhase:NSTouchPhaseTouching inView:self];
  for (NSUInteger i = 0; i < g->ids.count; ++i) {
    BOOL there = NO;
    for (NSTouch* t in now) there |= [t.identity isEqual:g->ids[i]];
    if (!there) g->ids[i] = NSNull.null;
  }
  for (NSTouch* t in now) {
    NSUInteger at = [g->ids indexOfObject:t.identity];
    if (at == NSNotFound) {
      at = [g->ids indexOfObject:NSNull.null];
      if (at == NSNotFound) { at = g->ids.count; [g->ids addObject:t.identity]; }
      else g->ids[at] = t.identity;
    }
    const NSPoint p = [t locationInView:self];
    in.down.push_back({(int)at + 1, (float)(p.x * s), (float)((self.bounds.size.height - p.y) * s)});
  }
  g->said.push_back(std::move(in));
  g->call();
}
- (void)touchesBeganWithEvent:(NSEvent*)e { [self fingers:e]; }
- (void)touchesMovedWithEvent:(NSEvent*)e { [self fingers:e]; }
- (void)touchesEndedWithEvent:(NSEvent*)e { [self fingers:e]; }
- (void)touchesCancelledWithEvent:(NSEvent*)e { [self fingers:e]; }
@end

@implementation FortuanTouchBar
- (NSTouchBarItem*)touchBar:(NSTouchBar*)bar makeItemForIdentifier:(NSTouchBarItemIdentifier)name {
  if (![name isEqualToString:fn::tbar::kItem]) return nil;
  NSCustomTouchBarItem* item = [[NSCustomTouchBarItem alloc] initWithIdentifier:name];
  item.view = self.view;
  return item;
}
@end

namespace fn::tbar {
namespace {
class MacStrip : public Strip {
 public:
  ~MacStrip() override {
    fBar.view.glass = nullptr;
    if (NSApp.touchBar == fShown) NSApp.touchBar = nil;
  }
  void start() override {
    fGlass.tell = tell;
    fBar = [[FortuanTouchBar alloc] init];
    fBar.view = [[FortuanTouchView alloc] init];
    fBar.view.glass = &fGlass;
    fShown = [[NSTouchBar alloc] init];
    fShown.delegate = fBar;
    fShown.defaultItemIdentifiers = @[ kItem ];
    NSApp.touchBar = fShown;  // for every window of Fortuan
  }
  SkISize size() const override { return fGlass.size; }
  int connection() const override { return fGlass.count; }
  bool plain() const override { return true; }
  void show(const SkPixmap& p, const SkIRect&) override {
    NSData* d = [NSData dataWithBytes:p.addr() length:p.computeByteSize()];
    CGDataProviderRef from = CGDataProviderCreateWithCFData((__bridge CFDataRef)d);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    const CGBitmapInfo how = (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | (p.colorType() == kBGRA_8888_SkColorType ? kCGBitmapByteOrder32Little : kCGBitmapByteOrder32Big);
    const CGBitmapInfo rgba = (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big;
    CGImageRef pic = CGImageCreate((size_t)p.width(), (size_t)p.height(), 8, 32, p.rowBytes(), space, p.colorType() == kBGRA_8888_SkColorType ? how : rgba, from, nullptr, false, kCGRenderingIntentDefault);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    fBar.view.layer.contents = (__bridge id)pic;
    [CATransaction commit];
    CGImageRelease(pic);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(from);
  }
  bool take(Input& in) override {
    if (fGlass.said.empty()) return false;
    in = std::move(fGlass.said.front());
    fGlass.said.pop_front();
    return true;
  }
  void key(int) override {}  // macOS has its own Esc and F keys

 private:
  Glass fGlass;
  FortuanTouchBar* fBar = nil;
  NSTouchBar* fShown = nil;
};
}  // namespace

std::unique_ptr<Strip> makeStrip() { return std::make_unique<MacStrip>(); }

}  // namespace fn::tbar
