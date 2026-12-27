// The command list uses five fixed slots in the 16:9 game viewport. Inspect
// the presented HUD only on a tap and after each cursor move. Coordinates are
// expressed in a 720 x 405 reference frame, independent of the UIKit layout.
#pragma once
#include "TlrTouchPixels.h"
#include <stdlib.h>
#include <stdint.h>

static inline int tlr_command_tap_row(CGFloat x, CGFloat y) {
    x *= 720;
    y *= 405;
    if (x < 441 || x >= 720 || y < 175 || y >= 265) return -1;
    return (int)((y - 175) / 18);
}

static inline int tlr_command_gold(const uint8_t *pixels, int left, int right) {
    int hits = 0;
    for (int y = 167; y < 176; y++) {
        for (int x = left; x < right; x++) {
            const uint8_t *p = pixels + ((y - 166) * 720 + x) * 4;
            hits += p[0] > 110 && p[1] > 80 && p[0] > p[2] + 55 && p[1] > p[2] + 25;
        }
    }
    return hits;
}

// Require both gold column headings, the destination row's bright upper
// rule, and exactly one cyan cursor. Missing rows fail closed.
static inline int tlr_command_cursor_rgb(const uint8_t *rgb, int target) {
    if (!rgb || target < 0 || target >= 5) return -1;
    const uint8_t *pixels=rgb+166*720*4;
    int cursor = -1;
    if (tlr_command_gold(pixels, 464, 516) >= 40 && tlr_command_gold(pixels, 637, 656) >= 10) {
        for (int row = 0; row < 5; row++) {
            int stripe = 0, cyan = 0;
            for (int x = 555; x < 630; x += 3) {
                const uint8_t *p = pixels + ((180 + row * 18 - 166) * 720 + x) * 4;
                stripe += p[0] > p[720 * 4 * 3] + 15;
                p += 720 * 4 * 7;
                cyan += p[1] > p[0] + 42 && p[2] > p[0] + 38;
            }
            if (stripe < 18) {
                if (target >= row) cursor = -1;
                break;
            }
            if (cyan >= 20) {
                if (cursor >= 0) { cursor = -1; break; }
                cursor = row;
            }
        }
    }
    return cursor;
}

static inline int tlr_command_cursor(CGImageRef image, int target) {
    uint8_t *rgb=tlr_touch_pixels(image);
    int cursor=tlr_command_cursor_rgb(rgb,target);
    free(rgb);
    return cursor;
}
