// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// Fortuan Native on the Mac: the keyboard for the keyboard piano on a queue of its own, from Apple's Game Controller framework
// (keyboard/quick_keys.h). It only tells a program the keys while that program is in front, so it needs no permission; reading the keyboard any
// other way asks for Input Monitoring. Where the system says nothing here, the window's own keys play as ever.
#import <Foundation/Foundation.h>
#import <GameController/GameController.h>

#include "keyboard/quick_keys.h"
#include "platform/quick_keys.h"

static void listen(GCKeyboard* k) {
  static dispatch_queue_t q = dispatch_queue_create("fortuan.keys", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));
  k.handlerQueue = q;
  k.keyboardInput.keyChangedHandler = ^(GCKeyboardInput*, GCControllerButtonInput*, GCKeyCode code, BOOL down) {
    const int u = (int)code;
    if (u >= 0xE0 && u <= 0xE7) fn::ui::quickKeys().mod(u - 0xE0, down);  // Ctrl, Shift, Alt, Cmd
    else fn::ui::quickKeys().key(fn::ui::QuickKeys::placeOfHid(u), down);
  };
}

void fn::platform::readQuickKeys() {
  if (GCKeyboard* k = GCKeyboard.coalescedKeyboard) listen(k);
  [NSNotificationCenter.defaultCenter addObserverForName:GCKeyboardDidConnectNotification object:nil queue:nil usingBlock:^(NSNotification*) {
    if (GCKeyboard* k = GCKeyboard.coalescedKeyboard) listen(k);
  }];
}
