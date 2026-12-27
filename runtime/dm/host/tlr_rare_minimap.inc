// Feed confirmed rare positions and chest states to the native rotating minimap.
#include "tlr_rare_minimap_game.h"
static BOOL tlr_field_hud_seen;
static NSString *tlr_field_hud_scene;
static TlrRareMiniFrame tlr_rare_mini_frame;

static uintptr_t tlr_minimap_base(void) {
    if (!tlr_rare_mini_frame.main_base) for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main")) {
            tlr_rare_mini_frame.main_base = (uintptr_t)g_mod[i].base;
            break;
        }
    return tlr_rare_mini_frame.main_base;
}

static unsigned tlr_field_open_windows(uintptr_t base);

static void tlr_field_minimap_access(uint64_t *registers, int param) {
    (void)param;
    registers[10] = 0;
    const uint8_t *map = (const uint8_t *)registers[19];
    if (!map || map[0x4e0] || tlr_dig_map_state.panel) return;
    uintptr_t base = tlr_minimap_base();
    uintptr_t owner = base ? tlr_rare_ptr(base + 0x74284a0) : 0;
    if (!owner) return;
    @autoreleasepool {
        NSString *scene = tlr_field_map_scene(owner);
        if (!tlr_field_map_without_item(scene.UTF8String)) return;
        uint32_t transition;
        if (!tlr_rare_read(owner + 0x23c, &transition, sizeof transition) || transition ||
            tlr_field_open_windows(base)) return;
        uintptr_t controller = tlr_field_controller(base);
        if (tlr_field_control_state(controller) != 1) return;
        uintptr_t pawn = tlr_rare_ptr(controller + 0x618);
        if (!pawn || tlr_rare_ptr(pawn) != base + 0x6815ee8) return;
        // The guest checks native pause before selecting the draw-only branch.
        registers[10] = UINT32_C(0x434b444d); // menu_test.S
        registers[11] = pawn;
    }
}

static void tlr_rare_minimap(uint64_t *registers, int param) {
    (void)param;
    TlrRareMiniFrame *frame = &tlr_rare_mini_frame;
    // This hook runs after the native map background was submitted.
    tlr_field_hud_seen = YES;
    frame->count = 0;
    uintptr_t base = tlr_minimap_base();
    uintptr_t states = base ? tlr_rare_ptr(base + 0x74284a0) : 0;
    NSString *scene = tlr_field_map_scene(states);
    tlr_field_hud_scene = scene;
    NSDictionary *snapshot = tlr_rare_map_snapshot();
    NSArray *tracked=tlr_tracking_marker_snapshot()[@"markers"];
    NSMutableSet *tracked_points=[NSMutableSet set];
    for (NSDictionary *marker in tracked) if ([scene isEqualToString:marker[@"scene"]])
        [tracked_points addObject:[NSString stringWithFormat:@"%@:%@",marker[@"mapResource"],marker[@"id"]]];
    for (unsigned pass=0;pass<2;pass++) for (NSDictionary *marker in pass ? snapshot[@"markers"] : tracked) {
        if (![scene isEqualToString:marker[@"scene"]]) continue;
        if (frame->count>=TLR_RARE_MINIMAP_POINTS) break;
        NSString *key=[NSString stringWithFormat:@"%@:%@",marker[@"mapResource"],marker[@"id"]];
        if (pass && [tracked_points containsObject:key]) continue;
        unsigned i=frame->count++;
        frame->points[i][0]=[marker[@"x"] floatValue];
        frame->points[i][1]=[marker[@"y"] floatValue];
        frame->points[i][2]=[marker[@"z"] floatValue];
        frame->kinds[i]=pass ? 0 : 3;
    }
    @autoreleasepool {
        NSString *map_name=nil;
        NSArray *chests=frame->main_base ? tlr_map_chests((const uint8_t *)frame->main_base,states,scene,&map_name) : nil;
        static NSString *cached_map;
        static uintptr_t cached_states;
        static uint64_t checked;
        static NSDictionary *live_rows;
        uint64_t now=now_ns();
        if (chests.count && (states!=cached_states || ![map_name isEqualToString:cached_map] || now-checked>UINT64_C(250000000))) {
            live_rows=tlr_chest_live_rows(states,map_name);
            cached_map=map_name;cached_states=states;checked=now;
        }
        unsigned closed=0,opened=0;
        for (NSDictionary *chest in chests) {
            if (frame->count>=TLR_RARE_MINIMAP_POINTS) break;
            BOOL is_open=tlr_chest_is_open(states,live_rows[chest[@"id"]] ?: chest[@"state_index"]);
            unsigned i=frame->count++;
            frame->points[i][0]=[chest[@"x"] floatValue];
            frame->points[i][1]=[chest[@"y"] floatValue];
            frame->points[i][2]=[chest[@"z"] floatValue];
            frame->kinds[i]=is_open ? 2 : 1;
            if (is_open) opened++;else closed++;
        }
        NSArray *gathering = tlr_dig_map_points(map_name,states,scene,tlr_dig_map_state.enabled);
        for (NSDictionary *point in gathering) {
            if (frame->count >= TLR_RARE_MINIMAP_POINTS) break;
            unsigned i = frame->count++;
            frame->points[i][0]=[point[@"x"] floatValue];frame->points[i][1]=[point[@"y"] floatValue];
            frame->points[i][2]=[point[@"z"] floatValue];
            NSArray *items = point[@"trackedItems"];
            frame->kinds[i] = [point[@"liveLimited"] boolValue] ? TLR_MINIMAP_LIVE_LIMITED_GATHER :
                items.count ? TLR_MINIMAP_TRACKED_GATHER : 4;
        }
        if (getenv("DM_TLR_MINIMAP_PROBE")) {
            static NSString *prior_map;
            static unsigned prior_closed = ~0u, prior_opened = ~0u;
            static NSUInteger prior_gathering = NSNotFound;
            if ((map_name != prior_map && ![map_name isEqualToString:prior_map]) ||
                closed != prior_closed || opened != prior_opened || gathering.count != prior_gathering) {
                LOG("TLR minimap chests: map=%s closed=%u opened=%u gathering=%lu",
                    map_name.UTF8String ?: "none", closed, opened, (unsigned long)gathering.count);
                prior_map = map_name;
                prior_closed = closed;
                prior_opened = opened;
                prior_gathering = gathering.count;
            }
        }
    }
    registers[9] = frame->count ? (uintptr_t)frame : 0;
}
