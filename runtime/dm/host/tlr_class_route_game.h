#ifndef TLR_CLASS_ROUTE_GAME_H
#define TLR_CLASS_ROUTE_GAME_H
#include <stdint.h>

// Custom text uses the native 32-unit font at the 1920x1080 canvas size.
// Apply a two-unit reduction once; native game text keeps its own sizing.
static inline float tlr_custom_text_scale(float scale) {
    return scale > 2.0f / 32.0f ? scale - 2.0f / 32.0f : scale;
}

enum { TLR_NATIVE_LINES = 320, TLR_NATIVE_CHARS = 128, TLR_NATIVE_RECTS = 1024 };
typedef struct {
    float x, y, width, height, color[4];
} TlrNativeRect;
typedef struct {
    int32_t handle;
    uint32_t bytes;
    uint16_t text[256];
} TlrNativeHelp;
typedef struct {
    float x, y, scale, color[4];
    uint32_t bytes;
    uint16_t text[TLR_NATIVE_CHARS];
} TlrNativeLine;

typedef struct {
    uintptr_t main_base;
    uint32_t show, revision, count;
    uint32_t drawn_revision, allocated;
    int32_t handles[TLR_NATIVE_LINES];
    TlrNativeLine lines[TLR_NATIVE_LINES];
    uint32_t rect_count;
    TlrNativeRect rects[TLR_NATIVE_RECTS];
    uint16_t help_text[64];
    uint32_t biography_bytes, awakening_bytes;
    uint16_t biography[1024], awakening_text[1280];
    uint32_t help_count;
    TlrNativeHelp help_saved[8];
    // Optional item-source map tiles; used only by show == 6.
    uintptr_t map_rects;
    uint32_t map_rect_count;
} TlrNativeFrame;
#endif
