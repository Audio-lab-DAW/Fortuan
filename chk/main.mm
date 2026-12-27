#import <AppKit/AppKit.h>
#include <cstdio>
#include <vector>
#include "touchbar/strip.h"
int main() { @autoreleasepool {
  [NSApplication sharedApplication];
  int told = 0, bad = 0;
  auto ok = [&](bool b, const char* w) { std::printf("%s %s\n", b ? "ok" : "FAIL", w); bad += !b; };
  auto s = fn::tbar::makeStrip();
  s->tell = [&] { ++told; };
  s->start();
  ok(s->size().isEmpty(), "not there before macOS asks");
  NSTouchBar* bar = NSApp.touchBar;
  ok(bar != nil, "the app has a bar");
  NSCustomTouchBarItem* it = (NSCustomTouchBarItem*)[bar.delegate touchBar:bar makeItemForIdentifier:bar.defaultItemIdentifiers.firstObject];
  ok(it.view != nil, "the item has a view");
  NSWindow* w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 685, 30) styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
  w.releasedWhenClosed = NO;
  it.view.frame = NSMakeRect(0, 0, 685, 30);
  [w.contentView addSubview:it.view];
  const float k = w.backingScaleFactor;
  ok(s->size() == SkISize::Make((int)(685 * k), (int)(30 * k)) && told && s->connection(), "its size is known");
  std::vector<uint32_t> px((size_t)(s->size().width() * s->size().height()), 0xffe5322d);
  s->show(SkPixmap(SkImageInfo::MakeN32Premul(s->size()), px.data(), (size_t)s->size().width() * 4), SkIRect::MakeSize(s->size()));
  CGImageRef pic = (__bridge CGImageRef)it.view.layer.contents;
  ok(pic && (int)CGImageGetWidth(pic) == s->size().width(), "it shows the picture");
  NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithCGImage:pic];
  NSColor* c = [[rep colorAtX:5 y:5] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
  std::printf("%.2f %.2f %.2f, N32 is %s\n", c.redComponent, c.greenComponent, c.blueComponent, kN32_SkColorType == kBGRA_8888_SkColorType ? "BGRA" : "RGBA");
  ok(kN32_SkColorType == kBGRA_8888_SkColorType ? c.redComponent > .8 : c.blueComponent > .8, "in the right colours");
  [it.view removeFromSuperview];
  ok(s->size().isEmpty(), "and it goes away");
  s.reset();
  ok(NSApp.touchBar == nil, "nothing stays behind");
  return bad;
} }
