static void tlr_touch_reset(void) { /* No touch input in this harness. */ }
#import <Foundation/Foundation.h>
#include <stdatomic.h>
#include "tlr_class_route_game.h"
#include "tlr_field_hud_catalog.inc"

#define LOG(...) ((void)0)
typedef enum { TLR_WHITE, TLR_GOLD } TlrInk;
typedef struct { const uint8_t *data; int stride, count; } TlrTable;
static uint8_t units[80][724];
static NSMutableArray<NSString *> *lines;
static const uint8_t *tlr_scale_manager(void) { return units[0]; }
static TlrTable tlr_table(const uint8_t *manager, int id) {
    assert(manager == units[0] && id == 0xee);
    return (TlrTable){units[0], 724, 80};
}
static const uint8_t *tlr_scale_row(TlrTable table, int row, int minimum) {
    return row >= 0 && row < table.count && table.stride >= minimum ? table.data + row * table.stride : NULL;
}
static int16_t tlr_s16(const uint8_t *address) { int16_t n; memcpy(&n,address,2); return n; }
static NSDictionary *tlr_material_drop_configs(uintptr_t manager, NSDictionary *items) {
    assert(manager == (uintptr_t)units[0] && items[@"9044039"] && items[@"9044040"]);
    return @{@754:@[@"9044039", @"9044039"], @761:@[@"9044040"]};
}
static float tlr_text_units(NSString *text) { return text.length; }
static void tlr_frame_line(TlrNativeFrame *frame, float x, float y, float scale, TlrInk ink, NSString *text) {
    assert(x >= 540 && x < 1380 && y >= 122 && y < 650 && scale > 0 && (ink == TLR_GOLD || ink == TLR_WHITE));
    [lines addObject:text];
    frame->count++;
}
#include "tlr_battle_loot_notice.inc"

static void set_unit(unsigned index, BOOL entered, int16_t config) {
    units[index][0] = entered;
    memcpy(units[index] + 12, &config, 2);
}

int main(void) {
    @autoreleasepool {
        const uint64_t start = UINT64_C(34000000000);
        lines = [NSMutableArray array];
        set_unit(0, YES, 761);  // allies cannot trigger a notice
        set_unit(40, YES, 754);
        set_unit(41, YES, 754); // linked/duplicate enemies do not duplicate loot
        set_unit(42, NO, 761);  // inactive roster slots do not count
        tlr_battle_loot_begin();
        assert(!tlr_battle_loot_tick(1, start));
        tlr_battle_loot_hud_ready();
        TlrNativeFrame *frame = (TlrNativeFrame *)tlr_battle_loot_tick(1, start);
        assert(frame && frame->count == 2 && frame->rect_count == 2);
        assert([lines[0] isEqual:@"注意：限量素材"] &&
            [lines[1] isEqual:@"伊米尔　直接掉落 武器配方63　捕获后分解 克尔皮核心"]);
        tlr_battle_loot_hud_ready();
        assert(tlr_battle_loot_tick(1, start + UINT64_C(9999999999)));
        assert(!tlr_battle_loot_tick(1, start + UINT64_C(10000000000)));
        assert(!tlr_battle_loot_tick(1, start + UINT64_C(11000000000)));

        tlr_battle_loot_end();
        tlr_battle_loot_begin();
        assert(!tlr_battle_loot_tick(1, start));
        set_unit(42, YES, 761);
        [lines removeAllObjects];
        tlr_battle_loot_hud_ready();
        frame = (TlrNativeFrame *)tlr_battle_loot_tick(1, start);
        assert(frame && frame->count == 3 &&
            [lines containsObject:@"神圣仆人　直接掉落 武器配方64　捕获后分解 克尔皮核心"]);
        tlr_battle_loot_end();
        assert(!tlr_battle_loot_tick(1, start + 1));

        memset(units, 0, sizeof(units));
        set_unit(40, YES, 769);
        [lines removeAllObjects];
        tlr_battle_loot_begin();
        tlr_battle_loot_hud_ready();
        frame = (TlrNativeFrame *)tlr_battle_loot_tick(1, start);
        assert(frame && frame->count == 2 && [lines[1] isEqual:@"恐惧之翼　捕获后分解 克尔皮核心"]);

        memset(units, 0, sizeof(units));
        tlr_battle_loot_begin();
        tlr_battle_loot_hud_ready();
        assert(!tlr_battle_loot_tick(1, start));
        puts("Battle loot notice: active enemies, deduplication, multiple monsters, 10 seconds and cleanup passed");
    }
}
