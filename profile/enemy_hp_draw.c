#include "tlr_class_route_game.h"
// Called on the game's rendering thread by the HP-bar and target-name hooks.
#include "tlr_enemy_hp_game.h"
typedef struct { const uint16_t *text; uint32_t bytes, capacity; } GameText;
typedef void (*Immediate)(void *, void *, const float *, const GameText *, void *, int, int,
                          float, float, float, float, float, float, float, float, float, float);

static unsigned append_decimal(uint16_t *digits, unsigned value) {
    unsigned count = 0;
    do { digits[count++] = (uint16_t)('0' + value % 10); value /= 10; } while (value);
    for (unsigned i = 0; i < count / 2; i++) {
        uint16_t digit = digits[i];
        digits[i] = digits[count - i - 1];
        digits[count - i - 1] = digit;
    }
    return count;
}

static const unsigned char *battle_enemy_union(uintptr_t base, unsigned id) {
    if (id < 8 || id >= 16) return 0;
    // Follow the same table chain as the native AP initialization in 0x26d00e4.
    const unsigned char *const *slot = *(const unsigned char *const **)(base + 0x6b66db0);
    const unsigned char *root = slot ? *slot : 0;
    const unsigned char *link = root ? *(const unsigned char *const *)(root + 0x28) : 0;
    const unsigned char *tables = link ? *(const unsigned char *const *)(link + 0x28) : 0;
    if (!tables || *(const int32_t *)(tables + 0x3b08) != 700) return 0;
    const unsigned char *rows = *(const unsigned char *const *)(tables + 0x3b30);
    return rows ? rows + id * 700 : 0;
}

static unsigned format_enemy_ap(uint16_t *digits, const unsigned char *row) {
    if (!row || !row[0]) return 0;
    int current = *(const int32_t *)(row + 0x128);
    int maximum = *(const int32_t *)(row + 0x12c);
    int charge = *(const int32_t *)(row + 0x13c);
    if (current < 0 || maximum < 0) return 0;

    digits[0] = 'A';
    digits[1] = 'P';
    digits[2] = ' ';
    unsigned count = 3;
    count += append_decimal(digits + count, (unsigned)current);
    digits[count++] = '/';
    count += append_decimal(digits + count, (unsigned)maximum);
    if (charge > 0) {
        digits[count++] = ' ';
        digits[count++] = '+';
        count += append_decimal(digits + count, (unsigned)charge);
    }
    return count;
}

int enemy_hp_draw(TlrEnemyHpFrame *frame, void *canvas, const unsigned char *record,
                  unsigned slot, float x, float y, float width, float height) {
    if (!frame || !canvas || !record || slot > 17) return 0;
    uintptr_t base = frame->main_base;
    if (!base) return 0;
    void *manager = *(void **)(base + 0x6b69778);
    if (!manager) return 0;
    typedef void *(*GetFont)(void *, int);
    GetFont get_font = (GetFont)(base + 0x2655690);
    Immediate draw = (Immediate)(base + 0x2663af0);

    if (slot == 17) {
        uint16_t ap_digits[38]; // Three signed 32-bit values, separators and text controls.
        unsigned id = *(const uint32_t *)record;
        unsigned count = format_enemy_ap(ap_digits, battle_enemy_union(base, id));
        if (!count || !(width > 0)) return 0;
        void *font = get_font((void *)0, 0);
        if (!font) return 0;
        float scale = tlr_custom_text_scale(1.20f);
        // The target name and AP share the native name baseline. Use the
        // right side of its 576-unit row, independent of HP-bar geometry.
        float fit_scale = (width * 0.45f) / (count * 15.5f);
        if (scale > fit_scale) scale = fit_scale;
        float xy[2] = {x + width - count * 15.5f * scale, y};
        ap_digits[count++] = 0xe001;
        ap_digits[count++] = 0xe00b;
        GameText ap = {ap_digits, count * 2, count * 2};
        draw(manager, canvas, xy, &ap, font, 0, 0, 1, 0.88f, 0.59f, 1, scale, scale, -2, 0, 0, 0);
        return 1;
    }
    const int detail = slot == 16;
    // Types 3 and 6 are the native HP-aware target representations. Their
    // animated counter is at +0x30; +0x38 is its displayed value and +0x3c its
    // actual destination. Read the destination so damage is reflected at once.
    int hp = *(const int *)(record + 0x3c);
    if (hp < 0 || hp > 2000000000) return 0;
    uint16_t digits[16];
    unsigned count = append_decimal(digits, (unsigned)hp);
    digits[count++] = 0xe001; digits[count++] = 0xe00b;
    GameText text = {digits, count * 2, count * 2};
    float scale = tlr_custom_text_scale(detail ? 1.50f : 1.20f);
    void *font = get_font((void *)0, 0);
    if (!font) return 0;
    // Use the bar's final animated position, including the target-card slide.
    // Both native HP-bar variants keep their right edge while animating the
    // fill. Align the digits to that edge so damage never slides the label.
    unsigned digit_count = count - 2;
    float label_width = digit_count * 15.5f * scale;
    float xy[2] = {x + width - label_width - 2, y + height - (detail ? 40 : 32)};
    // The game's immediate painter owns a temporary text record and frees it
    // after submitting geometry. No pooled handle survives a battle/UI reset.
    draw(manager, canvas, xy, &text, font, 0, 0, 1, 1, 1, 1, scale, scale, -2, 0, 0, 0);
    return 1;
}
