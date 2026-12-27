// A physical controller's face buttons as Switch buttons, shared by the Mac front end (front_mac.m) and the iOS gamepad (DmGamepad.m). GameController names most pads' face
// buttons by position, as on an Xbox pad (buttonA bottom, buttonB right, buttonX left, buttonY top), but a Nintendo pad's by their printed labels (buttonA is the right
// button, marked A): a Switch Pro Controller (or a pad that presents itself as one) and Joy-Con (productCategory "Nintendo Switch Joy-Con (L)", "(R)", "(L/R)").
// Nintendo pads map by label and most other pads map by Switch position.
// DualSense uses bottom cross = A, right circle = B, left square = X, top triangle = Y.
#pragma once
#import <GameController/GameController.h>
#include <stdint.h>
#include "dm_input.h"

static inline BOOL dm_pad_face_uses_gc_order(GCExtendedGamepad *g) {
    NSString *category = g.controller.productCategory;
    return [g isKindOfClass:GCDualSenseGamepad.class] || [category hasPrefix:@"DualSense"] ||
        [category isEqualToString:@"Switch Pro Controller"] || [category containsString:@"Joy-Con"];
}
// DM_BTN_A / B / X / Y of the pad's pressed face buttons
static inline uint64_t dm_pad_face(GCExtendedGamepad *g) {
    GCControllerButtonInput *a = g.buttonA, *b = g.buttonB, *x = g.buttonX, *y = g.buttonY;
    if (!dm_pad_face_uses_gc_order(g)) { GCControllerButtonInput *t = a; a = b; b = t; t = x; x = y; y = t; }   // Switch position
    return (a.isPressed ? DM_BTN_A : 0) | (b.isPressed ? DM_BTN_B : 0) | (x.isPressed ? DM_BTN_X : 0) | (y.isPressed ? DM_BTN_Y : 0);
}
