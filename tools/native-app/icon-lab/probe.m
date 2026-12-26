// probe <path>: which icon do Icon Services give a fresh program? gold = the new one's line
#import <AppKit/AppKit.h>
int main(int c, char** v) { @autoreleasepool {
  [NSApplication sharedApplication];
  NSImage* i = [NSWorkspace.sharedWorkspace iconForFile:@(v[1])];
  NSBitmapImageRep* r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:128 pixelsHigh:128 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
  NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:r];
  [i drawInRect:NSMakeRect(0,0,128,128)]; [NSGraphicsContext.currentContext flushGraphics];
  int gold = 0; unsigned char* d = r.bitmapData;
  for (int y = 0; y < 128; ++y) for (int x = 90; x < 128; ++x) { unsigned char* p = d + y * r.bytesPerRow + x * 4; if (p[0] > 180 && p[1] > 120 && p[2] < 130 && p[3] > 200) ++gold; }
  printf("%s (gold %d)", gold > 25 ? "NEW" : "old", gold); return 0; } }
