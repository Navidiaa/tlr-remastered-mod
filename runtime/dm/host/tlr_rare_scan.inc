// Switch 1.0.1: inspect already instantiated field enemies, without invoking
// game functions or changing spawn conditions. Called only by the build gate.
#include <mach/mach.h>
#include <math.h>

static BOOL tlr_rare_read(uintptr_t address, void *buffer, size_t length) {
    vm_size_t copied = 0;
    return address >= 0x10000 && length &&
        vm_read_overwrite(mach_task_self(), (vm_address_t)address, (vm_size_t)length,
                          (vm_address_t)buffer, &copied) == KERN_SUCCESS && copied == length;
}
static uintptr_t tlr_rare_ptr(uintptr_t address) {
    uintptr_t value = 0; tlr_rare_read(address, &value, sizeof(value)); return value;
}
static NSString *tlr_rare_fstring(uintptr_t address) {
    unsigned char header[16];
    if (!tlr_rare_read(address, header, sizeof(header))) return nil;
    int count = tlr_i32(header + 8), capacity = tlr_i32(header + 12);
    if (count < 1 || count > 256 || capacity < count) return nil;
    unichar text[256];
    if (!tlr_rare_read((uintptr_t)tlr_pointer(header), text, count * 2)) return nil;
    while (count && !text[count - 1]) count--;
    return [NSString stringWithCharacters:text length:count];
}
static BOOL tlr_rare_table(uintptr_t manager, int index, int stride, TlrTable *result) {
    unsigned char header[64];
    if (!tlr_rare_read(manager + index * 64, header, sizeof(header))) return NO;
    *result = (TlrTable){tlr_pointer(header + 48), tlr_i32(header + 8), tlr_i32(header + 12)};
    return result->data && result->stride == stride && result->count > 0 && result->count < 200000;
}
static BOOL tlr_rare_row(TlrTable table, int id, void *buffer) {
    return id >= 0 && id < table.count &&
        tlr_rare_read((uintptr_t)table.data + (size_t)id * table.stride, buffer, table.stride);
}
static NSString *tlr_rare_text(uintptr_t texts, int count, int id) {
    unsigned char header[16];
    if (id < 0 || id >= count || !tlr_rare_read(texts + 16 * (size_t)id, header, 16)) return nil;
    int bytes = tlr_i32(header + 8);
    if (bytes < 2 || bytes > 2048 || bytes % 2) return nil;
    unichar raw[1024], clean[1024];
    if (!tlr_rare_read((uintptr_t)tlr_pointer(header), raw, bytes)) return nil;
    unsigned n = 0;
    for (int i = 0; i < bytes / 2; i++) {
        unsigned c = raw[i];
        if (c == 0xe00b) break;
        if (c == 0xe01b) { i += 2; continue; }
        if (c && c != 0xffff && (c < 0xe000 || c > 0xe0ff)) clean[n++] = c;
    }
    return [[NSString stringWithCharacters:clean length:n]
            stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

typedef struct {
    uintptr_t raw, conditions;
    uint32_t bytes;
    NSData *rows, *strings;
    int stride, count;
} TlrRareRawTable;

static BOOL tlr_rare_raw_table(uintptr_t wrapper, int fields, int stride, TlrRareRawTable *table) {
    unsigned char h[0x68];
    if (!tlr_rare_read(wrapper, h, sizeof(h))) return NO;
    uintptr_t raw = (uintptr_t)tlr_pointer(h), rows = (uintptr_t)tlr_pointer(h + 0x18);
    uintptr_t strings = (uintptr_t)tlr_pointer(h + 0x20), conditions = (uintptr_t)tlr_pointer(h + 0x28);
    uint32_t bytes = (uint32_t)tlr_i32(h + 8);
    int count = tlr_i32(h + 0x38);
    if (tlr_i32(h + 0x30) != fields || tlr_i32(h + 0x34) != stride || count < 0 || count > 20000 ||
        !raw || bytes < 48 || bytes > 8 * 1024 * 1024 || rows < raw || strings < rows ||
        conditions < strings || conditions > raw + bytes ||
        strings - rows != (uintptr_t)count * stride || conditions - strings > 1024 * 1024) return NO;
    NSMutableData *r = [NSMutableData dataWithLength:(size_t)count * stride];
    NSMutableData *s = [NSMutableData dataWithLength:conditions - strings];
    if ((r.length && !tlr_rare_read(rows, r.mutableBytes, r.length)) ||
        (s.length && !tlr_rare_read(strings, s.mutableBytes, s.length))) return NO;
    *table = (TlrRareRawTable){raw, conditions, bytes, r, s, stride, count};
    return YES;
}
static NSString *tlr_rare_raw_string(TlrRareRawTable table, uint32_t offset) {
    if (offset >= table.strings.length) return nil;
    const char *start = (const char *)table.strings.bytes + offset;
    size_t remain = table.strings.length - offset, count = strnlen(start, remain);
    return count < remain && count < 1024
        ? [[NSString alloc] initWithBytes:start length:count encoding:NSASCIIStringEncoding] : nil;
}

static NSString *tlr_rare_raw_map_key(TlrRareRawTable table, uint32_t offset) {
    return tlr_rare_raw_string(table, offset).uppercaseString;
}

#include "tlr_spawn_condition.inc"
#include "tlr_rare_once_data.h"
#include "tlr_field_hud_catalog.inc"

static BOOL tlr_field_resource_mounted(uintptr_t owner, NSString *scene, NSString *resource) {
    TlrRareRawTable maps;
    if (!tlr_rare_raw_table(owner + 0xa78, 0x18, 0x60, &maps)) return NO;
    const uint8_t *row = maps.rows.bytes;
    for (int i = 0; i < maps.count; ++i, row += maps.stride) {
        if (row[8] != 1 || ![scene isEqualToString:tlr_rare_raw_map_key(maps, (uint32_t)tlr_i32(row+4))]) continue;
        BOOL valid = YES;
        if (!tlr_rare_condition(maps, (uint32_t)tlr_i32(row+12), owner, &valid) || !valid) continue;
        for (int off = 20; off < 80; off += 8) {
            int32_t offset = tlr_i32(row+off);
            if (offset < 0 || ![resource isEqualToString:tlr_rare_raw_map_key(maps, (uint32_t)offset)]) continue;
            if (tlr_rare_condition(maps, (uint32_t)tlr_i32(row+off+4), owner, &valid) && valid) return YES;
        }
    }
    return NO;
}

static BOOL tlr_rare_once_at(NSString *scene, NSString *resource, int dummy, int encounter, int config) {
    const char *scene_name = scene.UTF8String, *resource_name = resource.UTF8String;
    if (!scene_name || !resource_name) return NO;
    for (size_t i = 0; i < sizeof tlr_rare_once_points / sizeof *tlr_rare_once_points; ++i) {
        const __typeof__(*tlr_rare_once_points) *point = &tlr_rare_once_points[i];
        if (point->config == config && point->encounter == encounter && point->dummy == dummy &&
            !strcmp(point->scene, scene_name) && !strcmp(point->resource, resource_name)) return YES;
    }
    return NO;
}

static BOOL tlr_rare_once_target(NSArray<NSNumber *> *configs) {
    static NSIndexSet *one_time_configs;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableIndexSet *ids = [NSMutableIndexSet indexSet];
        for (size_t i = 0; i < sizeof tlr_rare_once_points / sizeof *tlr_rare_once_points; ++i)
            [ids addIndex:tlr_rare_once_points[i].config];
        one_time_configs = [ids copy];
    });
    for (NSNumber *config in configs)
        if ([one_time_configs containsIndex:config.unsignedIntegerValue]) return YES;
    return NO;
}

static void tlr_rare_found(NSMutableDictionary *found, NSString *map, NSString *name, BOOL one_time) {
    NSString *key = [NSString stringWithFormat:@"%@/%@", map, name];
    NSMutableDictionary *item = found[key];
    if (item) {
        item[@"count"] = @([item[@"count"] intValue] + 1);
        if (one_time) item[@"oneTime"] = @YES;
    } else {
        found[key] = [@{@"name":name, @"map":map, @"count":@1, @"oneTime":@(one_time)} mutableCopy];
    }
}

static NSDictionary *tlr_material_stock(uintptr_t manager, NSDictionary *needs);
static NSDictionary *tlr_field_guild_progress(uintptr_t owner, uintptr_t manager);

typedef enum {
    TLR_MATERIAL_SOURCE_UNKNOWN,
    TLR_MATERIAL_SOURCE_OTHER_MAP,
    TLR_MATERIAL_SOURCE_LOCAL_GATHER,
    TLR_MATERIAL_SOURCE_LOCAL_DROP,
} TlrMaterialSourceRank;

static NSDictionary *tlr_material_drop_configs(uintptr_t manager, NSDictionary *materials) {
    if (!materials.count) return @{};
    NSDictionary *items = tlr_item_catalog()[@"items"];
    NSMutableDictionary *requirements = [NSMutableDictionary dictionary];
    for (NSString *key in materials)
        for (NSArray *drop in items[key][@"fieldDrops"])
            if ([drop[1] intValue]) requirements[[drop[1] stringValue]] = @YES;
    NSDictionary *stock = requirements.count ? tlr_material_stock(manager, requirements) : nil;
    NSMutableDictionary *configs = [NSMutableDictionary dictionary];
    for (NSString *key in materials) {
        for (NSArray *drop in items[key][@"fieldDrops"]) {
            if ([drop[1] intValue] && ![stock[[drop[1] stringValue]] intValue]) continue;
            NSMutableArray *keys = configs[drop[0]];
            if (!keys) configs[drop[0]] = keys = [NSMutableArray array];
            [keys addObject:key];
        }
    }
    return configs;
}

static NSString *tlr_gather_point_key(const uint8_t *row, NSString *resource) {
    return [NSString stringWithFormat:@"%@:%d:%d:%d:%d", resource,
            tlr_i32(row + 12), tlr_i32(row + 24), tlr_i32(row + 64), row[60]];
}

static void tlr_live_limited_gather_actor(uintptr_t owner, uintptr_t actor, NSString *resource,
        NSMutableDictionary *gathering) {
    uint8_t data[0x87c];
    if (!tlr_rare_read(actor, data, sizeof data) ||
        (data[0x80] & 1) || (data[0x84] & 2) || !(data[0x7a3] & 0x10)) return;
    // The native visibility/interaction check uses the actor's own activation
    // bit. The +0x328 input lock also changes while the area map is open.
    int type = data[0x873], state = tlr_i32(data + 0x7b8);
    if ((type < 100 && type != 53 && type != 54) || !tlr_live_limited_gather_state(owner, state)) return;
    if (!tlr_dig_map_resources()[resource ?: @""])
        resource = tlr_rare_fstring(actor + 0x7a8).lastPathComponent;
    if (!resource.length || !tlr_dig_map_resources()[resource]) return;
    uintptr_t component = (uintptr_t)tlr_pointer(data + 0x158);
    float xyz[3];
    if (!component || !tlr_rare_read(component + 0x190, xyz, sizeof xyz) ||
        !isfinite(xyz[0]) || !isfinite(xyz[1]) || !isfinite(xyz[2])) return;
    NSMutableDictionary *points = gathering[resource];
    if (!points) gathering[resource] = points = [NSMutableDictionary dictionary];
    points[@[@(tlr_i32(data + 0x79c)), @(state)]] = @[@(xyz[0]), @(xyz[1]), @(xyz[2])];
}

static BOOL tlr_gather_point_available(TlrRareRawTable objects, const uint8_t *row,
        uintptr_t owner, uint32_t *flags) {
    int state = tlr_i32(row + 24), type = row[60];
    if (state < 0 || state >= 0x926c / 4) return NO;
    BOOL valid = YES;
    if (!tlr_rare_condition(objects, (uint32_t)tlr_i32(row + 4), owner, &valid) || !valid ||
        !tlr_rare_read(owner + 0x5b80 + state * 4, flags, sizeof(*flags))) return NO;
    return !((type >= 100 || type == 53 || type == 54) && (*flags & 0x1d) == 0x11);
}

static NSArray *tlr_material_gather_items(TlrRareRawTable objects, const uint8_t *row,
        uintptr_t owner, NSString *resource, NSDictionary *gather, uint32_t *flags) {
    NSArray *items = gather[tlr_gather_point_key(row, resource)];
    return items.count && tlr_gather_point_available(objects, row, owner, flags) ? items : nil;
}

static NSDictionary *tlr_tracked_gather_names(uintptr_t owner, NSString *scene, NSString *resource) {
    static NSDictionary *last_needs, *matched;
    static NSString *last_scene, *last_resource;
    static uintptr_t last_owner;
    static uint64_t next_scan, last_epoch;
    NSDictionary *needs = tlr_material_snapshot();
    if (!owner || !scene.length || !resource.length || !needs.count) return nil;
    uint64_t now = now_ns(), epoch = atomic_load(&tlr_tracking_load_epoch);
    if (needs == last_needs && owner == last_owner && epoch == last_epoch &&
        [scene isEqualToString:last_scene] && [resource isEqualToString:last_resource] && now < next_scan)
        return matched;
    last_needs = needs;
    last_scene = scene;
    last_resource = resource;
    last_owner = owner;
    last_epoch = epoch;
    next_scan = now + UINT64_C(250000000);
    matched = nil;

    TlrRareRawTable objects;
    if (!tlr_rare_raw_table(owner + 0x998, 29, 0x50, &objects)) return nil;
    NSDictionary *catalog = tlr_item_catalog(), *gather = catalog[@"fieldGather"], *names = catalog[@"items"];
    NSMutableDictionary *by_dummy = [NSMutableDictionary dictionary];
    const uint8_t *row = objects.rows.bytes;
    for (int i = 0; i < objects.count; ++i, row += objects.stride) {
        if (tlr_i32(row + 8) != 3 || !row[61] ||
            ![resource isEqualToString:tlr_rare_raw_map_key(objects, (uint32_t)tlr_i32(row))]) continue;
        uint32_t flags;
        NSArray *items = tlr_material_gather_items(objects, row, owner, resource, gather, &flags);
        // The native interaction check requires bit 3 on the initialized point.
        if (!items.count || (flags & 9u) != 9u) continue;
        NSNumber *dummy = @(tlr_i32(row + 12)), *state = @(tlr_i32(row + 24));
        for (NSString *item in items) {
            NSString *name = names[item][@"name"];
            if (!needs[item] || !name.length) continue;
            NSMutableDictionary *by_state = by_dummy[dummy];
            if (!by_state) by_dummy[dummy] = by_state = [NSMutableDictionary dictionary];
            NSMutableOrderedSet *outputs = by_state[state];
            if (!outputs) by_state[state] = outputs = [NSMutableOrderedSet orderedSet];
            [outputs addObject:name];
        }
    }
    matched = by_dummy;
    return matched;
}

static void tlr_material_gather_availability(uintptr_t owner, NSDictionary *materials,
        NSSet *mounted, NSSet *current, NSMutableDictionary *availability) {
    if (!materials.count || !mounted.count) return;
    NSDictionary *gather = tlr_item_catalog()[@"fieldGather"];
    // Use the active area's obj_set, including its actual spawn predicates.
    // The secondary table is not authoritative for the current area.
    TlrRareRawTable objects;
    if (!tlr_rare_raw_table(owner + 0x998, 29, 0x50, &objects)) return;
    const uint8_t *row = objects.rows.bytes;
    for (int i = 0; i < objects.count; ++i, row += objects.stride) {
        if (tlr_i32(row + 8) != 3 || !row[61]) continue;
        NSString *resource = tlr_rare_raw_map_key(objects, (uint32_t)tlr_i32(row));
        if (!resource || ![mounted containsObject:resource]) continue;
        uint32_t flags;
        NSArray *items = tlr_material_gather_items(objects, row, owner, resource, gather, &flags);
        TlrMaterialSourceRank rank = [current containsObject:resource] ?
            TLR_MATERIAL_SOURCE_LOCAL_GATHER : TLR_MATERIAL_SOURCE_OTHER_MAP;
        for (NSString *item in items)
            if (materials[item] && [availability[item] intValue] < rank) availability[item] = @(rank);
    }
}

static NSArray *tlr_field_hud_gather_snapshot(uintptr_t owner, NSString *scene,
        NSDictionary *gather, NSDictionary *mounted_by_scene) {
    TlrRareRawTable objects;
    if (!gather.count || !tlr_rare_raw_table(owner + 0x998, 29, 0x50, &objects)) return @[];
    NSMutableDictionary *sources = [NSMutableDictionary dictionary];
    NSMutableDictionary *known_mounts = [NSMutableDictionary dictionary];
    const uint8_t *row = objects.rows.bytes;
    for (int i = 0; i < objects.count; ++i, row += objects.stride) {
        if (tlr_i32(row + 8) != 3 || !row[61]) continue;
        NSString *resource = tlr_rare_raw_map_key(objects, (uint32_t)tlr_i32(row));
        if (!resource.length) continue;
        NSArray *point = gather[tlr_gather_point_key(row, resource)];
        uint32_t flags;
        if (!point || !tlr_gather_point_available(objects, row, owner, &flags)) continue;
        for (NSString *map in point[1]) {
            BOOL mounted = [mounted_by_scene[map] containsObject:resource];
            if (!mounted_by_scene) {
                NSArray *key = @[map, resource];
                if (!known_mounts[key]) known_mounts[key] = @(tlr_field_resource_mounted(owner, map, resource));
                mounted = [known_mounts[key] boolValue];
            }
            if (!mounted) continue;
            for (NSString *item in point[0]) {
                NSArray *key = @[item, @(tlr_i32(row + 24))];
                NSMutableSet *maps = sources[key];
                if (!maps) sources[key] = maps = [NSMutableSet set];
                [maps addObject:map];
            }
        }
    }
    return tlr_field_hud_gather_rows(sources, scene);
}

static NSString *tlr_rare_encounter_name(int encounter_id, int progress, TlrTable encounters,
        TlrTable monsters, TlrTable characters, TlrTable union_names, TlrTable character_names,
        uintptr_t texts, int text_count, int *rare_config, int *rare_stage, BOOL *valid) {
    unsigned char enc[48], monster[208], character[128], name_row[20];
    if (!tlr_rare_row(encounters, encounter_id, enc)) { *valid = NO; return nil; }
    int choice = 0;
    if (enc[0x25] && progress >= enc[0x25] && tlr_s16(enc + 0x26) != -1) choice = 12;
    else if (enc[0x1f] && progress >= enc[0x1f] && tlr_s16(enc + 0x20) != -1) choice = 6;
    int config = tlr_s16(enc + 0x1a + choice);
    if (!tlr_rare_row(monsters, config, monster)) { *valid = NO; return nil; }
    if (monster[4] != 1) return nil;
    *rare_config = config;
    *rare_stage = choice / 6;
    int name_id = tlr_s16(enc + 0x10);
    TlrTable names = union_names;
    if (name_id < 0) {
        if (!tlr_rare_row(characters, tlr_s16(monster), character)) { *valid = NO; return nil; }
        name_id = tlr_s16(character); names = character_names;
    }
    if (!tlr_rare_row(names, name_id, name_row)) { *valid = NO; return nil; }
    NSString *name = tlr_rare_text(texts, text_count, tlr_i32(name_row));
    if (!name.length) *valid = NO;
    return name;
}

// Match every encounter member's actual BR-selected config, not its leader's
// localized name. A tracked ordinary member can share a rare leader's union.
#include "tlr_tracking_scan.inc"

// UE4 replaces the original UE3 StateFrame with a native action object.
// 1ba3350 returns actor+3f0; 27ca3f8 constructs Special_Appear_Action through
// 2806e70, which installs vtable680cc70 and callback27e98f0 at action+70.
// Return -1 for an incomplete read or a changing ownership chain.
static int tlr_rare_latent(uintptr_t base, uintptr_t actor, const unsigned char *pawn_data) {
    uintptr_t ai = (uintptr_t)tlr_pointer(pawn_data + 0x500);
    if (!ai) return 0;
    unsigned char controller[0x510];
    if (!tlr_rare_read(ai, controller, sizeof(controller))) return -1;
    if ((uintptr_t)tlr_pointer(controller) != base + 0x680ab98 ||
        tlr_pointer(controller + 0x20) != tlr_pointer(pawn_data + 0x20) ||
        (uintptr_t)tlr_pointer(controller + 0x4f8) != actor || (controller[0x84] & 2)) return 0;
    uintptr_t expected_class = 0, special_name = 0;
    if (!tlr_rare_read(base + 0x7459218, &expected_class, 8) ||
        !tlr_rare_read(base + 0x73dd6a8, &special_name, 8)) return -1;
    if (!expected_class || !special_name) return -1;
    if ((uintptr_t)tlr_pointer(controller + 0x10) != expected_class) return 0;
    uintptr_t action = (uintptr_t)tlr_pointer(controller + 0x3f0);
    if (!action) return 0;
    unsigned char state[0x78];
    if (!tlr_rare_read(action, state, sizeof(state))) return -1;
    if ((uintptr_t)tlr_pointer(state) != base + 0x680cc70 ||
        (uintptr_t)tlr_pointer(state + 8) != ai ||
        (uintptr_t)tlr_pointer(state + 0x10) != special_name ||
        (uintptr_t)tlr_pointer(state + 0x70) != base + 0x27e98f0) return 0;
    uintptr_t current_ai = 0, current_action = 0, current_pawn = 0, current_vtable = 0;
    if (!tlr_rare_read(actor + 0x500, &current_ai, 8) ||
        !tlr_rare_read(actor, &current_vtable, 8) ||
        !tlr_rare_read(ai + 0x3f0, &current_action, 8) ||
        !tlr_rare_read(ai + 0x4f8, &current_pawn, 8)) return -1;
    if (current_ai != ai || current_action != action || current_pawn != actor ||
        current_vtable != base + 0x680d850) return -1;
    return 1;
}

static uintptr_t tlr_field_controller(uintptr_t b) {
    uintptr_t engine = tlr_rare_ptr(b + 0x741ddd8);
    uintptr_t instance = engine ? tlr_rare_ptr(engine + 0xc60) : 0;
    uintptr_t players = instance ? tlr_rare_ptr(instance + 0x38) : 0;
    uintptr_t local = players ? tlr_rare_ptr(players) : 0;
    return local ? tlr_rare_ptr(local + 0x30) : 0;
}

static int tlr_field_control_state(uintptr_t controller) {
    // APlayerController::IsMoveInputIgnored (main+0x1e10b00) reads +0x53d.
    // APlayerCameraManager::Start/StopCameraFade (main+0x224c660/6b0)
    // stores the active FadeAmount at +0x504. Spawned actors already exist
    // during the loading fade; wait for a visible, controllable field.
    uint8_t move_ignored = 1;
    float fade = 1;
    uintptr_t camera = controller ? tlr_rare_ptr(controller + 0x630) : 0;
    if (!controller || !camera || !tlr_rare_read(controller + 0x53d, &move_ignored, 1) ||
        !tlr_rare_read(camera + 0x504, &fade, 4) || !(fade >= 0 && fade <= 1))
        return -1;
    return !move_ignored && fade < .01f;
}

static void tlr_travel_add_tracked_points(NSMutableArray *points, NSDictionary *point,
                                         NSArray *targets) {
    for (NSString *target in targets) {
        NSString *name = tlr_tracking_target_catalog()[target][@"name"];
        if (!name.length) continue;
        NSMutableDictionary *entry = [point mutableCopy];
        entry[@"name"] = name;
        entry[@"target"] = target;
        [points addObject:entry];
    }
}

static NSDictionary *tlr_rare_snapshot(const uint8_t *base, bool travel) {
    if (!base) return nil;
    uint64_t hud_epoch = atomic_load(&tlr_tracking_load_epoch);
    uintptr_t b = (uintptr_t)base, owner = tlr_rare_ptr(b + 0x74284a0);
    NSString *scene = owner ? tlr_rare_fstring(owner + 0x218).uppercaseString : nil;
    if (!scene.length) return nil;
    NSDictionary *pending = @{ @"scene": scene, @"ready": @NO, @"field_ready": @NO,
                               @"has_enemies": @NO,
                               @"aggregate": @NO, @"rares": @[] };
    if (![scene isEqualToString:tlr_field_map_scene(owner)]) return pending;
    // City overview scenes use <city>_CITY in the map table. Once active,
    // they end the field visit without needing a field spawn scan.
    if (scene.length == 8 && [scene hasSuffix:@"_CITY"])
        return @{ @"scene": scene, @"city_map": @YES, @"scope_reason": @"city map" };
    uintptr_t root = tlr_rare_ptr(tlr_rare_ptr(b + 0x6b66db0));
    uintptr_t link = root ? tlr_rare_ptr(root + 0x28) : 0;
    uintptr_t manager = link ? tlr_rare_ptr(link + 0x28) : 0;
    TlrTable encounters, monsters, characters, union_names, character_names, party;
    if (!manager || !tlr_rare_table(manager, 0x7b, 48, &encounters) ||
        !tlr_rare_table(manager, 0x103, 208, &monsters) ||
        !tlr_rare_table(manager, 0x106, 128, &characters) ||
        !tlr_rare_table(manager, 0x23, 20, &union_names) ||
        !tlr_rare_table(manager, 0x24, 20, &character_names) ||
        !tlr_rare_table(manager, 0xea, 668, &party)) return pending;
    unsigned char party_row[668];
    if (!tlr_rare_row(party, 0, party_row)) return pending;
    int progress = tlr_s16(party_row + 6);
    uintptr_t texts = tlr_rare_ptr(link + 0x38);
    int text_count = 0;
    if (!tlr_rare_read(link + 0x40, &text_count, 4) || !texts || text_count < 1 || text_count > 200000)
        return pending;
    uintptr_t controller = tlr_field_controller(b);
    int field_ready = tlr_field_control_state(controller);
    if (field_ready < 0) return pending;
    uintptr_t pawn = controller ? tlr_rare_ptr(controller + 0x618) : 0;
    uintptr_t level = pawn ? tlr_rare_ptr(pawn + 0x20) : 0;
    uintptr_t world = level ? tlr_rare_ptr(level + 0xc0) : 0;
    unsigned char array[16];
    if (!world || !tlr_rare_read(world + 0x160, array, 16)) return pending;
    int level_count = tlr_i32(array + 8);
    if (level_count < 1 || level_count > 256) return pending;
    uintptr_t levels[256];
    if (!tlr_rare_read((uintptr_t)tlr_pointer(array), levels, level_count * 8)) return pending;
    NSMutableDictionary *found = [NSMutableDictionary dictionary];
    NSArray *tracking_targets=tlr_tracking_targets();
    NSDictionary *materials = tlr_material_snapshot();
    NSDictionary *material_configs = tlr_material_drop_configs(manager, materials);
    NSMutableDictionary *material_availability = [NSMutableDictionary dictionary];
    NSMutableSet *live_resources = [NSMutableSet set];
    NSString *area = [[scene componentsSeparatedByString:@"_"] firstObject];
    NSDictionary *hud_catalog = tlr_field_hud_catalog();
    BOOL guild_tracking = tlr_guild_tracking_enabled;
    NSArray *guild_spots = guild_tracking ? hud_catalog[@"guildSpots"][area] : nil;
    NSArray *rare_spots = hud_catalog[@"rares"][area];
    NSMutableArray *travel_monsters = travel ? [NSMutableArray array] : nil;
    NSMutableDictionary *by_config=[NSMutableDictionary dictionary], *tracking_found=[NSMutableDictionary dictionary];
    NSMutableArray *tracking_markers=[NSMutableArray array];
    BOOL tracking_complete=YES,tracking_scope_complete=NO;
    for (NSDictionary *target in tracking_targets) for (NSNumber *config in target[@"configs"]) {
        NSMutableArray *keys=by_config[config];
        if (!keys) by_config[config]=keys=[NSMutableArray array];
        [keys addObject:target[@"key"]];
    }
    NSMutableArray *markers = [NSMutableArray array];
    NSMutableDictionary *live_gathering = [NSMutableDictionary dictionary];
    NSMutableSet *hud_spawned = [NSMutableSet set];
    NSMutableSet *seen_actors = [NSMutableSet set];
    BOOL has_enemies = NO, complete = YES;
    int enemy_count = 0;
    for (int l = 0; l < level_count; l++) {
        if (!levels[l] || !tlr_rare_read(levels[l] + 0xa0, array, 16)) { complete = NO; continue; }
        NSString *resource = tlr_map_package(base, (const uint8_t *)levels[l]).uppercaseString;
        if ((materials.count || guild_spots.count) && resource.length) [live_resources addObject:resource];
        int actor_count = tlr_i32(array + 8);
        if (actor_count < 0 || actor_count > 20000) { complete = NO; continue; }
        if (!actor_count) continue;
        NSMutableData *actors = [NSMutableData dataWithLength:actor_count * 8];
        if (!tlr_rare_read((uintptr_t)tlr_pointer(array), actors.mutableBytes, actors.length)) { complete = NO; continue; }
        const uintptr_t *pointers = actors.bytes;
        for (int a = 0; a < actor_count; a++) {
            uintptr_t actor = pointers[a], vtable = actor ? tlr_rare_ptr(actor) : 0;
            if (vtable == b + 0x680cd58)
                tlr_live_limited_gather_actor(owner, actor, resource, live_gathering);
            if (vtable != b + 0x680d850) continue; // native APlanPawnFieldEnemy
            if ([seen_actors containsObject:@(actor)]) continue;
            [seen_actors addObject:@(actor)];
            unsigned char data[0x910];
            if (!tlr_rare_read(actor, data, sizeof(data))) { complete = NO; continue; }
            int encounter_id = tlr_i32(data + 0x850);
            if (encounter_id < 0) continue;
            // Old-world actors can survive briefly while the destination scene
            // is already set (including WLD_WRLD). Never count them there.
            NSString *resource = tlr_rare_fstring(actor + 0x7a8);
            NSString *map = resource.lastPathComponent.uppercaseString;
            NSRange suffix = [map rangeOfString:@"_MP" options:NSBackwardsSearch];
            NSString *actor_scene = suffix.location != NSNotFound && suffix.location + 4 == map.length ?
                [map substringToIndex:suffix.location] : map;
            if (!map.length) { complete = NO; continue; }
            if (![actor_scene isEqualToString:scene]) continue;
            has_enemies = YES;
            uint32_t flags = (uint32_t)tlr_i32(data + 0x7a0);
            // Actor +0x80 bit 0 is bHidden and can be set for live actors
            // while the map is open. bActorIsBeingDestroyed is +0x84 bit 1.
            // Visibility/suspension must not erase active or latent encounters.
            if ((data[0x84] & 2) || (flags & 0x00400000)) continue;
            BOOL active = (flags & 0x10000000) != 0;
            if (active) enemy_count++;
            unsigned char enc[48], monster[208], character[128], name_row[20];
            if (!tlr_rare_row(encounters, encounter_id, enc)) { complete = NO; continue; }
            int choice = 0;
            if (enc[0x25] && progress >= enc[0x25] && tlr_s16(enc + 0x26) != -1) choice = 12;
            else if (enc[0x1f] && progress >= enc[0x1f] && tlr_s16(enc + 0x20) != -1) choice = 6;
            int monster_id = tlr_s16(enc + 0x1a + choice);
            if (!tlr_rare_row(monsters, monster_id, monster)) { complete = NO; continue; }
            BOOL tracking_valid=YES;
            int member_count;
            NSArray *tracked=tlr_tracking_encounter(encounter_id,progress,encounters,by_config,&tracking_valid,&member_count);
            if (!tracking_valid) tracking_complete=NO;
            BOOL material_valid = YES;
            NSArray *drops = tlr_tracking_encounter(encounter_id, progress, encounters, material_configs, &material_valid, NULL);
            BOOL rare=monster[4]==1;
            if (!rare && !tracked.count && !drops.count) continue;
            if (!active) {
                int latent = tlr_rare_latent(b, actor, data);
                if (latent < 0) { complete = NO; continue; }
                if (!latent) continue;
                if (rare || tracked.count) enemy_count++;
            }
            if (material_valid)
                for (NSString *item in drops) material_availability[item] = @(TLR_MATERIAL_SOURCE_LOCAL_DROP);
            if (!rare && !tracked.count) continue;
            int name_id = tlr_s16(enc + 0x10);
            TlrTable names = union_names;
            if (name_id < 0) {
                if (!tlr_rare_row(characters, tlr_s16(monster), character)) { complete = NO; continue; }
                name_id = tlr_s16(character); names = character_names;
            }
            if (!tlr_rare_row(names, name_id, name_row)) { complete = NO; continue; }
            NSString *name = tlr_rare_text(texts, text_count, tlr_i32(name_row));
            if ((!name.length && rare) || !map.length) { complete = NO; continue; }
            uintptr_t component = (uintptr_t)tlr_pointer(data + 0x158), current_vtable = 0;
            float xyz[3];
            if (!component || !tlr_rare_read(component + 0x190, xyz, sizeof(xyz)) ||
                !isfinite(xyz[0]) || !isfinite(xyz[1]) || !isfinite(xyz[2]) ||
                !tlr_rare_read(actor, &current_vtable, 8) || current_vtable != b + 0x680d850) {
                complete = NO; continue;
            }
            int dummy = tlr_i32(data + 0x79c);
            BOOL one_time = rare && tlr_rare_once_at(scene, map, dummy, encounter_id, monster_id);
            if (tracked.count) {
                tlr_tracking_found(tracking_found,tracked,map,one_time ? by_config[@(monster_id)] : nil);
                for (NSString *target in tracked) [tracking_markers addObject:@{@"target":target,@"name":tlr_tracking_target_catalog()[target][@"name"],@"mapResource":map,@"scene":scene,
                    @"x":@(xyz[0]),@"y":@(xyz[1]),@"z":@(xyz[2]),@"id":@(dummy),@"rare":@(rare),@"oneTime":@(one_time),
                    @"memberCount":@(member_count)}];
            }
            if (!rare && (!travel || !tracked.count)) continue;
            NSString *spawn = tlr_field_hud_spawn_key(scene, map, dummy, encounter_id, monster_id, choice / 6);
            NSDictionary *point = @{ @"name": name ?: @"", @"mapResource": map, @"scene": scene,
                @"x": @(xyz[0]), @"y": @(xyz[1]), @"z": @(xyz[2]),
                @"id": @(dummy), @"encounter": @(encounter_id), @"latent": @(!active), @"oneTime":@(one_time) };
            if (travel) {
                NSMutableDictionary *destination = [point mutableCopy];
                destination[@"spawn"] = spawn;
                if (rare) [travel_monsters addObject:destination];
                if (tracking_valid) tlr_travel_add_tracked_points(travel_monsters, destination, tracked);
            }
            if (!rare) continue;
            [hud_spawned addObject:spawn];
            [markers addObject:point];
            tlr_rare_found(found, map, name, one_time);
        }
    }
    // Other submaps are selected by the same cooked spawn-condition tables
    // that the game's loader consumes. An unsupported VM variable cancels
    // aggregation instead of treating the unvisited map as empty.
    BOOL aggregate = NO;
    NSString *scope_reason=@"table header or incomplete field";
    NSUInteger map_count = 1;
    NSString *current_map = scene;
    NSDictionary *hud_gather = hud_catalog[@"gathering"][area];
    NSDictionary *hud_mounts = nil;
    TlrRareRawTable map_list, map_defs, placements;
    TlrTable map_names;
    if (complete && (has_enemies || tracking_targets.count || materials.count || hud_gather.count ||
        rare_spots.count || guild_spots.count) && tlr_rare_raw_table(owner + 0xa78, 0x18, 0x60, &map_list) &&
        tlr_rare_raw_table(owner + 0x5f8, 0x17, 0x50, &map_defs) &&
        tlr_rare_raw_table(owner + 0xa10, 0x1e, 0x50, &placements) &&
        tlr_rare_table(manager, 0x31, 20, &map_names)) {
        NSMutableDictionary *maps = [NSMutableDictionary dictionary];
        NSMutableSet *mounted_resources=[NSMutableSet set];
        NSMutableSet *current_resources = [NSMutableSet set];
        NSMutableDictionary *mounted_by_scene = [NSMutableDictionary dictionary];
        BOOL all_valid = YES, contains_current = NO;
        scope_reason=@"current logical map absent";
        const unsigned char *list_rows = map_list.rows.bytes, *def_rows = map_defs.rows.bytes;
        for (int i = 0; i < map_list.count; i++) {
            const unsigned char *row = list_rows + i * map_list.stride;
            if (row[8] != 1) continue;
            BOOL valid = YES;
            BOOL selected = tlr_rare_condition(map_list, (uint32_t)tlr_i32(row + 0xc), owner, &valid);
            if (!valid) { scope_reason=@"unsupported spawn condition";all_valid = NO; break; }
            if (!selected) continue;
            NSString *resource = tlr_rare_raw_map_key(map_list, (uint32_t)tlr_i32(row + 4));
            if (!resource.length || ![resource hasPrefix:[area stringByAppendingString:@"_"]]) {
                scope_reason=@"logical map resource mismatch";all_valid = NO; break;
            }
            NSString *localized = nil;
            for (int j = 0; j < map_defs.count; j++) {
                const unsigned char *def = def_rows + j * map_defs.stride;
                if (![resource isEqualToString:tlr_rare_raw_map_key(map_defs, (uint32_t)tlr_i32(def))]) continue;
                unsigned char name_row[20];
                if (tlr_i32(def+4)<0) localized=tlr_tracking_map_name(resource);
                else if (tlr_rare_row(map_names, tlr_i32(def + 4), name_row))
                    localized = tlr_rare_text(texts, text_count, tlr_i32(name_row));
                break;
            }
            if (!localized.length) {scope_reason=@"map localization missing"; all_valid = NO; break; }
            NSMutableSet *resources = [NSMutableSet set];
            for (int off=20;off<80;off+=8) {
                int32_t offset=tlr_i32(row+off);
                if (offset<0) continue;
                NSString *mounted=tlr_rare_raw_map_key(map_list,(uint32_t)offset);
                BOOL enabled=tlr_rare_condition(map_list,(uint32_t)tlr_i32(row+off+4),owner,&valid);
                if (!valid || !mounted.length) {scope_reason=@"resource mount condition";all_valid=NO;break;}
                if (enabled) {
                    [mounted_resources addObject:mounted];
                    [resources addObject:mounted];
                    if ([resource isEqualToString:scene]) [current_resources addObject:mounted];
                }
            }
            if (!all_valid) break;
            mounted_by_scene[resource] = resources;
            maps[resource] = localized;
            if ([resource isEqualToString:scene]) contains_current = YES;
        }
        if (all_valid && contains_current && maps.count) {
            hud_mounts = mounted_by_scene;
            NSMutableDictionary *others = [NSMutableDictionary dictionary];
            NSMutableDictionary *other_materials = [NSMutableDictionary dictionary];
            NSMutableSet *other_hud_spawns = [NSMutableSet set];
            NSMutableArray *other_travel_monsters = travel ? [NSMutableArray array] : nil;
            const unsigned char *rows = placements.rows.bytes;
            for (int i = 0; i < placements.count; i++) {
                const unsigned char *row = rows + i * placements.stride;
                NSString *resource = tlr_rare_raw_map_key(placements, (uint32_t)tlr_i32(row));
                NSRange marker = [resource rangeOfString:@"_MP" options:NSBackwardsSearch];
                if (!resource || marker.location == NSNotFound || marker.location + 4 != resource.length ||
                    [resource characterAtIndex:resource.length - 1] < '0' ||
                    [resource characterAtIndex:resource.length - 1] > '9') continue;
                NSString *submap = [resource substringToIndex:marker.location];
                NSString *localized = maps[submap];
                if (!localized || [submap isEqualToString:scene]) continue;
                if (![mounted_resources containsObject:resource]) continue;
                int encounter_id = tlr_i32(row + 0x10);
                if (encounter_id == -1) continue;
                BOOL valid = YES;
                NSArray *tracked=tlr_tracking_encounter(encounter_id,progress,encounters,by_config,&valid,NULL);
                if (!valid) {tracking_complete=NO;continue;}
                int rare_config = -1, rare_stage = 0;
                NSString *name = tlr_rare_encounter_name(encounter_id, progress, encounters, monsters,
                    characters, union_names, character_names, texts, text_count, &rare_config, &rare_stage, &valid);
                if (!valid) { scope_reason=@"unsupported spawn condition";all_valid = NO; break; }
                BOOL material_valid = YES;
                NSArray *drops = tlr_tracking_encounter(encounter_id, progress, encounters, material_configs, &material_valid, NULL);
                if (!name && !tracked.count && !drops.count) continue;
                BOOL selected = tlr_rare_condition(placements, (uint32_t)tlr_i32(row + 4), owner, &valid);
                if (!valid) { scope_reason=@"unsupported spawn condition";all_valid = NO; break; }
                if (!selected) continue;
                if (material_valid) for (NSString *item in drops) other_materials[item] = @(TLR_MATERIAL_SOURCE_OTHER_MAP);
                BOOL one_time = name && tlr_rare_once_at(submap, resource, tlr_i32(row+8), encounter_id, rare_config);
                if (tracked.count) tlr_tracking_found(tracking_found,tracked,resource,one_time ? by_config[@(rare_config)] : nil);
                if (name) tlr_rare_found(others, localized, name, one_time);
                if (name || (travel && tracked.count)) {
                    NSString *spawn = tlr_field_hud_spawn_key(submap, resource,
                        tlr_i32(row + 8), encounter_id, name ? rare_config : -1, name ? rare_stage : 0);
                    if (name) [other_hud_spawns addObject:spawn];
                    if (travel) {
                        NSDictionary *point = @{@"name":name ?: @"", @"scene":submap, @"spawn":spawn,
                            @"mapResource":resource, @"id":@(tlr_i32(row + 8)), @"encounter":@(encounter_id),
                            @"oneTime":@(one_time)};
                        if (name) [other_travel_monsters addObject:point];
                        tlr_travel_add_tracked_points(other_travel_monsters, point, tracked);
                    }
                }
            }
            if (all_valid) {
                [hud_spawned unionSet:other_hud_spawns];
                if (travel) [travel_monsters addObjectsFromArray:other_travel_monsters];
                for (NSString *item in other_materials)
                    if (!material_availability[item]) material_availability[item] = other_materials[item];
                NSMutableDictionary *renamed = [NSMutableDictionary dictionary];
                for (NSMutableDictionary *item in found.allValues) {
                    NSString *resource = item[@"map"];
                    NSRange marker = [resource rangeOfString:@"_MP" options:NSBackwardsSearch];
                    NSString *submap = marker.location == NSNotFound ? resource : [resource substringToIndex:marker.location];
                    if (maps[submap]) item[@"map"] = maps[submap];
                    renamed[[NSString stringWithFormat:@"%@/%@", item[@"map"], item[@"name"]]] = item;
                }
                [renamed addEntriesFromDictionary:others];
                found = renamed; aggregate = YES;
                map_count = maps.count;
                tracking_scope_complete=tracking_complete;
                for (NSMutableDictionary *item in tracking_found.allValues) {
                    NSString *resource=item[@"map"];NSRange mp=[resource rangeOfString:@"_MP" options:NSBackwardsSearch];
                    NSString *logical=mp.location==NSNotFound ? resource : [resource substringToIndex:mp.location];
                    if (maps[logical]) item[@"map"]=maps[logical];
                }
                current_map = maps[scene] ?: scene;scope_reason=@"confirmed";
            }
            // A selected current resource must also be mounted in the live
            // field before it can turn a material green.
            NSMutableSet *available_resources = [mounted_resources mutableCopy];
            for (NSString *resource in current_resources)
                if (![live_resources containsObject:resource]) [available_resources removeObject:resource];
            tlr_material_gather_availability(owner, materials, available_resources, current_resources, material_availability);
        }
    }
    NSMutableArray *ordered = [NSMutableArray array];
    for (NSString *key in [found.allKeys sortedArrayUsingSelector:@selector(compare:)])
        [ordered addObject:found[key]];
    uint8_t defeat_flags[256];
    // The spawn VM uses the same packed group-8 bits for nm_dead predicates.
    BOOL read_defeats = rare_spots.count &&
        tlr_rare_read(owner + 0x4b80 + 8 * 0x100, defeat_flags, sizeof(defeat_flags));
    if (travel_monsters.count) {
        NSMutableSet *defeated = [NSMutableSet set];
        for (NSArray *point in rare_spots) {
            int flag = [point[4] intValue];
            if (flag >= 0 && (!read_defeats || tlr_field_hud_defeat_bit(defeat_flags, flag)))
                [defeated addObject:point[0]];
        }
        [travel_monsters filterUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSDictionary *point, NSDictionary *bindings) {
            return ![defeated containsObject:point[@"spawn"]];
        }]];
    }
    NSDictionary *guild = guild_tracking && complete && (guild_spots.count || rare_spots.count)
        ? tlr_field_guild_progress(owner, manager) : nil;
    NSArray *hud_rares = tlr_field_hud_rare_rows(rare_spots, hud_catalog[@"drops"],
        hud_spawned, read_defeats ? defeat_flags : NULL, scene, hud_catalog[@"guildTypes"], guild);
    NSArray *hud_guild = tlr_field_hud_guild_rows(guild_spots, guild, hud_catalog[@"guildMaterials"],
        scene, hud_mounts, live_resources);
    NSArray *hud_gathering = tlr_field_hud_gather_snapshot(owner, scene, hud_gather, hud_mounts);
    return @{ @"scene": scene, @"ready": @(complete && has_enemies && field_ready),
              @"field_ready": @(field_ready), @"markers_ready": @(complete),
              @"has_enemies": @(has_enemies), @"enemy_count": @(enemy_count),
              @"aggregate": @(aggregate), @"map_count": @(map_count), @"current_map": current_map,
              @"rares": ordered, @"markers": markers,
              @"travelMonsters": travel_monsters ?: @[],
              @"materialNeeds": materials ?: @{}, @"materialAvailability": material_availability,
              @"hudRares": hud_rares, @"hudGathering": hud_gathering, @"hudGuild": hud_guild,
              @"hudMaps": hud_catalog[@"maps"][area] ?: @{},
              @"liveLimitedGathering": live_gathering, @"gatherOwner": @(owner),
              @"hudEpoch": @(hud_epoch),
              @"scope_reason":scope_reason,@"tracking":tracking_found.allValues,@"tracking_markers":tracking_markers,
              @"tracking_complete":@(complete && tracking_complete),@"tracking_scope_complete":@(tracking_scope_complete) };
}
