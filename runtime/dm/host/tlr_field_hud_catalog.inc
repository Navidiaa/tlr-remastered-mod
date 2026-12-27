#include "tlr_field_hud_data.h"

typedef NS_ENUM(NSInteger, TlrFieldRareStatus) {
    TLR_FIELD_RARE_SPAWNED, TLR_FIELD_RARE_CANDIDATE, TLR_FIELD_RARE_DEFEATED
};

static NSDictionary *tlr_field_hud_catalog(void) {
    static NSDictionary *catalog;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSData *data = [NSData dataWithBytesNoCopy:(void *)tlr_field_hud_json
            length:sizeof(tlr_field_hud_json) - 1 freeWhenDone:NO];
        catalog = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    });
    return catalog;
}

static NSString *tlr_field_hud_spawn_key(NSString *scene, NSString *resource, int dummy, int encounter, int config, int stage) {
    return [NSString stringWithFormat:@"%@:%@:%d:%d:%d:%d", scene, resource, dummy, encounter, config, stage];
}

static BOOL tlr_field_hud_defeat_bit(const uint8_t *flags, int index) {
    return flags && index >= 0 && index < 256 && ((flags[index & ~3] >> (index & 3)) & 1u);
}

static NSArray *tlr_field_hud_rare_rows(NSArray *placements, NSDictionary *drops,
        NSSet *spawned, const uint8_t *defeat_flags, NSString *scene,
        NSDictionary *guild_types, NSDictionary *guild) {
    NSMutableDictionary *groups = [NSMutableDictionary dictionary];
    for (NSArray *point in placements) {
        NSString *map = point[1], *name = point[2];
        int flag = [point[4] intValue];
        TlrFieldRareStatus status = tlr_field_hud_defeat_bit(defeat_flags, flag) ? TLR_FIELD_RARE_DEFEATED :
            [spawned containsObject:point[0]] ? TLR_FIELD_RARE_SPAWNED : TLR_FIELD_RARE_CANDIDATE;
        NSArray *key = @[map, name, point[4]];
        NSMutableDictionary *row = groups[key];
        if (!row || status < [row[@"status"] integerValue]) {
            row = [@{@"map":map, @"name":name, @"status":@(status), @"flag":@(flag), @"once":@(flag >= 0),
                     @"items":[NSMutableOrderedSet orderedSet], @"levels":[NSMutableIndexSet indexSet]} mutableCopy];
            groups[key] = row;
        }
        if (status == [row[@"status"] integerValue]) {
            NSString *config = [point[3] stringValue];
            NSMutableOrderedSet *items = row[@"items"];
            [items addObjectsFromArray:drops[config] ?: @[]];
            NSNumber *type = guild_types[config];
            if (type && guild[@"kills"][type]) row[@"guildTarget"] = @YES;
            if (type && guild[@"lockedKills"][type]) row[@"guildLockedTarget"] = @YES;
            NSUInteger level = [point[5] unsignedIntegerValue];
            if (level) [row[@"levels"] addIndex:level];
        }
    }
    return [groups.allValues sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b) {
        NSComparisonResult order = [a[@"status"] compare:b[@"status"]];
        if (order != NSOrderedSame) return order;
        BOOL local_a = [a[@"map"] isEqual:scene], local_b = [b[@"map"] isEqual:scene];
        if (local_a != local_b) return local_a ? NSOrderedAscending : NSOrderedDescending;
        order = [a[@"map"] compare:b[@"map"]];
        if (order == NSOrderedSame) order = [a[@"name"] compare:b[@"name"]];
        if (order == NSOrderedSame) order = [a[@"flag"] compare:b[@"flag"]];
        return order;
    }];
}

static NSArray *tlr_field_hud_guild_rows(NSArray *spots, NSDictionary *progress, NSDictionary *names,
        NSString *scene, NSDictionary *mounts, NSSet *live_resources) {
    NSDictionary *kills[2] = {progress[@"kills"], progress[@"lockedKills"]};
    NSDictionary *items[2] = {progress[@"items"], progress[@"lockedItems"]};
    if (!kills[0].count && !kills[1].count && !items[0].count && !items[1].count) return @[];
    NSMutableDictionary *rows = [NSMutableDictionary dictionary];
    for (NSArray *spot in spots) {
        NSString *map = spot[0], *resource = spot[1];
        BOOL local = [map isEqual:scene];
        NSSet *resources = mounts[map];
        if (mounts && ![resources containsObject:resource]) continue;
        if (!mounts && (!local || (live_resources.count && ![live_resources containsObject:resource]))) continue;
        for (int locked = 0; locked < 2; ++locked) {
            for (NSArray *monster in spot[2]) {
                NSNumber *count = kills[locked][monster[0]];
                if (count) rows[@[map, @NO, @(locked), monster[0], monster[1]]] = @[map, monster[1], count, @NO, @(locked)];
            }
            for (NSString *material in spot[3]) {
                NSNumber *count = items[locked][@(material.intValue)];
                if (count) rows[@[map, @YES, @(locked), material]] = @[map, names[material], count, @YES, @(locked)];
            }
        }
    }
    return [rows.allValues sortedArrayUsingComparator:^NSComparisonResult(NSArray *a, NSArray *b) {
        NSComparisonResult order = [a[4] compare:b[4]];
        if (order != NSOrderedSame) return order;
        BOOL local_a = [a[0] isEqual:scene], local_b = [b[0] isEqual:scene];
        if (local_a != local_b) return local_a ? NSOrderedAscending : NSOrderedDescending;
        order = [a[0] compare:b[0]];
        if (order == NSOrderedSame) order = [a[3] compare:b[3]];
        if (order == NSOrderedSame) order = [a[1] compare:b[1]];
        if (order == NSOrderedSame) order = [a[2] compare:b[2]];
        return order;
    }];
}

// One native state can control several alternative points for the same item.
static NSArray *tlr_field_hud_gather_rows(NSDictionary *sources, NSString *scene) {
    NSMutableSet *locations = [NSMutableSet set];
    for (NSArray *key in sources) {
        NSSet *maps = sources[key];
        NSString *map = [maps containsObject:scene] ? scene : [[maps allObjects] sortedArrayUsingSelector:@selector(compare:)].firstObject;
        if (map) [locations addObject:@[map, key[0]]];
    }
    return [[locations allObjects] sortedArrayUsingComparator:^NSComparisonResult(NSArray *a, NSArray *b) {
        BOOL local_a = [a[0] isEqual:scene], local_b = [b[0] isEqual:scene];
        if (local_a != local_b) return local_a ? NSOrderedAscending : NSOrderedDescending;
        NSComparisonResult order = [a[0] compare:b[0]];
        return order == NSOrderedSame ? [a[1] compare:b[1]] : order;
    }];
}
