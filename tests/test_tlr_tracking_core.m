#import <Foundation/Foundation.h>
#include <stdatomic.h>
#define LOG(...) ((void)0)
#include "tlr_tracking_core.inc"
static NSURL *wikiTestFolder;
static NSURL *tlr_wiki_share_directory(void) { return wikiTestFolder; }
#include "tlr_wiki_tracking.inc"
typedef struct {const uint8_t *data;int count,stride;} TlrTable;
static int16_t tlr_s16(const void *p) {int16_t n;memcpy(&n,p,2);return n;}
static BOOL tlr_rare_row(TlrTable t,int n,void *out) {if(n<0||n>=t.count)return NO;memcpy(out,t.data+n*t.stride,t.stride);return YES;}
#include "tlr_tracking_scan.inc"
static int32_t tlr_i32(const void *p) {int32_t n;memcpy(&n,p,4);return n;}
static BOOL tlr_rare_read(uintptr_t p,void *b,size_t n) {if(p<0x10000)return NO;memcpy(b,(void *)p,n);return YES;}
typedef struct {uintptr_t raw,conditions;uint32_t bytes;} TlrRareRawTable;
#include "tlr_spawn_condition.inc"

static uint8_t publicStock[12], members[10][0x210];
static BOOL publicStockReady = YES;
static const uint8_t *tlr_skill_manager(const uint8_t *base) { return base; }
static BOOL tlr_rare_table(uintptr_t manager, int index, int stride, TlrTable *table) {
    if (index == 0xe9 && stride == 12 && publicStockReady) {
        *table = (TlrTable){publicStock,1,12};
        return YES;
    }
    if (index == 0xf5 && stride == 0x210) {
        *table = (TlrTable){members[0],10,0x210};
        return YES;
    }
    return NO;
}
static uint64_t now_ns(void) { return 1; }
#include "tlr_material_progress.inc"

static void check_materials(NSString *item) {
    NSData *legacy = [NSJSONSerialization dataWithJSONObject:@{
        @"schema":@1, @"build":@"3a8d0f8ee79cf08a48e975dbcb8de5ff", @"materials":@{item:@2}
    } options:0 error:NULL];
    tlr_tracking_import(legacy);
    assert([tlr_material_snapshot()[item][@"public"] isEqual:@2]);
    tlr_material_update(@{item:@{@"recipe:52":@1, @"recipe:53":@3}},nil);
    tlr_material_update(@{item:@{@"recipe:52":@2, @"member:7":@5, @"member:8":@2}},nil);
    tlr_material_update(@{item:@{@"member:7":@5}},nil);
    NSDictionary *savedGoals = tlr_material_snapshot()[item];
    assert(([savedGoals isEqual:@{@"public":@2, @"recipe:52":@3, @"recipe:53":@3, @"member:7":@5, @"member:8":@2}]));
    NSData *saved = tlr_tracking_export();
    tlr_material_update(@{},item);
    assert(!tlr_material_snapshot()[item]);
    tlr_tracking_import(saved);
    assert([tlr_material_snapshot()[item] isEqual:savedGoals]);

    int key = item.intValue;
    memcpy(publicStock,&key,sizeof(key));
    for (int unit = 7; unit <= 9; unit++) {
        members[unit][1] = 1;
        memcpy(&members[unit][0xfc],&key,sizeof(key));
        memcpy(&members[unit][0x158],&key,sizeof(key));
    }
    publicStock[4] = 3;
    members[7][0x100] = 2;
    members[7][0x15c] = 3;
    members[8][0x15c] = 2;
    members[9][0x100] = 99; // An untracked member may also receive the material.
    NSDictionary *needs = tlr_material_snapshot();
    NSDictionary *p = tlr_material_progress(1,needs)[item];
    assert([p[@"publicHeld"] isEqual:@3] && [p[@"publicGoal"] isEqual:@8] && [p[@"missing"] isEqual:@10]);

    // Party loot can go entirely to more than one member, leaving public stock unchanged.
    members[7][0x100]++;
    members[8][0x100]++;
    members[7][0x15c]--;
    members[8][0x15c]--;
    p = tlr_material_progress(1,needs)[item];
    assert([p[@"publicHeld"] isEqual:@3] && [p[@"members"][@"member:7"] isEqual:@3]);
    assert([p[@"members"][@"member:8"] isEqual:@1] && [p[@"missing"] isEqual:@8]);

    // A surplus in one inventory cannot satisfy any other target.
    publicStock[4] = 100;
    members[7][0x100] = 9;
    members[7][0x15c] = (uint8_t)-4;
    assert([tlr_material_progress(1,needs)[item][@"missing"] isEqual:@1]);
    members[8][0x100] = 2;
    members[8][0x15c] = 0;
    assert([tlr_material_progress(1,needs)[item][@"missing"] isEqual:@0]);
    members[8][0x100]--;
    members[8][0x15c]++;
    assert([tlr_material_progress(1,needs)[item][@"missing"] isEqual:@1]);
    publicStockReady = NO;
    assert(!tlr_material_progress(1,needs)[item][@"missing"]);
    assert([tlr_material_progress(1,@{item:@{@"member:7":@5}})[item][@"missing"] isEqual:@0]);

    // Native requests can change after claim/upgrade. A saved goal is not
    // the source of truth, including after importing the same saved list.
    members[7][0x100] = 0;
    members[7][0x15c] = 4;
    NSDictionary *memberNeed = @{item:@{@"member:7":@5}};
    p = tlr_material_progress(1,memberNeed)[item];
    assert([p[@"missing"] isEqual:@4] && [p[@"memberGoals"][@"member:7"] isEqual:@4]);
    tlr_tracking_import(saved);
    p = tlr_material_progress(1,memberNeed)[item];
    assert([p[@"missing"] isEqual:@4]);
    memcpy(&members[7][0x180],&key,sizeof(key));
    members[7][0x184] = (uint8_t)-2;
    assert([tlr_material_progress(1,memberNeed)[item][@"missing"] isEqual:@2]);
    memset(&members[7][0x158],0,8);
    memset(&members[7][0x180],0,8);
    p = tlr_material_progress(1,memberNeed)[item];
    assert([p[@"missing"] isEqual:@0] && !p[@"memberGoals"][@"member:7"]);
    assert([tlr_material_progress_text(p) isEqual:@"\u5df2\u7ed3\u675f"]);
    members[7][1] = 0;
    assert(!tlr_material_progress(1,memberNeed)[item][@"missing"]);
}

static void check_wiki_tracking(void) {
    NSFileManager *files = NSFileManager.defaultManager;
    wikiTestFolder = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString]];
    NSURL *inbox = tlr_wiki_tracking_directory();
    assert([files createDirectoryAtURL:inbox withIntermediateDirectories:YES attributes:nil error:NULL]);
    tlr_tracking_import(nil);
    tlr_tracking_target_catalog();
    assert(tlr_tracking_monster_keys.count == 2344);
    assert([tlr_tracking_monster_keys[@550] isEqual:tlr_tracking_monster_keys[@551]]);
    NSNumber *rare = tlr_bestiary_data()[@"entries"][0][@"configs"][0][@"id"];
    assert([tlr_tracking_monster_keys[rare] hasPrefix:@"rare:"]);
    NSString *target = tlr_tracking_monster_keys[@550];
    NSDictionary *records = @{@550:@550, @551:@551, rare:rare, @(-1):@YES};
    NSMutableArray *requests = [NSMutableArray array];
    for (NSNumber *config in records) {
        NSString *idString = NSUUID.UUID.UUIDString;
        if (config.intValue >= 0) [requests addObject:idString];
        NSData *body = [NSJSONSerialization dataWithJSONObject:@{@"schema":@1, @"configuration":records[config]}
                                                      options:0 error:NULL];
        NSURL *file = [inbox URLByAppendingPathComponent:[idString stringByAppendingString:@".json"]];
        assert([body writeToURL:file atomically:YES]);
    }
    uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
    tlr_wiki_tracking_read(epoch - 1);
    assert(!tlr_tracking_targets().count);
    tlr_wiki_tracking_read(epoch);
    assert(tlr_tracking_targets().count == 2);
    assert(tlr_tracking_contains(target) && tlr_tracking_contains(tlr_tracking_monster_keys[rare]));
    tlr_tracking_remove(target);
    tlr_wiki_tracking_read(epoch);
    assert(!tlr_tracking_contains(target));
    NSString *item = [@(tlr_i32(publicStock)) stringValue];
    tlr_material_update(@{item:@{@"recipe:52":@3}}, nil);
    publicStockReady = YES;
    publicStock[4] = 2;
    NSString *batch = NSUUID.UUID.UUIDString;
    [requests addObject:batch];
    NSData *body = [NSJSONSerialization dataWithJSONObject:@{
        @"schema":@2, @"id":batch, @"items":@{item:@{@"wiki":@5, @"member:7":@2}}, @"configurations":@[@550,@551]
    } options:0 error:NULL];
    assert([body writeToURL:[inbox URLByAppendingPathComponent:[batch stringByAppendingString:@".json"]] atomically:YES]);
    tlr_wiki_tracking_read(epoch);
    assert(tlr_tracking_targets().count == 2 && tlr_tracking_contains(target));
    NSDictionary *needs = tlr_material_snapshot();
    assert([needs[item][@"wiki"] isEqual:@5] && [needs[item][@"member:7"] isEqual:@2]);
    assert([tlr_material_progress(1,needs)[item][@"publicGoal"] isEqual:@5]);
    tlr_tracking_remove(target);
    tlr_wiki_tracking_read(epoch);
    assert(!tlr_tracking_contains(target));
    NSData *saved = tlr_tracking_export();
    NSDictionary *snapshot = [NSJSONSerialization JSONObjectWithData:saved options:0 error:NULL];
    assert([snapshot[@"wikiRequests"] count] == 4);
    tlr_tracking_import(saved);
    assert([tlr_material_snapshot()[item] isEqual:needs[item]]);
    tlr_wiki_tracking_read(atomic_load(&tlr_tracking_load_epoch));
    assert(!tlr_tracking_contains(target));
    tlr_wiki_tracking_commit(snapshot[@"wikiRequests"]);
    dispatch_sync(tlr_wiki_tracking_queue(), ^{});
    for (NSString *request in requests)
        assert([files fileExistsAtPath:[inbox URLByAppendingPathComponent:[request stringByAppendingString:@".done"]].path]);
    assert([files removeItemAtURL:wikiTestFolder error:NULL]);
}

static void check_wiki_completion(void) {
    tlr_tracking_import(nil);
    NSString *first = [@(tlr_i32(publicStock)) stringValue];
    NSString *second = nil;
    for (NSString *item in tlr_item_catalog()[@"items"]) {
        if (![item isEqual:first]) { second = item; break; }
    }
    NSString *shared = tlr_tracking_monster_keys[@550];
    NSString *manual = [tlr_tracking_monster_keys.allValues filteredArrayUsingPredicate:
        [NSPredicate predicateWithBlock:^BOOL(NSString *key, NSDictionary *bindings) {
            return ![key isEqual:shared];
        }]].firstObject;
    NSNumber *manualConfig = [tlr_tracking_monster_keys allKeysForObject:manual].firstObject;
    assert(second && manualConfig && tlr_tracking_add(manual));
    tlr_material_update(@{first:@{@"recipe:52":@1}}, nil);
    tlr_tracking_add_wiki_batch(NSUUID.UUID.UUIDString, @{first:@{@"wiki":@2}}, @[@550, manualConfig],
        @{@"550":@[first], manualConfig.stringValue:@[first]}, atomic_load(&tlr_tracking_load_epoch));
    tlr_tracking_add_wiki_batch(NSUUID.UUID.UUIDString, @{second:@{@"wiki":@3}}, @[@551],
        @{@"551":@[second]}, atomic_load(&tlr_tracking_load_epoch));
    tlr_tracking_import(tlr_tracking_export());
    uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
    NSDictionary *needs = tlr_material_snapshot();
    tlr_tracking_prune_wiki(needs, @{first:@{@"missing":@0}}, epoch - 1);
    assert([tlr_material_snapshot()[first][@"wiki"] isEqual:@2]);
    tlr_tracking_prune_wiki(needs, @{first:@{@"missing":@0}}, epoch);
    assert(!tlr_material_snapshot()[first][@"wiki"] && tlr_material_snapshot()[first][@"recipe:52"]);
    assert(tlr_tracking_contains(shared) && tlr_tracking_contains(manual));
    tlr_tracking_prune_wiki(tlr_material_snapshot(), @{second:@{@"missing":@0}}, epoch);
    assert(!tlr_tracking_contains(shared) && tlr_tracking_contains(manual));
    assert(!tlr_material_snapshot()[second]);
}

int main(void) {@autoreleasepool {
 NSDictionary *catalog=tlr_item_catalog()[@"targets"];NSString *key=[[catalog allKeys] sortedArrayUsingSelector:@selector(compare:)][0];
 check_materials([catalog[key][@"item"] description]);
 assert(tlr_tracking_add(key));assert(!tlr_tracking_add(key));assert(tlr_tracking_targets().count==1);
 tlr_quest_toggle(4);tlr_quest_toggle(70);
 NSData *saved=tlr_tracking_export();tlr_tracking_remove(key);assert(!tlr_tracking_targets().count);tlr_tracking_import(saved);assert(tlr_tracking_contains(key));assert(tlr_quest_marked(4)&&tlr_quest_marked(70));
 tlr_tracking_import([@"[]" dataUsingEncoding:NSUTF8StringEncoding]);assert(!tlr_tracking_targets().count);assert(!tlr_quest_marked(4));assert(!tlr_material_snapshot().count);
 tlr_tracking_import(saved);
 tlr_tracking_set_snapshot(@{@"tracking_markers":@[@{@"target":key,@"mapResource":@"a",@"id":@1},@{@"target":key,@"mapResource":@"a",@"id":@1},@{@"target":@"missing",@"mapResource":@"a",@"id":@2}]});
 assert([tlr_tracking_marker_snapshot()[@"markers"] count]==1);tlr_tracking_remove(key);assert([tlr_tracking_marker_snapshot()[@"markers"] count]==0);
 unsigned char rows[15][48]={0};rows[0][2]=5;
 for(int i=0;i<15;i++){int16_t config=i<5?i+10:-1;memcpy(rows[i]+26,&config,2);config=-1;memcpy(rows[i]+32,&config,2);memcpy(rows[i]+38,&config,2);}
 rows[1][31]=10;int16_t config=50;memcpy(rows[1]+32,&config,2);rows[1][37]=20;config=60;memcpy(rows[1]+38,&config,2);
 TlrTable table={(void *)rows,15,48};NSDictionary *by=@{@11:@[@"base"],@50:@[@"mid"],@60:@[@"high"],@14:@[@"otherMember"]};BOOL valid=YES;
 int member_count;
 NSArray *r=tlr_tracking_encounter(0,9,table,by,&valid,&member_count);assert(valid&&member_count==5&&[r containsObject:@"base"]&&[r containsObject:@"otherMember"]&&![r containsObject:@"mid"]);
 r=tlr_tracking_encounter(0,10,table,by,&valid,NULL);assert(valid&&[r containsObject:@"mid"]&&![r containsObject:@"base"]);
 r=tlr_tracking_encounter(0,20,table,by,&valid,NULL);assert(valid&&[r containsObject:@"high"]&&![r containsObject:@"mid"]);
 rows[0][2] = 10;
 config = 11;
 memcpy(rows[5] + 26, &config, 2); // Same config in a different union.
 config = 80;
 memcpy(rows[7] + 26, &config, 2); // Does not match the tracker.
 rows[9][31] = 10;
 memcpy(rows[9] + 32, &config, 2); // Occupied only at higher BR.
 r = tlr_tracking_encounter(0, 9, table, by, &valid, &member_count);
 assert(valid && member_count == 7 && r.count == 2);
 tlr_tracking_encounter(0, 10, table, by, &valid, &member_count);
 assert(valid && member_count == 8);
 rows[0][2] = 15;
 memcpy(rows[10] + 26, &config, 2);
 memcpy(rows[14] + 26, &config, 2);
 tlr_tracking_encounter(0, 10, table, by, &valid, &member_count);
 assert(valid && member_count == 10);
 table.count = 14;
 tlr_tracking_encounter(0, 10, table, by, &valid, &member_count);
 assert(!valid && member_count == 0);
 rows[0][2]=6;valid=YES;tlr_tracking_encounter(0,20,table,by,&valid,&member_count);assert(!valid && member_count == 0);
 unsigned char condition[16]={10,0,0,0,1};
 TlrRareRawTable raw={(uintptr_t)condition,(uintptr_t)condition,sizeof condition};
 valid=YES;assert(tlr_rare_condition(raw,UINT32_MAX,0,&valid)&&valid);
 valid=YES;assert(tlr_rare_condition(raw,0,0,&valid)&&valid);
 condition[4]=0;valid=YES;assert(!tlr_rare_condition(raw,0,0,&valid)&&valid);
 valid=YES;assert(!tlr_rare_condition(raw,1,0,&valid)&&!valid);
 condition[0]=9;condition[3]=2;condition[5]=0x10;valid=YES;assert(!tlr_rare_condition(raw,0,0,&valid)&&!valid);
 dispatch_queue_t queue=dispatch_get_global_queue(QOS_CLASS_DEFAULT,0);dispatch_group_t group=dispatch_group_create();
 dispatch_group_async(group,queue,^{for(int i=0;i<500;i++){@autoreleasepool {tlr_tracking_import(saved);}}});
 dispatch_group_async(group,queue,^{for(int i=0;i<500;i++){@autoreleasepool {tlr_tracking_set_snapshot(@{@"tracking_markers":@[]});(void)tlr_tracking_marker_snapshot();(void)tlr_tracking_export();}}});
 dispatch_group_wait(group,DISPATCH_TIME_FOREVER);
 check_wiki_tracking();
 check_wiki_completion();
 puts("PASS tracking core: material ownership, shared stock, legacy saves, encounter configs, conditions, and wiki requests");
}return 0;}
