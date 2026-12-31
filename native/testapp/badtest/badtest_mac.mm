// The window of the test effect that misbehaves (badtest.cpp): a plain orange view.
#import <Cocoa/Cocoa.h>
void* badView(int w, int h) {
    NSView* v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
    v.wantsLayer = YES;
    v.layer.backgroundColor = NSColor.orangeColor.CGColor;
    return (__bridge_retained void*)v;
}
void badViewIn(void* view, void* parent) { [(__bridge NSView*)parent addSubview:(__bridge NSView*)view]; }
void badViewEnd(void* view) { if (view) [(__bridge_transfer NSView*)view removeFromSuperview]; }
