// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
#import <Foundation/Foundation.h>
#import <GameController/GameController.h>

#include <map>
#include <utility>

#include "platform/mac/play_mac.h"

namespace fn::platform {
namespace {
// the keypad's buttons as it leaves the factory, in the order of ctl/playable.h (USB key numbers)
constexpr int kFrom[24] = {0x1E, 0x1F, 0x20, 0x21, 0x22, 0x2B, 0x14, 0x1A, 0x08, 0x15, 0x39, 0x04,
                           0x16, 0x07, 0x09, 0xE1, 0x1D, 0x1B, 0x06, 0x2C, 0x52, 0x51, 0x50, 0x4F};
// what they send instead: keys a Mac keyboard hardly has (F13, F16 to F20, the number pad), and the Mac's own numbers of them
constexpr int kTo[24] = {0x68, 0x6B, 0x6C, 0x6D, 0x6E, 0x6F, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
                         0x59, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E, 0x5F, 0x60, 0x61, 0x62, 0x63, 0x67};
constexpr unsigned short kCode[24] = {105, 106, 64, 79, 80, 90, 71, 75, 67, 78, 69, 76, 83, 84, 85, 86, 87, 88, 89, 91, 92, 82, 65, 81};

std::map<std::pair<int, int>, bool> gOwn;  // vendor, product -> wanted
bool gFront = true;

void send(int vendor, int product, bool own, bool wait) {
  NSMutableString* map = [NSMutableString stringWithString:@"{\"UserKeyMapping\":["];
  for (int i = 0; own && i < 24; ++i)
    [map appendFormat:@"%s{\"HIDKeyboardModifierMappingSrc\":0x7000000%02X,\"HIDKeyboardModifierMappingDst\":0x7000000%02X}", i ? "," : "", kFrom[i], kTo[i]];
  [map appendString:@"]}"];
  NSTask* t = [[NSTask alloc] init];
  t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/hidutil"];
  t.arguments = @[ @"property", @"--matching", [NSString stringWithFormat:@"{\"VendorID\":%d,\"ProductID\":%d}", vendor, product], @"--set", map ];
  t.standardOutput = NSFileHandle.fileHandleWithNullDevice;
  t.standardError = NSFileHandle.fileHandleWithNullDevice;
  if ([t launchAndReturnError:nil] && wait) [t waitUntilExit];
}

std::function<void(int, bool, float)> gPressed;
bool gWatching = false;

void listen(GCController* c) {
  GCExtendedGamepad* g = c.extendedGamepad;
  if (!g) return;
  GCControllerButtonInput* b[16] = {g.buttonA, g.buttonB, g.buttonX, g.buttonY, g.leftShoulder, g.rightShoulder, g.leftTrigger, g.rightTrigger,
                                    g.dpad.up, g.dpad.down, g.dpad.left, g.dpad.right, g.leftThumbstickButton, g.rightThumbstickButton, g.buttonMenu, g.buttonOptions};
  for (int i = 0; i < 16; ++i) {
    b[i].pressedChangedHandler = ^(GCControllerButtonInput*, float value, BOOL down) {
      if (gPressed) gPressed(i, down, value);
    };
  }
}
}  // namespace

bool canOwnKeypad(const MouseDevice& d) {
  if (d.vendor != 0x1532) return false;
  for (int p : {0x0113, 0x0207, 0x0201, 0x0208, 0x022b, 0x0244})  // Orbweaver, Tartarus
    if (d.product == p) return true;
  return false;
}

void ownKeypad(const MouseDevice& d, bool own) {
  const std::pair<int, int> id{d.vendor, d.product};
  if (!own && !gOwn.count(id)) send(d.vendor, d.product, false, false);  // left over from a run that ended badly
  gOwn[id] = own;
  send(d.vendor, d.product, own && gFront, false);
}

void keypadFront(bool front, bool quitting) {
  gFront = front;
  for (auto& [id, own] : gOwn)
    if (own) send(id.first, id.second, front, quitting);
}

int keypadButton(unsigned short keyCode) {
  bool any = false;
  for (auto& [id, own] : gOwn) any |= own;
  if (!any) return -1;
  for (int i = 0; i < 24; ++i)
    if (kCode[i] == keyCode) return i;
  return -1;
}

void watchPads(bool on, std::function<void(int, bool, float)> pressed) {
  gPressed = on ? std::move(pressed) : nullptr;
  if (!on || gWatching) return;
  gWatching = true;
  for (GCController* c in GCController.controllers) listen(c);
  [NSNotificationCenter.defaultCenter addObserverForName:GCControllerDidConnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* n) {
    listen((GCController*)n.object);
  }];
}
}  // namespace fn::platform
