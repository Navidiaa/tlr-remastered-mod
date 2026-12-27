// Runs on the guest game thread with the menu manager's FCanvas.
#include "tlr_class_route_game.h"

typedef struct {
    const uint16_t *text;
    uint32_t bytes, capacity;
} GameText;

int class_route_draw(TlrNativeFrame *frame, void *canvas) {
    uintptr_t base = frame->main_base;
    void *manager = *(void **)(base + 0x6b69778);
    if (!manager || !canvas) return 0;

    // Main-menu extension commands have no localized help handle. Replace the
    // existing Save description through the game's own text manager, otherwise
    // its later help pass paints the old caption on top of an overlay caption.
    // The independent scale-menu frame owns these backups (not Unit Info).
    if ((frame->show == 4 || frame->show == 6) && (frame->help_text[0] || frame->help_count)) {
        typedef void (*HelpSet)(void *, int, const GameText *);
        HelpSet set_help = (HelpSet)(base + 0x26628a0);
        unsigned char *entries = *(unsigned char **)((unsigned char *)manager + 8);
        int count = *(int *)((unsigned char *)manager + 16);
        unsigned length = 0;
        while (length < 63 && frame->help_text[length]) length++;
        if (entries && count > 0 && count < 65536) for (int i = 0; i < count; i++) {
            unsigned char *entry = entries + 400 * i;
            const GameText *old = (const GameText *)entry;
            int handle = *(int *)(entry + 0x10);
            if (handle < 0 || !old->text || old->bytes < 8 || old->bytes > 512) continue;
            const uint16_t *t = old->text;
            unsigned padding = 0;
            while (padding + 4 < old->bytes / 2 && t[padding] == 0x20) padding++;
            t += padding;
            int custom = (t[0] == 0x67e5 && t[1] == 0x770b &&
                ((t[2] == 0x5168 && t[3] == 0x90e8) || (t[2] == 0x548c && t[3] == 0x53d6))) ||
                (t[0] == 0x8c03 && t[1] == 0x6574 && t[2] == 0x654c && t[3] == 0x65b9);
            unsigned saved = 0;
            while (saved < frame->help_count && frame->help_saved[saved].handle != handle) saved++;
            if (!length) {
                if (custom && saved < frame->help_count) {
                    const TlrNativeHelp *backup = &frame->help_saved[saved];
                    GameText restore = {backup->text, backup->bytes, backup->bytes};
                    set_help(manager, handle, &restore);
                }
                continue;
            }
            int save_help = t[0] == 0x4fdd && t[1] == 0x5b58 && t[2] == 0x8fdb && t[3] == 0x5ea6;
            if (!save_help && !custom) continue;
            if (saved == frame->help_count && saved < 8 && save_help) {
                TlrNativeHelp *backup = &frame->help_saved[frame->help_count++];
                backup->handle = handle; backup->bytes = old->bytes;
                for (unsigned j = 0; j < old->bytes / 2; j++) backup->text[j] = old->text[j];
            }
            GameText caption = {frame->help_text, 2 * length, 2 * length};
            set_help(manager, handle, &caption);
        }
        if (!length) frame->help_count = 0;
    }

    // Extend the existing biography TextRecord. Its native layout, font and
    // clipping still belong to the game; no persistent custom handles exist.
    if (frame->biography_bytes && frame->awakening_bytes) {
        typedef void (*BiographySet)(void *, int, const GameText *);
        BiographySet set = (BiographySet)(base + 0x26628a0);
        unsigned char *entries = *(unsigned char **)((unsigned char *)manager + 8);
        int count = *(int *)((unsigned char *)manager + 16);
        GameText replacement = {frame->awakening_text, frame->awakening_bytes, frame->awakening_bytes};
        if (entries && count > 0 && count < 65536) for (int i = 0; i < count; i++) {
            unsigned char *entry = entries + 400 * i;
            const GameText *old = (const GameText *)entry;
            int handle = *(int *)(entry + 0x10);
            if (handle < 0 || !old->text || old->bytes != frame->biography_bytes) continue;
            unsigned j = 0;
            while (j < old->bytes / 2 && old->text[j] == frame->biography[j]) j++;
            if (j == old->bytes / 2) set(manager, handle, &replacement);
        }
    }

    if (frame->show == 5) {
        // Replace the stale native help label before the original menus draw.
        // Its text manager uses GameText as the first field of each 400-byte
        // record, followed by the handle at +0x10 (main+0x26628a0).
        typedef void (*HelpSet)(void *, int, const GameText *);
        HelpSet set_help = (HelpSet)(base + 0x26628a0);
        unsigned char *entries = *(unsigned char **)((unsigned char *)manager + 8);
        int count = *(int *)((unsigned char *)manager + 16);
        GameText caption = {frame->help_text, 66, 66};
        if (entries && count > 0 && count < 65536) for (int i = 0; i < count; i++) {
            unsigned char *entry = entries + 400 * i;
            const GameText *old = (const GameText *)entry;
            int handle = *(int *)(entry + 0x10);
            if (handle < 0 || !old->text || old->bytes < 8 || old->bytes > 512) continue;
            const uint16_t *text = old->text;
            unsigned padding = 0;
            while (padding + 4 < old->bytes / 2 && text[padding] == 0x20) padding++;
            text += padding;
            if (text[0] == 0x67e5 && text[1] == 0x770b &&
                ((text[2] == 0x7269 && text[3] == 0x54c1) ||
                 (text[2] == 0x5b66 && text[3] == 0x4f1a))) {
                unsigned saved = 0;
                while (saved < frame->help_count && frame->help_saved[saved].handle != handle) saved++;
                if (saved == frame->help_count && saved < 8) {
                    TlrNativeHelp *backup = &frame->help_saved[frame->help_count++];
                    backup->handle = handle;
                    backup->bytes = old->bytes;
                    for (unsigned j = 0; j < old->bytes / 2; j++)
                        ((volatile uint16_t *)backup->text)[j] = old->text[j];
                }
                if (saved >= 8) continue;
                set_help(manager, handle, &caption);
            }
        }
        return 0;
    }

    if (!frame->show) {
        typedef void (*HelpRestore)(void *, int, const GameText *);
        HelpRestore restore = (HelpRestore)(base + 0x26628a0);
        for (uint32_t i = 0; i < frame->help_count && i < 8; i++) {
            const TlrNativeHelp *saved = &frame->help_saved[i];
            GameText text = {saved->text, saved->bytes, saved->bytes};
            restore(manager, saved->handle, &text);
        }
        frame->help_count = 0;
        frame->allocated = 0;
        frame->drawn_revision = 0;
        return 0;
    }

    typedef void *(*GetFont)(void *, int);
    void *font = ((GetFont)(base + 0x2655690))((void *)0, 0);
    if (!font) return 0;

    if (frame->rect_count || (frame->show == 6 && frame->map_rect_count)) {
        typedef void (*TileCreate)(void *, const float *, void *, const float *, const float *);
        typedef void (*CanvasDraw)(void *, const void *);
        TileCreate create_tile = (TileCreate)(base + 0x253bfa0);
        CanvasDraw draw_tile = (CanvasDraw)(base + 0x2536110);
        void *texture = **(void ***)(base + 0x6b66b28);
        uint32_t regular_count = frame->rect_count < TLR_NATIVE_RECTS ? frame->rect_count : TLR_NATIVE_RECTS;
        uint32_t map_count = frame->show == 6 && frame->map_rects && frame->map_rect_count < 4096 ? frame->map_rect_count : 0;
        const TlrNativeRect *map_rects = (const TlrNativeRect *)frame->map_rects;
        if (texture) for (uint32_t i = 0; i < regular_count + map_count; i++) {
            const TlrNativeRect *rect = i < regular_count ? &frame->rects[i] : &map_rects[i-regular_count];
            const float xy[2] = {rect->x, rect->y};
            const float size[2] = {rect->width, rect->height};
            _Alignas(16) unsigned char tile[0x80];
            create_tile(tile, xy, texture, size, rect->color);
            *(uint32_t *)(tile + 0x14) = 2;
            draw_tile(canvas, tile);
        }
    }

    // The native immediate painter builds a stack TextRecord, supplies its
    // default animation key, draws through 0x2663920 and destroys the record
    // before returning. Do not allocate handles from the native window pool:
    // its recyclable slot IDs are also retained by save/menu window lists.
    typedef void (*Immediate)(void *, void *, const float *, const GameText *, void *, int, int,
                               float, float, float, float, float, float, float, float, float, float);
    Immediate draw_text = (Immediate)(base + 0x2663af0);
    for (uint32_t i = 0; i < frame->count && i < TLR_NATIVE_LINES; i++) {
        const TlrNativeLine *line = &frame->lines[i];
        const float xy[2] = {line->x, line->y};
        GameText text = {line->text, line->bytes, line->bytes};
        draw_text(manager, canvas, xy, &text, font, 0, 0,
                  line->color[0], line->color[1], line->color[2], line->color[3],
                  line->scale, line->scale, -2, 0, 0, 0);
    }
    return 1;
}
