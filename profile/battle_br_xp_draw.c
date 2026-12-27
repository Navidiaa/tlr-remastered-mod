#include "tlr_class_route_game.h"

typedef struct {
    const uint16_t *text;
    uint32_t bytes, capacity;
} GameText;

void battle_br_xp_draw(uintptr_t base, void *canvas, float x, float y, float alpha) {
    void *manager = *(void **)(base + 0x6b69778);
    if (!canvas || !manager || !(alpha > 0.0f)) return;

    // t_battle_rank_calc stores this victory's award before the permanent
    // counter consumes any full ranks. The native getter returns it directly.
    int award = ((int (*)(void))(base + 0x26ef190))();
    if (award < 0) return;

    uint16_t label[17];
    unsigned digits = 1;
    for (unsigned remaining = (unsigned)award; remaining >= 10; remaining /= 10) ++digits;
    label[0] = '+';
    for (unsigned i = digits, value = (unsigned)award; i; --i, value /= 10)
        label[i] = (uint16_t)('0' + value % 10);
    unsigned end = 1 + digits;
    label[end++] = ' ';
    label[end++] = 'E';
    label[end++] = 'X';
    label[end++] = 'P';
    label[end++] = 0xe001;
    label[end++] = 0xe00b;
    GameText text = {label, 2 * end, 2 * end};

    typedef void *(*GetFont)(void *, int);
    typedef void (*DrawText)(void *, void *, const float *, const GameText *, void *, int, int,
                             float, float, float, float, float, float, float, float, float, float);
    void *font = ((GetFont)(base + 0x2655690))(0, 0);
    if (!font) return;

    const float xy[2] = {x + 96.0f, y + 8.0f};
    const float scale = tlr_custom_text_scale(.875f);
    ((DrawText)(base + 0x2663af0))(manager, canvas, xy, &text, font, 0, 0,
                                   1, 1, 1, alpha, scale, scale, -2, 0, 0, 0);
}
