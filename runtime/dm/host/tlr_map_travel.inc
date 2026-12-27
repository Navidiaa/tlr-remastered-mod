#include "tlr_map_travel_data.h"

// The front ends receive immutable rows. Only the game thread reads native
// state or submits a transition.
static _Atomic bool tlr_travel_requested;
static pthread_mutex_t tlr_travel_lock = PTHREAD_MUTEX_INITIALIZER;
static NSDictionary *tlr_travel_selected;
static uint64_t tlr_travel_generation;
static NSString *tlr_travel_source;
static uint64_t tlr_travel_epoch;
static NSDictionary *tlr_travel_pending_monster;
static uint64_t tlr_travel_monster_deadline, tlr_travel_monster_next_scan;
static NSString *const tlr_travel_rare_group = @"稀有怪";
static NSString *const tlr_travel_tracked_group = @"追踪怪物";
static NSString *const tlr_travel_city_group = @"城市";
static void front_travel_list(NSArray<NSDictionary *> *rows, NSString *current_region);
enum { TLR_TRAVEL_FROM_HERE = 1, TLR_TRAVEL_EXIT = 2 };

static void tlr_travel_open(void) {
    atomic_store(&tlr_travel_requested, true);
}

static void tlr_travel_select(NSDictionary *row) {
    if (![row[@"enabled"] boolValue]) return;
    pthread_mutex_lock(&tlr_travel_lock);
    tlr_travel_selected = row;
    pthread_mutex_unlock(&tlr_travel_lock);
}

static NSArray<NSDictionary *> *tlr_travel_filter(NSArray<NSDictionary *> *rows, NSString *text) {
    NSString *query = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!query.length) return rows;
    NSMutableArray *matched = [NSMutableArray array];
    for (NSDictionary *row in rows)
        if ([row[@"title"] localizedCaseInsensitiveContainsString:query] ||
            [row[@"detail"] localizedCaseInsensitiveContainsString:query] ||
            [row[@"scene"] localizedCaseInsensitiveContainsString:query])
            [matched addObject:row];
    return matched;
}

static NSDictionary<NSString *, NSArray<NSDictionary *> *> *tlr_travel_by_region(
    NSArray<NSDictionary *> *rows, NSString *current_region) {
    NSMutableDictionary<NSString *, NSMutableArray<NSDictionary *> *> *groups = [NSMutableDictionary dictionary];
    for (NSDictionary *row in rows) {
        NSString *region = row[@"region"];
        if (!groups[region]) groups[region] = [NSMutableArray array];
        [groups[region] addObject:row];
        if ([row[@"priority"] intValue] == TLR_TRAVEL_FROM_HERE && current_region.length &&
            ![region isEqualToString:current_region]) {
            if (!groups[current_region]) groups[current_region] = [NSMutableArray array];
            [groups[current_region] addObject:row];
        }
    }
    if (!groups[tlr_travel_rare_group]) groups[tlr_travel_rare_group] = [NSMutableArray array];
    if (!groups[tlr_travel_tracked_group]) groups[tlr_travel_tracked_group] = [NSMutableArray array];
    if (!groups[tlr_travel_city_group]) groups[tlr_travel_city_group] = [NSMutableArray array];
    return groups;
}

static NSArray<NSString *> *tlr_travel_regions(NSDictionary *groups, NSString *current_region) {
    NSMutableArray *regions = [[groups.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)] mutableCopy];
    [regions removeObject:tlr_travel_rare_group];
    [regions removeObject:tlr_travel_city_group];
    [regions removeObject:tlr_travel_tracked_group];
    [regions insertObject:tlr_travel_rare_group atIndex:0];
    [regions insertObject:tlr_travel_tracked_group atIndex:1];
    [regions insertObject:tlr_travel_city_group atIndex:2];
    if (current_region && groups[current_region]) {
        [regions removeObject:current_region];
        [regions insertObject:current_region atIndex:0];
    }
    return regions;
}

static NSString *tlr_travel_pick_region(NSDictionary *groups, NSArray<NSString *> *regions,
                                        NSString *preferred, NSString *current_region) {
    if (preferred && [groups[preferred] count]) return preferred;
    if (current_region && [groups[current_region] count]) return current_region;
    for (NSString *region in regions)
        for (NSDictionary *row in groups[region])
            if ([row[@"enabled"] boolValue]) return region;
    for (NSString *region in regions)
        if ([groups[region] count]) return region;
    if (preferred && [regions containsObject:preferred]) return preferred;
    return regions.firstObject;
}

static NSString *tlr_travel_map_title(NSDictionary *row, NSString *region) {
    return [row[@"region"] isEqualToString:region] ? row[@"map"] : row[@"title"];
}

static NSArray<NSDictionary *> *tlr_travel_maps(NSArray<NSDictionary *> *rows, NSString *region) {
    if ([region isEqualToString:tlr_travel_rare_group]) {
        return rows.count ? rows : @[@{@"map":@"暂无可跳转的稀有怪", @"region":region,
                                      @"detail":@"仅显示当前区域已刷新的稀有怪", @"status":@""}];
    }
    if ([region isEqualToString:tlr_travel_tracked_group])
        return rows.count ? rows : @[@{@"map":@"暂无可跳转的追踪怪物", @"region":region,
                                      @"detail":@"显示当前区域及可达子地图已刷新的追踪目标", @"status":@""}];
    if ([region isEqualToString:tlr_travel_city_group] && !rows.count)
        return @[@{@"map":@"暂无匹配的城市入口", @"region":region}];
    NSMutableDictionary<NSString *, NSMutableArray<NSDictionary *> *> *groups = [NSMutableDictionary dictionary];
    NSMutableArray<NSString *> *order = [NSMutableArray array];
    for (NSDictionary *row in rows) {
        NSString *label = tlr_travel_map_title(row, region);
        if (!groups[label]) {
            groups[label] = [NSMutableArray array];
            [order addObject:label];
        }
        [groups[label] addObject:row];
    }
    NSMutableArray *maps = [NSMutableArray arrayWithCapacity:order.count];
    for (NSString *label in order) {
        NSArray *entrances = groups[label];
        [maps addObject:entrances.count == 1 && ![region isEqual:tlr_travel_city_group] ? entrances.firstObject :
            @{@"map":label, @"region":region, @"entrances":[entrances copy],
              @"priority":entrances.firstObject[@"priority"] ?: @0}];
    }
    return maps;
}

static NSDictionary *tlr_travel_catalog(void) {
    static NSDictionary *catalog;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSData *json = [NSData dataWithBytesNoCopy:(void *)tlr_travel_json
            length:sizeof tlr_travel_json - 1 freeWhenDone:NO];
        catalog = [NSJSONSerialization JSONObjectWithData:json options:0 error:NULL];
    });
    return catalog;
}

static NSSet<NSString *> *tlr_travel_menu_entries(uintptr_t base) {
    // Live table built by the native world/city selection manager. The same
    // records are serialized to SAVE v1; request handling uses current memory.
    uintptr_t state = tlr_rare_ptr(base + 0x7429170);
    uint8_t rows[256][0x8c];
    uint32_t count;
    if (!state || !tlr_rare_read(state + 0x384, &count, sizeof count) ||
        count == 0 || count > 256 || !tlr_rare_read(state + 0x388, rows, count * sizeof rows[0]))
        return nil;
    NSMutableSet *enabled = [NSMutableSet setWithCapacity:count];
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t mode = (uint32_t)tlr_i32(rows[i] + 0x80);
        uint32_t variant = (uint32_t)tlr_i32(rows[i] + 0x84);
        uint32_t flags = (uint32_t)tlr_i32(rows[i] + 0x88);
        // A nonzero variant can start a battle or event instead of the normal
        // arrival. Wait for the original option to return to regular travel.
        if ((mode != 1 && mode != 2) || variant || !(flags & 1) || flags > 3) continue;
        uint16_t label_bytes[64];
        memcpy(label_bytes, rows[i], sizeof label_bytes);
        NSUInteger length = 0;
        while (length < 64 && label_bytes[length]) ++length;
        if (!length || length == 64) continue;
        NSString *label = [NSString stringWithCharacters:label_bytes length:length];
        if ([label hasPrefix:@"wm_loca_label_"] || [label hasPrefix:@"cm_zone_label_"]) [enabled addObject:label];
    }
    return enabled;
}

static NSArray<NSNumber *> *tlr_travel_read_conditions(NSArray<NSString *> *programs, uintptr_t owner) {
    NSMutableArray *results = [NSMutableArray arrayWithCapacity:programs.count];
    for (NSString *code in programs) {
        unsigned char bytes[2048];
        NSUInteger length = code.length / 2;
        if (!code.length) {
            [results addObject:@YES];
            continue;
        }
        if (length < 8 || length > sizeof bytes || code.length != length * 2) {
            [results addObject:@NO];
            continue;
        }
        for (NSUInteger i = 0; i < length; ++i) {
            unichar high = [code characterAtIndex:i * 2], low = [code characterAtIndex:i * 2 + 1];
            bytes[i] = ((high >= 'a' ? high - 'a' + 10 : high - '0') << 4) |
                       (low >= 'a' ? low - 'a' + 10 : low - '0');
        }
        TlrRareVm vm = {.owner = owner, .first = (uintptr_t)bytes, .end = (uintptr_t)bytes + length,
                        .budget = 1024, .valid = YES};
        bool pass = tlr_rare_vm(&vm, 0, 0) != 0;
        [results addObject:@(pass && vm.valid)];
    }
    return results;
}

static bool tlr_travel_mounted(NSArray<NSArray<NSNumber *> *> *alternatives, NSArray<NSNumber *> *results) {
    for (NSArray<NSNumber *> *conditions in alternatives) {
        bool mounted = true;
        for (NSNumber *condition in conditions) {
            if ([results[condition.unsignedIntegerValue] boolValue]) continue;
            mounted = false;
            break;
        }
        if (mounted) return true;
    }
    return false;
}

static NSArray<NSNumber *> *tlr_travel_landing(NSArray *anchors, NSArray<NSNumber *> *results) {
    NSArray *landing = nil;
    for (NSArray *anchor in anchors) {
        if (!tlr_travel_mounted(anchor[1], results)) continue;
        if (anchor[0] == NSNull.null || (landing && ![landing isEqual:anchor[0]])) return nil;
        landing = anchor[0];
    }
    return landing;
}

static bool tlr_travel_scene_open(NSArray *entry, NSArray<NSNumber *> *results,
                                 const uint8_t door_flags[256], int story) {
    if (!entry || story < [entry[5] intValue] || story > [entry[6] intValue]) return false;
    int door = [entry[4] intValue];
    if (door >= 0 && !(door_flags[door & ~3] & (1u << (door & 3)))) return false;
    for (NSNumber *condition in entry[3])
        if (results[condition.unsignedIntegerValue].boolValue) return true;
    return false;
}

static NSDictionary *tlr_travel_row(NSDictionary *scenes, NSString *scene, NSString *detail,
                                    int position, NSString *status, bool enabled) {
    NSArray *info = scenes[scene];
    NSString *title = [info[0] isEqual:info[1]] ? info[0] :
        [NSString stringWithFormat:@"%@  \u00b7  %@", info[0], info[1]];
    return @{@"title":title, @"region":info[0], @"map":info[1], @"detail":detail, @"scene":scene, @"position":@(position),
             @"status":status, @"enabled":@(enabled), @"generation":@(tlr_travel_generation)};
}

static NSArray *tlr_travel_city_rows(NSDictionary *catalog, NSSet *menu, NSSet *open,
                                     NSArray *conditions, int story, NSString *current) {
    NSMutableDictionary *destinations = [NSMutableDictionary dictionary];
    NSDictionary *scenes = catalog[@"scenes"];
    for (NSArray *entry in catalog[@"cityServices"]) {
        if (story < [entry[7] intValue] || story > [entry[8] intValue]) continue;
        NSString *target = entry[3], *city = catalog[@"cityNames"][entry[0]];
        NSString *district = entry[2], *name = scenes[target][1];
        NSString *parent = [@"wm_loca_label_" stringByAppendingString:entry[0]];
        BOOL here = [target isEqual:current];
        BOOL enabled = !here && [menu containsObject:parent] && [menu containsObject:entry[1]] &&
            [open containsObject:district] && [open containsObject:target] &&
            [conditions[[entry[6] unsignedIntegerValue]] boolValue] &&
            tlr_travel_mounted(entry[9], conditions) && tlr_travel_mounted(entry[10], conditions);
        if (destinations[target] && !enabled) continue;
        NSString *detail = [NSString stringWithFormat:@"%@ · %@", entry[5], name];
        destinations[target] = @{
            @"title":[NSString stringWithFormat:@"%@ · %@", city, detail], @"map":city,
            @"region":tlr_travel_city_group, @"cityService":entry[5], @"detail":detail,
            @"scene":target, @"position":entry[4], @"enabled":@(enabled),
            @"status":here ? @"已在此处" : enabled ? @"可前往" : @"进度未开放",
            @"generation":@(tlr_travel_generation),
        };
    }
    return [destinations.allValues sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult city = [a[@"map"] localizedStandardCompare:b[@"map"]];
        if (city != NSOrderedSame) return city;
        BOOL pub_a = [a[@"cityService"] isEqual:@"酒馆"], pub_b = [b[@"cityService"] isEqual:@"酒馆"];
        if (pub_a != pub_b) return pub_a ? NSOrderedAscending : NSOrderedDescending;
        return [a[@"detail"] localizedStandardCompare:b[@"detail"]];
    }];
}

static NSArray<NSDictionary *> *tlr_travel_rows(uintptr_t base, uintptr_t owner, NSString *current) {
    NSDictionary *catalog = tlr_travel_catalog(), *scenes = catalog[@"scenes"];
    NSArray<NSString *> *cities = catalog[@"cities"];
    NSSet *menu = tlr_travel_menu_entries(base);
    int32_t story;
    uint8_t doors[256];
    // Native script integer bank 0, entry 0 is main_event_progress.
    if (!menu || !tlr_rare_read(owner + 0xb80, &story, sizeof story) || story < 0 ||
        !tlr_rare_read(owner + 0x5180, doors, sizeof doors)) return nil;
    NSArray *results = tlr_travel_read_conditions(catalog[@"programs"], owner);
    NSMutableSet *open = [NSMutableSet set], *reachable = [NSMutableSet set];
    for (NSString *scene in scenes)
        if (tlr_travel_scene_open(scenes[scene], results, doors, story)) [open addObject:scene];

    NSMutableArray *rows = [NSMutableArray array], *passable = [NSMutableArray array];
    NSMutableSet *listed = [NSMutableSet set], *world_areas = [NSMutableSet set], *open_world_areas = [NSMutableSet set];
    NSMutableDictionary *world_roots = [NSMutableDictionary dictionary];
    NSString *available = @"\u53ef\u524d\u5f80", *locked = @"\u8fdb\u5ea6\u672a\u5f00\u653e";
    NSString *unverified = @"\u901a\u8def\u5f85\u786e\u8ba4";
    for (NSArray *root in catalog[@"roots"]) {
        NSString *label = root[0], *scene = root[1];
        NSString *area = scenes[scene][2];
        BOOL city = [label hasPrefix:@"cm_zone_label_"];
        NSString *parent = city ? [@"wm_loca_label_" stringByAppendingString:[label substringWithRange:NSMakeRange(14, 3)]] : nil;
        BOOL enabled = [menu containsObject:label] && (!parent || [menu containsObject:parent]) &&
                       [open containsObject:scene];
        [world_areas addObject:area];
        if (enabled) {
            [reachable addObject:scene];
            [open_world_areas addObject:area];
        }
        // City menu entries still establish access to connected field maps.
        if ([cities containsObject:area]) continue;
        [listed addObject:scene];
        NSString *detail = city ? @"\u57ce\u5e02\u5165\u53e3" : @"\u4e16\u754c\u5730\u56fe\u5165\u53e3";
        NSMutableDictionary *row = [tlr_travel_row(scenes, scene, detail, [root[2] intValue],
            enabled ? available : locked, enabled) mutableCopy];
        if (!city) world_roots[@[scene, label, root[2]]] = row;
        [rows addObject:row];
    }

    // A route must begin at an open menu entrance. A cross-area branch
    // cannot open a different area that has its own locked world marker.
    for (NSArray *edge in catalog[@"routes"]) {
        NSString *source = edge[0], *target = edge[1], *area = scenes[target][2];
        NSString *marker = edge.count > 6 ? edge[6] : nil;
        if (![edge[5] boolValue] || ![open containsObject:source] || ![open containsObject:target] ||
            (marker && ![menu containsObject:marker]) ||
            ([world_areas containsObject:area] && ![open_world_areas containsObject:area]) ||
            !tlr_travel_mounted(edge[3], results) || !tlr_travel_mounted(edge[4], results)) continue;
        [passable addObject:edge];
    }
    NSMutableDictionary *links = [NSMutableDictionary dictionary];
    for (NSArray *edge in passable) {
        NSMutableArray *targets = links[edge[0]];
        if (!targets) links[edge[0]] = targets = [NSMutableArray array];
        [targets addObject:edge[1]];
    }
    // A field the player has already entered is also an original route source,
    // for example when the game arrived through a quest or an event map jump.
    if ([open containsObject:current]) [reachable addObject:current];
    NSMutableArray *frontier = [reachable.allObjects mutableCopy];
    for (NSUInteger i = 0; i < frontier.count; ++i) {
        for (NSString *target in links[frontier[i]]) {
            if ([reachable containsObject:target]) continue;
            [reachable addObject:target];
            [frontier addObject:target];
        }
    }
    NSSet *valid_edges = [NSSet setWithArray:passable];
    NSMutableDictionary *direction_counts = [NSMutableDictionary dictionary];
    for (NSArray *edge in catalog[@"routes"]) {
        NSArray *direction = @[edge[0], edge[1]];
        direction_counts[direction] = @([direction_counts[direction] unsignedIntegerValue] + 1);
    }
    for (NSArray *edge in catalog[@"routes"]) {
        NSString *source = edge[0], *target = edge[1];
        if ([cities containsObject:scenes[target][2]]) continue;
        BOOL verified = [edge[5] boolValue] && [edge[3] count] && [edge[4] count];
        BOOL enabled = [reachable containsObject:source] && [valid_edges containsObject:edge];
        NSString *detail = [NSString stringWithFormat:@"\u4ece %@ \u65b9\u5411", scenes[source][1]];
        if ([direction_counts[@[source, target]] unsignedIntegerValue] > 1)
            detail = [detail stringByAppendingFormat:@" \u00b7 %@", edge[2]];
        NSDictionary *row = tlr_travel_row(scenes, target, detail, [edge[2] intValue],
                                          enabled ? available : verified ? locked : unverified, enabled);
        if (enabled && [source isEqualToString:current]) {
            NSMutableDictionary *direct = [row mutableCopy];
            direct[@"priority"] = @(TLR_TRAVEL_FROM_HERE);
            row = direct;
        }
        [rows addObject:row];
        [listed addObject:target];
    }
    NSMutableDictionary<NSString *, NSMutableOrderedSet<NSNumber *> *> *world_positions = [NSMutableDictionary dictionary];
    for (NSArray *entry in catalog[@"world_exits"]) {
        NSString *scene = entry[0];
        if (!world_positions[scene]) world_positions[scene] = [NSMutableOrderedSet orderedSet];
        [world_positions[scene] addObject:entry[2]];
    }
    NSMutableSet *listed_exits = [NSMutableSet set];
    for (NSArray *entry in catalog[@"world_exits"]) {
        NSString *scene = entry[0], *label = entry[1];
        NSNumber *position = entry[2];
        if (![reachable containsObject:scene] || ![menu containsObject:label] ||
            !tlr_travel_mounted(entry[3], results) || [listed_exits containsObject:@[scene, position]]) continue;
        NSMutableDictionary *root = world_roots[@[scene, label, position]];
        NSString *detail = root ? @"\u4e16\u754c\u5730\u56fe\u5165\u53e3\uff0f\u51fa\u53e3\u524d" :
                                  @"\u4e16\u754c\u5730\u56fe\u51fa\u53e3\u524d";
        NSOrderedSet *positions = world_positions[scene];
        if (positions.count > 1)
            detail = [detail stringByAppendingFormat:@" \u00b7 %lu", (unsigned long)[positions indexOfObject:position] + 1];
        if (root) root[@"detail"] = detail;
        else [rows addObject:tlr_travel_row(scenes, scene, detail, position.intValue, available, true)];
        [listed_exits addObject:@[scene, position]];
        [listed addObject:scene];
    }
    for (NSString *scene in scenes) {
        if (![listed containsObject:scene] && ![cities containsObject:scenes[scene][2]])
            [rows addObject:tlr_travel_row(scenes, scene, @"\u5730\u56fe\u5165\u53e3", 0, unverified, false)];
    }

    char world[sizeof tlr_field_exit_call.destination / sizeof(uint16_t)];
    const char *exit = tlr_field_exit_destination(current.UTF8String, world, sizeof world);
    NSString *exit_label = exit ? @(exit) : nil;
    if ([exit_label hasPrefix:@"wm_loca_label_"] && [menu containsObject:exit_label] && scenes[current]) {
        NSMutableDictionary *row = [tlr_travel_row(scenes, current,
            @"\u5f53\u524d\u5730\u56fe\u51fa\u53e3", -1, available, true) mutableCopy];
        row[@"target"] = exit_label;
        row[@"priority"] = @(TLR_TRAVEL_EXIT);
        row[@"title"] = @"\u8fd4\u56de\u4e16\u754c\u5730\u56fe";
        row[@"map"] = row[@"title"];
        [rows addObject:row];
    }
    NSDictionary *anchors = catalog[@"anchors"][current];
    for (NSUInteger i = 0; i < rows.count; ++i) {
        NSDictionary *row = rows[i];
        NSNumber *position = row[@"position"];
        if (![row[@"scene"] isEqualToString:current] || ![row[@"enabled"] boolValue] || position.intValue < 0)
            continue;
        // The native map jump ignores requests for its current scene.
        // Relocate to the same PlayerStart using the existing collision check.
        NSMutableDictionary *local = [row mutableCopy];
        NSArray *landing = tlr_travel_landing(anchors[position.stringValue], results);
        if (landing) local[@"landing"] = landing;
        else {
            local[@"enabled"] = @NO;
            local[@"status"] = @"\u843d\u70b9\u5f85\u786e\u8ba4";
        }
        rows[i] = local;
    }
    NSArray *outdoor = [rows sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult priority = [(b[@"priority"] ?: @0) compare:(a[@"priority"] ?: @0)];
        if (priority != NSOrderedSame) return priority;
        NSComparisonResult title = [a[@"title"] localizedStandardCompare:b[@"title"]];
        return title == NSOrderedSame ? [a[@"detail"] localizedStandardCompare:b[@"detail"]] : title;
    }];
    return [outdoor arrayByAddingObjectsFromArray:tlr_travel_city_rows(catalog, menu, open, results, story, current)];
}

static NSArray *tlr_travel_monster_points(uintptr_t base, NSString *scene) {
    NSDictionary *snapshot = tlr_rare_snapshot((const uint8_t *)base, true);
    if (![snapshot[@"scene"] isEqual:scene] || ![snapshot[@"field_ready"] boolValue] ||
        ![snapshot[@"markers_ready"] boolValue]) return nil;
    return snapshot[@"travelMonsters"];
}

static NSDictionary *tlr_travel_monster_entrance(NSArray<NSDictionary *> *rows, NSString *scene) {
    for (NSDictionary *row in rows)
        if ([row[@"scene"] isEqual:scene] && [row[@"enabled"] boolValue] &&
            !row[@"target"] && [row[@"position"] intValue] >= 0) return row;
    return nil;
}

// Match tracked encounters by placement and tracking key. The live actor
// resolves the configuration again after crossing into a different scene.
static NSArray *tlr_travel_point_key(NSDictionary *point) {
    if (point[@"target"])
        return @[point[@"scene"], point[@"mapResource"], point[@"id"],
                 point[@"encounter"], point[@"target"]];
    return @[point[@"spawn"]];
}

static NSArray *tlr_travel_monster_rows(uintptr_t base, NSString *scene, NSDictionary *scenes, NSArray *routes) {
    NSMutableArray *rows = [NSMutableArray array];
    NSMutableSet *listed = [NSMutableSet set];
    for (NSDictionary *point in tlr_travel_monster_points(base, scene)) {
        NSString *destination = point[@"scene"];
        NSArray *point_key = tlr_travel_point_key(point);
        NSArray *info = scenes[destination];
        bool local = [destination isEqual:scene];
        if (!info || [listed containsObject:point_key] ||
            !(local ? point[@"x"] != nil : tlr_travel_monster_entrance(routes, destination) != nil)) continue;
        [listed addObject:point_key];
        NSString *name = point[@"name"];
        if ([point[@"oneTime"] boolValue]) name = [@"! " stringByAppendingString:name];
        NSString *location = [info[0] isEqual:info[1]] ? info[0] :
            [NSString stringWithFormat:@"%@ · %@", info[0], info[1]];
        [rows addObject:@{@"title":name, @"map":name, @"region":point[@"target"] ? tlr_travel_tracked_group : tlr_travel_rare_group,
                          @"detail":location, @"scene":destination, @"pointKey":point_key, @"enabled":@YES,
                          @"status":local ? @"当前地图" : @"已刷新", @"generation":@(tlr_travel_generation)}];
    }
    return [rows sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        BOOL local_a = [a[@"scene"] isEqual:scene], local_b = [b[@"scene"] isEqual:scene];
        if (local_a != local_b) return local_a ? NSOrderedAscending : NSOrderedDescending;
        NSComparisonResult location = [a[@"detail"] localizedStandardCompare:b[@"detail"]];
        return location == NSOrderedSame ? [a[@"title"] localizedStandardCompare:b[@"title"]] : location;
    }];
}

static uintptr_t tlr_travel_monster_move(uintptr_t pawn, NSDictionary *point) {
    float xyz[] = {[point[@"x"] floatValue], [point[@"y"] floatValue], [point[@"z"] floatValue]};
    float player[3];
    uintptr_t root = tlr_rare_ptr(pawn + 0x158);
    if (!root || !tlr_rare_read(root + 0x190, player, sizeof player) ||
        !tlr_position_valid_coordinates(player) || !tlr_position_valid_coordinates(xyz)) return 0;
    // Leave room for large field enemies before the native landing collision check.
    float dx = player[0] - xyz[0], dy = player[1] - xyz[1];
    float distance = hypotf(dx, dy);
    const float stand_off = 600.0f;
    if (distance < 1.0f) xyz[0] += stand_off;
    else {
        xyz[0] += dx * stand_off / distance;
        xyz[1] += dy * stand_off / distance;
    }
    return tlr_position_move(pawn, xyz, true);
}

static void tlr_travel_cancel(void) {
    atomic_store(&tlr_travel_requested, false);
    tlr_travel_source = nil;
    tlr_travel_pending_monster = nil;
    pthread_mutex_lock(&tlr_travel_lock);
    tlr_travel_selected = nil;
    pthread_mutex_unlock(&tlr_travel_lock);
}

static uintptr_t tlr_travel_tick(uintptr_t base, bool blocked) {
    bool requested = atomic_exchange(&tlr_travel_requested, false);
    pthread_mutex_lock(&tlr_travel_lock);
    NSDictionary *choice = tlr_travel_selected;
    tlr_travel_selected = nil;
    pthread_mutex_unlock(&tlr_travel_lock);
    if ((!requested && !choice && !tlr_travel_pending_monster) || !base) return 0;

    @autoreleasepool {
        uintptr_t manager = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b69100));
        uint32_t transition;
        NSString *scene = manager ? tlr_field_map_scene(manager) : nil;
        NSDictionary *catalog = tlr_travel_catalog();
        NSArray *info = scene ? catalog[@"scenes"][scene] : nil;
        uintptr_t controller = tlr_field_controller(base);
        uintptr_t pawn = controller ? tlr_rare_ptr(controller + 0x618) : 0;
        NSString *city = scene.length == 8 ? catalog[@"cityNames"][[scene substringToIndex:3]] : nil;
        bool overview = [scene isEqualToString:@"WLD_WRLD"] || (city && tlr_position_city_overview(scene));
        bool field = info && !city;
        bool city_field = city && tlr_position_area(manager, scene);
        bool controllable = (info || city_field) && tlr_field_control_state(controller) == 1;
        if (overview) controllable = tlr_position_navigation_ready(controller);
        bool ready = !blocked && controllable &&
            manager == tlr_rare_ptr(base + 0x74284a0) &&
            tlr_rare_read(manager + 0x23c, &transition, sizeof transition) && transition == 0 &&
            tlr_rare_ptr(pawn) == base + 0x6815ee8 &&
            !tlr_field_open_windows(base);
        uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
        if (requested || choice || epoch != tlr_travel_epoch) tlr_travel_pending_monster = nil;
        if (tlr_travel_pending_monster) {
            uint64_t now = now_ns();
            NSString *target = tlr_travel_pending_monster[@"scene"];
            if (ready && [scene isEqual:target] && now >= tlr_travel_monster_next_scan &&
                now < tlr_travel_monster_deadline) {
                tlr_travel_monster_next_scan = now + UINT64_C(250000000);
                for (NSDictionary *point in tlr_travel_monster_points(base, scene)) {
                    if (![tlr_travel_point_key(point) isEqual:tlr_travel_pending_monster[@"pointKey"]] || !point[@"x"]) continue;
                    tlr_travel_pending_monster = nil;
                    uintptr_t move = tlr_travel_monster_move(pawn, point);
                    if (!move) tlr_position_message(base, @"无法定位怪物附近的落点", TLR_GOLD, "rare landing unavailable");
                    return move;
                }
            }
            if (now >= tlr_travel_monster_deadline || (ready && ![scene isEqual:target] && ![scene isEqual:tlr_travel_source])) {
                tlr_travel_pending_monster = nil;
                tlr_position_message(base, @"未找到该怪物的刷新点", TLR_GOLD, "rare arrival expired");
            }
            return 0;
        }
        if (!ready) {
            tlr_position_message(base, @"请在自由探索或地图界面使用",
                                 TLR_GOLD, "map travel needs a controllable field");
            return 0;
        }
        if (choice && (![scene isEqualToString:tlr_travel_source] || epoch != tlr_travel_epoch ||
                       [choice[@"generation"] unsignedLongLongValue] != tlr_travel_generation)) {
            tlr_position_message(base, @"\u573a\u666f\u5df2\u53d8\u66f4\uff0c\u8bf7\u91cd\u65b0\u6253\u5f00\u5730\u56fe\u8df3\u8f6c",
                                 TLR_GOLD, "map travel snapshot expired");
            return 0;
        }
        if (requested) {
            tlr_travel_source = scene;
            tlr_travel_epoch = epoch;
            ++tlr_travel_generation;
        }
        NSArray *rows = tlr_travel_rows(base, manager, scene);
        if (!rows) {
            tlr_position_message(base, @"\u65e0\u6cd5\u8bfb\u53d6\u5f53\u524d\u5730\u56fe\u7684\u5f00\u653e\u72b6\u6001",
                                 TLR_GOLD, "map travel live menu unavailable");
            return 0;
        }
        if (requested) {
            NSUInteger enabled = 0;
            for (NSDictionary *row in rows) enabled += [row[@"enabled"] boolValue];
            LOG("TLR map travel: %lu destinations (%lu available) from %s",
                (unsigned long)rows.count, (unsigned long)enabled, scene.UTF8String);
            NSArray *monsters = field ? tlr_travel_monster_rows(base, scene, catalog[@"scenes"], rows) : @[];
            front_travel_list([rows arrayByAddingObjectsFromArray:monsters], info ? info[0] : city);
            return 0;
        }
        if (choice[@"pointKey"]) {
            for (NSDictionary *point in tlr_travel_monster_points(base, scene)) {
                if (![tlr_travel_point_key(point) isEqual:choice[@"pointKey"]]) continue;
                NSString *target = point[@"scene"];
                if ([target isEqual:scene]) {
                    if (point[@"x"]) {
                        uintptr_t move = tlr_travel_monster_move(pawn, point);
                        if (move) return move;
                    }
                    break;
                }
                NSDictionary *entrance = tlr_travel_monster_entrance(rows, target);
                if (!entrance) break;
                uintptr_t jump = tlr_field_map_jump(manager, pawn, target.UTF8String, [entrance[@"position"] intValue]);
                if (!jump) break;
                tlr_travel_pending_monster = choice;
                tlr_travel_monster_deadline = now_ns() + UINT64_C(20000000000);
                tlr_travel_monster_next_scan = 0;
                return jump;
            }
            tlr_position_message(base, @"该怪物当前无法定位", TLR_GOLD, "rare travel no longer available");
            return 0;
        }
        for (NSDictionary *row in rows) {
            if (![row isEqualToDictionary:choice]) continue;
            NSString *target = row[@"target"] ?: row[@"scene"];
            int position = [row[@"position"] intValue];
            LOG("TLR map travel: %s -> %s at %d", scene.UTF8String, target.UTF8String, position);
            tlr_travel_source = nil;
            NSArray *landing = row[@"landing"];
            if (landing) {
                float xyz[] = {[landing[0] floatValue], [landing[1] floatValue], [landing[2] floatValue]};
                return tlr_position_move(pawn, xyz, true);
            }
            return tlr_field_map_jump(manager, pawn, target.UTF8String, position);
        }
        tlr_position_message(base, @"\u8be5\u901a\u8def\u5f53\u524d\u65e0\u6cd5\u8fdb\u5165",
                             TLR_GOLD, "map travel no longer open");
        return 0;
    }
}
