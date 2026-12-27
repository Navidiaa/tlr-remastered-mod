// Switch 1.0.1 location map. Positions use the native map panel's world bounds.
#include <mach/mach.h>

static TlrNativeFrame tlr_chest_frame;
static NSDictionary<NSString *, NSArray *> *tlr_chest_index;
#include "tlr_dig_map.inc"

static float tlr_chest_float(const uint8_t *address) {
    float value;
    memcpy(&value, address, sizeof(value));
    return value;
}

static NSString *tlr_map_package(const uint8_t *base, const uint8_t *level) {
    const uint8_t *package = tlr_pointer(level + 0x20);
    const uint8_t *names = tlr_pointer(base + 0x6cd3540);
    if (!package || !names) return nil;
    unsigned name = (unsigned)tlr_i32(package + 0x18);
    if (name >> 14 >= 128) return nil;
    const uint8_t *chunk = tlr_pointer(names + 8 * (name >> 14));
    if (!chunk) return nil;
    const uint8_t *entry = tlr_pointer(chunk + 8 * (name & 0x3fff));
    if (!entry || (*entry & 1)) return nil;
    const char *text = (const char *)entry + 0x10;
    size_t length = strnlen(text, 240);
    if (length == 240) return nil;
    return [[NSString alloc] initWithBytes:text length:length encoding:NSASCIIStringEncoding].lastPathComponent;
}

static NSString *tlr_rare_fstring(uintptr_t address);
static BOOL tlr_field_resource_mounted(uintptr_t owner, NSString *scene, NSString *resource);

static NSString *tlr_field_map_scene(uintptr_t owner) {
    if (!owner) return nil;
    // Native scene labels can be lowercase, while the mod indexes use uppercase.
    NSString *scene = tlr_rare_fstring(owner + 0x170).uppercaseString;
    return [scene isEqualToString:tlr_rare_fstring(owner + 0x218).uppercaseString] ? scene : nil;
}

static bool tlr_ancient_ruins_floor(const char *scene) {
    return scene && strncmp(scene, "CKD_010", 7) == 0 &&
        scene[7] >= '1' && scene[7] <= '6' && !scene[8];
}

static bool tlr_field_map_without_item(const char *scene) {
    return scene && (tlr_ancient_ruins_floor(scene) || !strcmp(scene, "ESG_0101") ||
                     !strcmp(scene, "ESA_0101") || !strcmp(scene, "ESB_0101"));
}

static void tlr_field_area_map_access(uint64_t *registers, int param) {
    (void)param;
    // The Y-key handler uses w23 for the requested map item's row.
    // -2 is its native "no item required" value. Keep the contents of the inventory intact.
    uint32_t item = (uint32_t)registers[23];
    if (item < 0x9f || item > 0xa3) return;
    @autoreleasepool {
        NSString *scene = tlr_field_map_scene(registers[21]);
        if (!tlr_field_map_without_item(scene.UTF8String)) return;
        registers[23] = (uint32_t)-2;
        if (getenv("DM_TLR_MAP_PROBE"))
            LOG("TLR area map: bypass fragment requirement for %s (item row %#x)", scene.UTF8String, item);
    }
}

static BOOL tlr_map_has_points(NSString *resource) {
    return resource.length && (tlr_chest_index[resource].count || [tlr_dig_map_resources()[resource] count]);
}

static NSArray *tlr_map_chests(const uint8_t *base, uintptr_t owner, NSString *scene, NSString **map_name) {
    *map_name = nil;
    if (!scene.length) return nil;
    const uint8_t *engine = tlr_pointer(base + 0x741ddd8);
    const uint8_t *instance = engine ? tlr_pointer(engine + 0xc60) : NULL;
    const uint8_t *players = instance ? tlr_pointer(instance + 0x38) : NULL;
    const uint8_t *local = players ? tlr_pointer(players) : NULL;
    const uint8_t *controller = local ? tlr_pointer(local + 0x30) : NULL;
    const uint8_t *pawn = controller ? tlr_pointer(controller + 0x618) : NULL;
    const uint8_t *level = pawn ? tlr_pointer(pawn + 0x20) : NULL;
    const uint8_t *world = level ? tlr_pointer(level + 0xc0) : NULL;
    if (!world) return nil;

    NSString *scene_resource = [scene stringByAppendingString:@"_MP0"];
    BOOL scene_indexed = tlr_map_has_points(scene_resource);
    NSString *pawn_resource = tlr_map_package(base, level).uppercaseString;
    if (scene_indexed && [pawn_resource isEqualToString:scene_resource]) {
        *map_name = pawn_resource;
        return tlr_chest_index[pawn_resource] ?: @[];
    }
    const uint8_t *levels = tlr_pointer(world + 0x160);
    int count = tlr_i32(world + 0x168);
    if (!levels || count < 1 || count > 256) return nil;
    NSString *fallback = nil;
    BOOL ambiguous = NO;
    for (int i = 0; i < count; i++) {
        const uint8_t *loaded = tlr_pointer(levels + 8 * i);
        if (!loaded) continue;
        NSString *name = loaded == level ? pawn_resource : tlr_map_package(base, loaded).uppercaseString;
        if (!tlr_map_has_points(name)) continue;
        // A streamed neighbor can stay loaded while the player moves floors.
        if ([name isEqualToString:scene_resource]) {
            *map_name = name;
            return tlr_chest_index[name] ?: @[];
        }
        if (scene_indexed || !tlr_field_resource_mounted(owner, scene, name)) continue;
        if (!fallback) fallback = name;
        else if (![fallback isEqualToString:name]) ambiguous = YES;
    }
    // Some areas mount another scene's resource. Use it only when unique and
    // there is no indexed resource for the active scene waiting to stream in.
    if (!fallback || ambiguous) return nil;
    *map_name = fallback;
    return tlr_chest_index[fallback] ?: @[];
}

static NSDictionary *tlr_object_live_rows(uintptr_t owner, NSString *map_name, unsigned object_kind) {
    NSMutableDictionary *indices = [NSMutableDictionary dictionary];
    if (!owner || !map_name) return indices;
    // The active obj_set is authoritative when areas reuse another area's map.
    // Each row names its actual MP resource in column 1. +0x930 is the
    // secondary table; process +0x998 last so the active area takes precedence.
    for (unsigned slot = 0; slot < 2; slot++) {
        uint8_t header[0x40];
        vm_size_t size = 0;
        if (vm_read_overwrite(mach_task_self(), owner + (slot ? 0x998 : 0x930),
                              sizeof(header), (vm_address_t)header, &size) != KERN_SUCCESS || size != sizeof(header)) continue;
        uintptr_t rows, strings, end;
        uint32_t fields, stride, count;
        memcpy(&rows, header + 0x18, 8);
        memcpy(&strings, header + 0x20, 8);
        memcpy(&end, header + 0x28, 8);
        memcpy(&fields, header + 0x30, 4);
        memcpy(&stride, header + 0x34, 4);
        memcpy(&count, header + 0x38, 4);
        if (fields != 29 || stride != 0x50 || !count || count > 9371 || !rows ||
            strings < rows || strings - rows != (uintptr_t)stride * count ||
            end <= strings || end - strings > 1024 * 1024) continue;
        NSMutableData *data = [NSMutableData dataWithLength:end - rows];
        if (vm_read_overwrite(mach_task_self(), rows, data.length,
                              (vm_address_t)data.mutableBytes, &size) != KERN_SUCCESS || size != data.length) continue;
        const uint8_t *bytes = data.bytes;
        const char *pool = (const char *)bytes + (strings - rows);
        size_t pool_size = end - strings;
        NSMutableDictionary *fallback = [NSMutableDictionary dictionary];
        NSMutableDictionary *exact = [NSMutableDictionary dictionary];
        for (unsigned i = 0; i < count; i++) {
            const uint8_t *row = bytes + i * stride;
            uint32_t kind, resource;
            int32_t dummy, index;
            memcpy(&resource, row, 4);
            memcpy(&kind, row + 8, 4);
            memcpy(&dummy, row + 12, 4);
            memcpy(&index, row + 24, 4);
            if (kind != object_kind || resource >= pool_size || index < 0 || index >= 9371) continue;
            // Some cooked dungeon placements move a dummy to another MP
            // resource without changing its obj_set row. The active area's
            // unique dummy ID still identifies it. Never use a stale secondary
            // table for this fallback, or guess between conflicting rows.
            if (slot) {
                id previous = fallback[@(dummy)];
                fallback[@(dummy)] = !previous || [previous isEqual:@(index)] ? @(index) : (id)[NSNull null];
            }
            size_t length = strnlen(pool + resource, pool_size - resource);
            if (length == pool_size - resource) continue;
            NSString *name = [[NSString alloc] initWithBytes:pool + resource length:length encoding:NSASCIIStringEncoding];
            if ([name.uppercaseString isEqualToString:map_name]) exact[@(dummy)] = @(index);
        }
        for (NSNumber *dummy in fallback)
            if ([fallback[dummy] isKindOfClass:[NSNumber class]]) indices[dummy] = fallback[dummy];
        [indices addEntriesFromDictionary:exact];
    }
    return indices;
}

static NSDictionary *tlr_chest_live_rows(uintptr_t owner, NSString *map_name) {
    return tlr_object_live_rows(owner,map_name,2);
}

static BOOL tlr_chest_is_open(uintptr_t table, NSNumber *index) {
    // obj_set column 7 is the global object-state index. Chest dummy IDs are
    // local to each map and can have gaps (GAS IDs 0, 1, 11 use consecutive rows).
    // main+0x25e9114 stores the same index at actor+0x7b8; +0x25e9118
    // resolves its state at the game-state owner +0x5b80 + index*4.
    if (!table || ![index isKindOfClass:[NSNumber class]]) return NO;
    NSInteger row = index.integerValue;
    if (row < 0 || row >= 0x926c / 4) return NO;
    uint32_t state;
    vm_size_t size = 0;
    if (vm_read_overwrite(mach_task_self(), table + 0x5b80 + row * 4, sizeof(state),
                          (vm_address_t)&state, &size) != KERN_SUCCESS || size != sizeof(state))
        return NO;
    // Closed/open transitions are 0x000c002d -> 0x000c0031. Other flags,
    // including 0x40 when a different area is loaded, are independent.
    return (state & UINT32_C(0x31)) == UINT32_C(0x31);
}

static void tlr_chest_map(uint64_t *regs, int param) {
    (void)param;
    regs[12] = 0;
    const uint8_t *panel = (const uint8_t *)regs[20];
    TlrNativeFrame *frame = &tlr_chest_frame;
    if (!frame->main_base) {
        for (int i = 0; i < g_nmod; i++)
            if (!strcmp(g_mod[i].name, "main")) { frame->main_base = (uintptr_t)g_mod[i].base; break; }
    }
    const uint8_t *base = (const uint8_t *)frame->main_base;
    if (!base || !panel || !panel[0x2c1]) {
        tlr_dig_map_state.panel=0;tlr_dig_map_state.down=false;
        return;
    }

    @autoreleasepool {
        // The original field marker projection at main+0x2afd778 swaps world axes.
        float center_x = tlr_chest_float(panel + 0x2d8);
        float center_y = tlr_chest_float(panel + 0x2dc);
        float world_span = tlr_chest_float(panel + 0x2e4) * tlr_chest_float(base + 0x4f823c4);
        float x0 = tlr_chest_float(panel + 0x308), y0 = tlr_chest_float(panel + 0x30c);
        float x1 = tlr_chest_float(panel + 0x318), y1 = tlr_chest_float(panel + 0x31c);
        float left = tlr_chest_float(panel + 0x310), top = tlr_chest_float(panel + 0x314);
        if (!(world_span > 0 && x1 > x0 && y1 > y0)) return;

        uintptr_t states = (uintptr_t)tlr_pointer(base + 0x74284a0);
        NSString *scene = tlr_field_map_scene(states), *map_name = nil;
        NSArray *chests = tlr_map_chests(base, states, scene, &map_name);
        if (getenv("DM_TLR_MAP_PROBE")) {
            static NSString *prior_scene, *prior_resource;
            static float prior_x, prior_y, prior_span;
            if (![scene isEqualToString:prior_scene] || ![map_name isEqualToString:prior_resource]) {
                if (scene.length && map_name.length) LOG("TLR area map: scene=%s resource=%s gather candidates=%lu",
                    scene.UTF8String, map_name.UTF8String, (unsigned long)[tlr_dig_map_resources()[map_name] count]);
                prior_scene = scene;
                prior_resource = map_name;
            }
            if (center_x != prior_x || center_y != prior_y || world_span != prior_span) {
                LOG("TLR area map: center %.1f %.1f span %.1f canvas %.1f %.1f %.1f %.1f clip %.1f %.1f, chests %lu",
                    center_x, center_y, world_span, x0, y0, x1, y1, left, top, (unsigned long)chests.count);
                prior_x = center_x; prior_y = center_y; prior_span = world_span;
            }
        }
        NSDictionary *live_rows = tlr_chest_live_rows(states, map_name);
        // The map texture keeps its aspect ratio. Both axes use the vertical
        // canvas span. The horizontal extent only defines the clip rectangle.
        float pixels_per_world_unit = (y1 - y0) / world_span;
        frame->count = frame->rect_count = 0;
        uint64_t buttons;int32_t axes[4];dm_input_peek(&buttons,axes);
        tlr_dig_map_switch(&tlr_dig_map_state,(uintptr_t)panel,!!(buttons&DM_BTN_ZR));
        NSMutableArray *dig_obstacles=[NSMutableArray array];
        for (NSDictionary *chest in chests) {
            BOOL is_open = tlr_chest_is_open(states, live_rows[chest[@"id"]] ?: chest[@"state_index"]);
            float x = x0 + ([chest[@"y"] floatValue] - center_y) * pixels_per_world_unit;
            float y = y0 + (center_x - [chest[@"x"] floatValue]) * pixels_per_world_unit;
            if (!(x > left + 10 && x < x1 - 40 && y > top + 12 && y < y1 - 12)) continue;
            NSString *label = [NSString stringWithFormat:@"\u5b9d\u7bb1 %@%@", chest[@"id"],
                               is_open ? @" (\u5df2\u5f00\u542f)" : @""];
            tlr_frame_line(frame, x, y - 10, .75f, TLR_GOLD, label);
            CGRect occupied=CGRectMake(x,y-10,is_open ? 180:100,24);
            [dig_obstacles addObject:[NSValue valueWithBytes:&occupied objCType:@encode(CGRect)]];
        }
        // RareMap uses the same native world-to-map transform as the chests.
        // Only current, positively enabled/latent enemies have live markers.
        NSDictionary *rare_snapshot = tlr_rare_map_snapshot();
        NSMutableArray *labels=[NSMutableArray array];
        NSArray *tracked=tlr_tracking_marker_snapshot()[@"markers"];
        NSMutableSet *tracked_points=[NSMutableSet set];
        for (NSDictionary *marker in tracked) if ([scene isEqualToString:marker[@"scene"]])
            [tracked_points addObject:[NSString stringWithFormat:@"%@:%@",marker[@"mapResource"],marker[@"id"]]];
        for (unsigned pass=0;pass<2;pass++) for (NSDictionary *rare in pass ? rare_snapshot[@"markers"] : tracked) {
            if (![scene isEqualToString:rare[@"scene"]]) continue;
            if (pass && [tracked_points containsObject:[NSString stringWithFormat:@"%@:%@",rare[@"mapResource"],rare[@"id"]]]) continue;
            float red=pass ? 1.f : .12f,green=pass ? .27f : .92f,blue=pass ? .72f : 1.f;
            float x = x0 + ([rare[@"y"] floatValue] - center_y) * pixels_per_world_unit;
            float y = y0 + (center_x - [rare[@"x"] floatValue]) * pixels_per_world_unit;
            if (!(x > left + 10 && x < x1 - 12 && y > top + 12 && y < y1 - 12)) continue;
            if (frame->rect_count + 4 <= TLR_NATIVE_RECTS) {
                frame->rects[frame->rect_count++] = (TlrNativeRect){x-7,y-7,14,14,{.02f,.01f,.03f,.9f}};
                if ([rare[@"oneTime"] boolValue]) {
                    frame->rects[frame->rect_count++] = (TlrNativeRect){x-1.5f,y-5,3,7,{red,green,blue,1}};
                    frame->rects[frame->rect_count++] = (TlrNativeRect){x-1.5f,y+3,3,3,{red,green,blue,1}};
                } else {
                    frame->rects[frame->rect_count++] = (TlrNativeRect){x-5,y-3,10,6,{red,green,blue,1}};
                    frame->rects[frame->rect_count++] = (TlrNativeRect){x-3,y-5,6,10,{red,green,blue,1}};
                    frame->rects[frame->rect_count++] = (TlrNativeRect){x-1,y-1,2,2,{1,1,1,1}};
                }
            }
            // Keep every point visible; densely packed repeated names share a label.
            int member_count = pass ? 0 : [rare[@"memberCount"] intValue];
            float label_width = member_count > 0 ? 200.f : 160.f;
            float label_x=MIN(x+13,x1-label_width-40),label_y=y-13;
            CGRect label_rect = CGRectMake(label_x,label_y,label_width,27);
            BOOL crowded=NO;
            for (NSValue *value in labels) {
                CGRect rect;[value getValue:&rect size:sizeof rect];
                if (CGRectIntersectsRect(rect,label_rect)) {crowded=YES;break;}
            }
            if (!crowded) {
                NSString *name = rare[@"name"];
                if (member_count > 0) name = [name stringByAppendingFormat:@" x%d", member_count];
                [labels addObject:[NSValue valueWithBytes:&label_rect objCType:@encode(CGRect)]];
                tlr_frame_line(frame,label_x,label_y,.85f,pass ? TLR_PINK : TLR_AQUA,name);
            }
        }
        [dig_obstacles addObjectsFromArray:labels];
        tlr_dig_map_draw(frame,map_name,states,scene,center_x,center_y,pixels_per_world_unit,
                         x0,y0,left,top,x1,y1,dig_obstacles);
        tlr_frame_line(frame,left+12,y1-24,.50f,
            tlr_dig_map_state.enabled ? TLR_GOLD:TLR_GRAY,
            tlr_dig_map_state.enabled ? @"ZR  \u9690\u85cf\u666e\u901a\u6316\u6398\u70b9" : @"ZR  \u663e\u793a\u666e\u901a\u6316\u6398\u70b9");
        frame->show = 3;
        regs[12] = (uintptr_t)frame;
    }
}

static void tlr_chest_map_init(void) {
    gate_obs_set(OBS_TLR_CHEST_MAP, tlr_chest_map);
    const char *path = getenv("DM_TLR_CHEST_INDEX");
    if (!path || !*path) return;
    NSData *data = [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:path]];
    if (!data) return;
    NSDictionary *index = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    NSMutableDictionary *maps = [NSMutableDictionary dictionary];
    for (NSDictionary *record in index[@"maps"]) {
        NSString *name = [record[@"map"] lastPathComponent].stringByDeletingPathExtension;
        if (name.length) maps[name] = record[@"chests"];
    }
    tlr_chest_index = maps;
}
