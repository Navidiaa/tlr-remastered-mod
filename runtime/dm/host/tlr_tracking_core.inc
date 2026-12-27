#include "tlr_quest_core.inc"
// Per-save monster/material targets; all state is immutable outside the lock.
#include <pthread.h>
#include "tlr_item_sources_data.h"
#include "tlr_bestiary_catalog.inc"
#include "tlr_monster_targets_data.h"
static pthread_mutex_t tlr_tracking_lock=PTHREAD_MUTEX_INITIALIZER;
static NSArray *tlr_tracking_keys;
// Only route-owned targets are eligible for automatic removal.
static NSMutableDictionary<NSString *, NSArray<NSString *> *> *tlr_wiki_monster_materials;
static NSMutableDictionary<NSString *, NSArray<NSString *> *> *tlr_wiki_member_goals;
static NSMutableSet<NSString *> *tlr_tracking_wiki_requests;
static NSDictionary<NSNumber *, NSString *> *tlr_tracking_monster_keys;
static _Atomic uint64_t tlr_tracking_revision, tlr_tracking_load_epoch;
static NSDictionary *tlr_tracking_latest;
static NSDictionary *tlr_tracking_snapshot(void) {
    pthread_mutex_lock(&tlr_tracking_lock);NSDictionary *out=tlr_tracking_latest;
    pthread_mutex_unlock(&tlr_tracking_lock);return out;
}
static void tlr_tracking_set_snapshot(NSDictionary *snapshot) {
    pthread_mutex_lock(&tlr_tracking_lock);tlr_tracking_latest=snapshot;
    pthread_mutex_unlock(&tlr_tracking_lock);
}
static NSDictionary *tlr_item_catalog(void) {
    static NSDictionary *catalog;static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSData *data=[NSData dataWithBytes:tlr_item_sources_json length:sizeof(tlr_item_sources_json)-1];
        catalog=[NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
    });
    return catalog;
}

static NSDictionary *tlr_tracking_target_catalog(void) {
    static NSDictionary *catalog;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableDictionary *targets = [tlr_item_catalog()[@"targets"] mutableCopy] ?: [NSMutableDictionary dictionary];
        NSMutableDictionary *monster_keys = [NSMutableDictionary dictionary];
        NSData *raw = [NSData dataWithBytesNoCopy:(void *)tlr_monster_targets_json
            length:sizeof(tlr_monster_targets_json) - 1 freeWhenDone:NO];
        for (NSArray *entry in [NSJSONSerialization JSONObjectWithData:raw options:0 error:NULL]) {
            NSArray *configs = entry[1];
            NSString *key = [@"monster:" stringByAppendingString:[configs.firstObject stringValue]];
            targets[key] = @{@"key":key, @"name":entry[0], @"configs":configs};
            for (NSNumber *config in configs) monster_keys[config] = key;
        }
        for (NSDictionary *entry in tlr_bestiary_data()[@"entries"]) {
            NSString *key = entry[@"key"];
            NSArray *configs = [entry[@"configs"] valueForKey:@"id"];
            targets[key] = @{@"key":key, @"name":entry[@"name"], @"configs":configs};
            for (NSNumber *config in configs) monster_keys[config] = key;
        }
        catalog = [targets copy];
        tlr_tracking_monster_keys = [monster_keys copy];
    });
    return catalog;
}

static NSArray *tlr_tracking_targets(void) {
    NSDictionary *catalog=tlr_tracking_target_catalog();
    pthread_mutex_lock(&tlr_tracking_lock);NSArray *keys=tlr_tracking_keys ?: @[];
    NSMutableArray *out=[NSMutableArray array];
    for (NSString *key in keys) if (catalog[key]) [out addObject:catalog[key]];
    pthread_mutex_unlock(&tlr_tracking_lock);return out;
}
static BOOL tlr_tracking_contains(NSString *key) {
    pthread_mutex_lock(&tlr_tracking_lock);BOOL yes=[tlr_tracking_keys containsObject:key];
    pthread_mutex_unlock(&tlr_tracking_lock);return yes;
}
static BOOL tlr_tracking_append_locked(NSString *key) {
    if ([tlr_tracking_keys containsObject:key]) return NO;
    NSMutableArray *keys=[tlr_tracking_keys mutableCopy] ?: [NSMutableArray array];[keys addObject:key];
    tlr_tracking_keys=[keys copy];atomic_fetch_add(&tlr_tracking_revision,1);
    LOG("TLR Tracking: added %s",key.UTF8String);
    return YES;
}
static BOOL tlr_tracking_add(NSString *key) {
    if (![key isKindOfClass:NSString.class] || !tlr_tracking_target_catalog()[key]) return NO;
    pthread_mutex_lock(&tlr_tracking_lock);
    [tlr_wiki_monster_materials removeObjectForKey:key];
    BOOL added = tlr_tracking_append_locked(key);
    pthread_mutex_unlock(&tlr_tracking_lock);
    return added;
}

static void tlr_tracking_add_wiki_request(NSString *request, NSNumber *config, uint64_t epoch) {
    tlr_tracking_target_catalog();
    NSString *key = tlr_tracking_monster_keys[config];
    if (!key) return;
    pthread_mutex_lock(&tlr_tracking_lock);
    if (epoch == atomic_load(&tlr_tracking_load_epoch) && ![tlr_tracking_wiki_requests containsObject:request]) {
        [tlr_wiki_monster_materials removeObjectForKey:key];
        tlr_tracking_append_locked(key);
        if (!tlr_tracking_wiki_requests) tlr_tracking_wiki_requests = [NSMutableSet set];
        [tlr_tracking_wiki_requests addObject:request];
        LOG("TLR Tracking: wiki request %s config=%d", request.UTF8String, config.intValue);
    }
    pthread_mutex_unlock(&tlr_tracking_lock);
}
static void tlr_tracking_remove(NSString *key) {
    pthread_mutex_lock(&tlr_tracking_lock);NSMutableArray *keys=[tlr_tracking_keys mutableCopy];[keys removeObject:key];
    [tlr_wiki_monster_materials removeObjectForKey:key];
    tlr_tracking_keys=[keys copy];atomic_fetch_add(&tlr_tracking_revision,1);pthread_mutex_unlock(&tlr_tracking_lock);
    LOG("TLR Tracking: removed %s",key.UTF8String);
}
// Immutable snapshots let the renderer and native save transaction share a list.
static NSString * const tlr_material_public_source = @"public";
static NSString * const tlr_material_wiki_source = @"wiki";
static NSString * const tlr_material_member_prefix = @"member:";
static NSString * const tlr_material_recipe_prefix = @"recipe:";
enum { TLR_MATERIAL_UNIT_COUNT = 404, TLR_MATERIAL_RECIPE_LIMIT = 65536 };
static NSDictionary *tlr_material_needs;
static NSDictionary *tlr_material_snapshot(void) {
    pthread_mutex_lock(&tlr_tracking_lock);
    NSDictionary *snapshot = tlr_material_needs ?: @{};
    pthread_mutex_unlock(&tlr_tracking_lock);
    return snapshot;
}

static void tlr_tracking_clear(BOOL materials) {
    pthread_mutex_lock(&tlr_tracking_lock);
    NSUInteger count = materials ? tlr_material_needs.count : tlr_tracking_keys.count;
    if (count && materials) {
        tlr_material_needs = @{};
        [tlr_wiki_member_goals removeAllObjects];
    } else if (count) {
        tlr_tracking_keys = @[];
        [tlr_wiki_monster_materials removeAllObjects];
        atomic_fetch_add(&tlr_tracking_revision, 1);
    }
    pthread_mutex_unlock(&tlr_tracking_lock);
    if (count) LOG("TLR Tracking: cleared %lu %s", (unsigned long)count, materials ? "materials" : "monsters");
}

static int tlr_material_source_index(NSString *source, NSString *prefix, int limit) {
    if (![source hasPrefix:prefix]) return -1;
    NSString *index = [source substringFromIndex:prefix.length];
    int value = index.intValue;
    return value >= 0 && value < limit && [index isEqualToString:[@(value) stringValue]] ? value : -1;
}
static int tlr_material_goal(id value) {
    if (![value isKindOfClass:NSNumber.class]) return 0;
    long long count = [value longLongValue];
    return count > 0 && count <= INT_MAX && [value isEqual:@(count)] ? (int)count : 0;
}
static void tlr_material_update(NSDictionary *updates, NSString *remove) {
    pthread_mutex_lock(&tlr_tracking_lock);
    NSMutableDictionary *next = [tlr_material_needs mutableCopy] ?: [NSMutableDictionary dictionary];
    for (NSString *key in updates) {
        if (!tlr_item_catalog()[@"items"][key]) continue;
        NSDictionary *quantities = updates[key];
        NSMutableDictionary *goals = [next[key] mutableCopy] ?: [NSMutableDictionary dictionary];
        for (NSString *source in quantities) {
            int quantity = tlr_material_goal(quantities[source]);
            if (!quantity) continue;
            if ([tlr_wiki_member_goals[key] containsObject:source]) {
                NSMutableArray *owned = [tlr_wiki_member_goals[key] mutableCopy];
                [owned removeObject:source];
                tlr_wiki_member_goals[key] = owned.count ? [owned copy] : nil;
            }
            // A member has one request for an item. Each recipe press adds another craft.
            goals[source] = [source hasPrefix:tlr_material_member_prefix]
                ? @(quantity) : @(MIN(INT_MAX, [goals[source] longLongValue] + quantity));
        }
        if (goals.count) next[key] = [goals copy];
    }
    if (remove) {
        [tlr_wiki_member_goals removeObjectForKey:remove];
        [next removeObjectForKey:remove];
    }
    tlr_material_needs = [next copy];
    pthread_mutex_unlock(&tlr_tracking_lock);
}
static void tlr_tracking_add_wiki_batch(NSString *request, NSDictionary *items, NSArray *configs,
                                      NSDictionary *monster_materials, uint64_t epoch) {
    tlr_tracking_target_catalog();
    NSDictionary *catalog = tlr_item_catalog()[@"items"];
    pthread_mutex_lock(&tlr_tracking_lock);
    if (epoch == atomic_load(&tlr_tracking_load_epoch) && ![tlr_tracking_wiki_requests containsObject:request]) {
        NSMutableDictionary *next = [tlr_material_needs mutableCopy] ?: [NSMutableDictionary dictionary];
        if (!tlr_wiki_member_goals) tlr_wiki_member_goals = [NSMutableDictionary dictionary];
        if (!tlr_wiki_monster_materials) tlr_wiki_monster_materials = [NSMutableDictionary dictionary];
        NSMutableSet *accepted_items = [NSMutableSet set];
        for (NSString *key in items) {
            NSDictionary *incoming = items[key];
            if (!catalog[key] || ![incoming isKindOfClass:NSDictionary.class] || incoming.count > 405) continue;
            NSMutableDictionary *goals = [next[key] mutableCopy] ?: [NSMutableDictionary dictionary];
            NSMutableOrderedSet *owned = [NSMutableOrderedSet orderedSetWithArray:tlr_wiki_member_goals[key] ?: @[]];
            for (NSString *source in incoming) {
                id value = incoming[source];
                int quantity = tlr_material_goal(value);
                if (!quantity || CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID()) continue;
                if ([source isEqualToString:tlr_material_wiki_source])
                    goals[source] = @(MAX(quantity, [goals[source] intValue]));
                else if (tlr_material_source_index(source, tlr_material_member_prefix, TLR_MATERIAL_UNIT_COUNT) >= 0) {
                    if (!goals[source]) [owned addObject:source];
                    goals[source] = @(quantity);
                } else continue;
                [accepted_items addObject:key];
            }
            if (owned.count) tlr_wiki_member_goals[key] = [owned.array copy];
            if (goals.count) next[key] = [goals copy];
        }
        tlr_material_needs = [next copy];
        for (id config in configs) {
            if (![config isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)config) == CFBooleanGetTypeID()) continue;
            NSString *key = tlr_tracking_monster_keys[config];
            if (!key) continue;
            id incoming = monster_materials[[config stringValue]];
            NSMutableOrderedSet *linked = [NSMutableOrderedSet orderedSet];
            if ([incoming isKindOfClass:NSArray.class] && [incoming count] <= 256) {
                for (id item in incoming)
                    if ([accepted_items containsObject:item]) [linked addObject:item];
            }
            BOOL added = tlr_tracking_append_locked(key);
            if (!linked.count) [tlr_wiki_monster_materials removeObjectForKey:key];
            else if (added || tlr_wiki_monster_materials[key]) {
                [linked addObjectsFromArray:tlr_wiki_monster_materials[key] ?: @[]];
                tlr_wiki_monster_materials[key] = [linked.array copy];
            }
        }
        if (!tlr_tracking_wiki_requests) tlr_tracking_wiki_requests = [NSMutableSet set];
        [tlr_tracking_wiki_requests addObject:request];
        LOG("TLR Tracking: wiki batch %s items=%lu configs=%lu", request.UTF8String,
            (unsigned long)items.count, (unsigned long)configs.count);
    }
    pthread_mutex_unlock(&tlr_tracking_lock);
}

static NSDictionary *tlr_tracking_prune_wiki(NSDictionary *needs, NSDictionary *progress, uint64_t epoch) {
    pthread_mutex_lock(&tlr_tracking_lock);
    if (epoch != atomic_load(&tlr_tracking_load_epoch) ||
        needs != tlr_material_needs) {
        pthread_mutex_unlock(&tlr_tracking_lock);
        return needs;
    }
    NSMutableDictionary *remaining = nil;
    for (NSString *item in needs) {
        NSNumber *missing = progress[item][@"missing"];
        if (!missing || missing.longLongValue != 0) continue;
        NSDictionary *goals = needs[item];
        NSArray *members = tlr_wiki_member_goals[item];
        if (!goals[tlr_material_wiki_source] && !members.count) continue;
        NSMutableDictionary *updated = [goals mutableCopy];
        [updated removeObjectForKey:tlr_material_wiki_source];
        if (members.count) [updated removeObjectsForKeys:members];
        [tlr_wiki_member_goals removeObjectForKey:item];
        if (!remaining) remaining = [needs mutableCopy];
        remaining[item] = updated.count ? [updated copy] : nil;
    }
    NSMutableArray *keys = nil;
    for (NSString *key in tlr_wiki_monster_materials.allKeys) {
        NSArray *linked = tlr_wiki_monster_materials[key];
        NSMutableArray *active = [NSMutableArray arrayWithCapacity:linked.count];
        for (NSString *item in linked) {
            NSNumber *missing = progress[item][@"missing"];
            if (needs[item] && (!missing || missing.longLongValue > 0)) [active addObject:item];
        }
        if (active.count == linked.count) continue;
        tlr_wiki_monster_materials[key] = active.count ? [active copy] : nil;
        if (!active.count) {
            if (!keys) keys = [tlr_tracking_keys mutableCopy];
            [keys removeObject:key];
        }
    }
    if (keys) {
        tlr_tracking_keys = [keys copy];
        atomic_fetch_add(&tlr_tracking_revision, 1);
    }
    if (remaining) tlr_material_needs = [remaining copy];
    NSDictionary *result = tlr_material_needs;
    pthread_mutex_unlock(&tlr_tracking_lock);
    return result;
}
static NSData *tlr_tracking_export(void) {
    pthread_mutex_lock(&tlr_tracking_lock);NSArray *keys=tlr_tracking_keys ?: @[];
    NSData *data=[NSJSONSerialization dataWithJSONObject:@{@"schema":@1,@"build":@"3a8d0f8ee79cf08a48e975dbcb8de5ff",@"targets":keys,@"quests":tlr_quest_export(),@"materials":tlr_material_needs ?: @{},@"wikiRequests":tlr_tracking_wiki_requests.allObjects ?: @[],
        @"wikiMonsterMaterials":tlr_wiki_monster_materials ?: @{}, @"wikiMemberGoals":tlr_wiki_member_goals ?: @{}} options:0 error:NULL];
    pthread_mutex_unlock(&tlr_tracking_lock);return data;
}
static void tlr_tracking_import(NSData *data) {
    NSDictionary *record=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    NSArray *incoming=[record isKindOfClass:NSDictionary.class] && [record[@"schema"] isEqual:@1] &&
        [record[@"build"] isEqual:@"3a8d0f8ee79cf08a48e975dbcb8de5ff"] && [record[@"targets"] isKindOfClass:NSArray.class] ? record[@"targets"] : @[];
    tlr_quest_import([record isKindOfClass:NSDictionary.class] && [record[@"schema"] isEqual:@1] && [record[@"build"] isEqual:@"3a8d0f8ee79cf08a48e975dbcb8de5ff"] ? record[@"quests"] : nil);
    NSMutableOrderedSet *valid=[NSMutableOrderedSet orderedSet];NSDictionary *catalog=tlr_tracking_target_catalog();
    if (incoming.count<=4096) for (id key in incoming)
        if ([key isKindOfClass:NSString.class] && [key length]<256 && catalog[key]) [valid addObject:key];
    NSMutableDictionary *materials = [NSMutableDictionary dictionary];
    if ([record isKindOfClass:NSDictionary.class] && [record[@"schema"] isEqual:@1] &&
        [record[@"build"] isEqual:@"3a8d0f8ee79cf08a48e975dbcb8de5ff"] &&
        [record[@"materials"] isKindOfClass:NSDictionary.class]) {
        for (NSString *key in record[@"materials"]) {
            if (!tlr_item_catalog()[@"items"][key]) continue;
            id saved = record[@"materials"][key];
            int legacy = tlr_material_goal(saved);
            if (legacy) materials[key] = @{tlr_material_public_source:@(legacy)};
            if (![saved isKindOfClass:NSDictionary.class]) continue;
            NSMutableDictionary *goals = [NSMutableDictionary dictionary];
            for (NSString *source in saved) {
                int quantity = tlr_material_goal(saved[source]);
                if (!quantity) continue;
                if ([source isEqualToString:tlr_material_public_source] || [source isEqualToString:tlr_material_wiki_source] ||
                    tlr_material_source_index(source, tlr_material_member_prefix, TLR_MATERIAL_UNIT_COUNT) >= 0 ||
                    tlr_material_source_index(source, tlr_material_recipe_prefix, TLR_MATERIAL_RECIPE_LIMIT) >= 0)
                    goals[source] = @(quantity);
            }
            if (goals.count) materials[key] = [goals copy];
        }
    }
    NSMutableSet<NSString *> *requests = [NSMutableSet set];
    if ([record isKindOfClass:NSDictionary.class] && [record[@"schema"] isEqual:@1] &&
        [record[@"build"] isEqual:@"3a8d0f8ee79cf08a48e975dbcb8de5ff"] &&
        [record[@"wikiRequests"] isKindOfClass:NSArray.class] && [record[@"wikiRequests"] count] <= 256) {
        for (id request in record[@"wikiRequests"])
            if ([request isKindOfClass:NSString.class] && [[NSUUID alloc] initWithUUIDString:request])
                [requests addObject:request];
    }
    NSMutableDictionary *monster_materials = [NSMutableDictionary dictionary];
    NSMutableDictionary *member_goals = [NSMutableDictionary dictionary];
    if ([record isKindOfClass:NSDictionary.class] && [record[@"schema"] isEqual:@1] &&
        [record[@"build"] isEqual:@"3a8d0f8ee79cf08a48e975dbcb8de5ff"]) {
        NSDictionary *links = record[@"wikiMonsterMaterials"];
        if ([links isKindOfClass:NSDictionary.class]) for (NSString *key in valid) {
            id saved = links[key];
            if (![saved isKindOfClass:NSArray.class]) continue;
            NSMutableOrderedSet *items = [NSMutableOrderedSet orderedSet];
            for (id item in saved)
                if ([item isKindOfClass:NSString.class] && catalog[key] && tlr_item_catalog()[@"items"][item])
                    [items addObject:item];
            if (items.count) monster_materials[key] = [items.array copy];
        }
        NSDictionary *owners = record[@"wikiMemberGoals"];
        if ([owners isKindOfClass:NSDictionary.class]) for (NSString *item in materials) {
            id saved = owners[item];
            if (![saved isKindOfClass:NSArray.class]) continue;
            NSMutableOrderedSet *sources = [NSMutableOrderedSet orderedSet];
            for (id source in saved)
                if ([source isKindOfClass:NSString.class] && materials[item][source] &&
                    tlr_material_source_index(source, tlr_material_member_prefix, TLR_MATERIAL_UNIT_COUNT) >= 0)
                    [sources addObject:source];
            if (sources.count) member_goals[item] = [sources.array copy];
        }
    }
    pthread_mutex_lock(&tlr_tracking_lock);
    tlr_material_needs = [materials copy];
    tlr_tracking_keys = [valid.array copy];
    tlr_tracking_wiki_requests = requests;
    tlr_wiki_monster_materials = monster_materials;
    tlr_wiki_member_goals = member_goals;
    atomic_fetch_add(&tlr_tracking_revision,1);
    atomic_fetch_add(&tlr_tracking_load_epoch,1);
    pthread_mutex_unlock(&tlr_tracking_lock);
    tlr_tracking_set_snapshot(nil);
    LOG("TLR Tracking: restored %lu targets",(unsigned long)valid.count);
}
static NSDictionary *tlr_tracking_marker_snapshot(void) {
    NSSet *current=[NSSet setWithArray:[tlr_tracking_targets() valueForKey:@"key"]];
    NSMutableArray *markers=[NSMutableArray array];NSMutableSet *points=[NSMutableSet set];
    for (NSDictionary *marker in tlr_tracking_snapshot()[@"tracking_markers"]) {
        if (![current containsObject:marker[@"target"]]) continue;
        NSString *key=[NSString stringWithFormat:@"%@:%@",marker[@"mapResource"],marker[@"id"]];
        if ([points containsObject:key]) continue;
        [points addObject:key];[markers addObject:marker];
    }
    return @{@"markers":markers};
}

static NSString *tlr_tracking_map_name(NSString *map) {
    NSString *logical=[[map componentsSeparatedByString:@"_MP"] firstObject];
    NSString *name=tlr_item_catalog()[@"maps"][logical][@"name"];
    if (!name) return [map containsString:@"_"] ? @"\u5b50\u5730\u56fe\u540d\u79f0\u5c1a\u672a\u786e\u8ba4" : map ?: @"\u5b50\u5730\u56fe\u5c1a\u672a\u786e\u8ba4";
    NSArray *parts=[name componentsSeparatedByString:@" / "];
    return parts.count==2 && [parts[0] isEqual:parts[1]] ? parts[0] : name;
}
