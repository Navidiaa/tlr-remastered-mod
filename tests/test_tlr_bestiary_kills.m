// clang -fobjc-arc -fblocks -framework Foundation tests/test_tlr_bestiary_kills.m -o /tmp/tlr-bestiary-kills-test
#import <Foundation/Foundation.h>
#include <assert.h>
#define LOG(...) ((void)0)
#include "tlr_bestiary_data.h"
static NSArray *tlr_bestiary_catalog(void) {
    static NSArray *entries;static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSData *data=[NSData dataWithBytes:tlr_bestiary_json length:sizeof(tlr_bestiary_json)-1];
        entries=[NSJSONSerialization JSONObjectWithData:data options:0 error:NULL][@"entries"];
    });return entries;
}
#include "tlr_bestiary_kills.inc"
static NSArray *saved_configs(void) {
    return [NSJSONSerialization JSONObjectWithData:tlr_bestiary_kills_export() options:0 error:NULL][@"configs"];
}
static NSData *record(NSArray *configs) {
    return [NSJSONSerialization dataWithJSONObject:@{@"schema":@1,@"build":@"3a8d0f8ee79cf08a48e975dbcb8de5ff",@"configs":configs} options:0 error:NULL];
}
int main(void) {@autoreleasepool {
    NSArray *catalog=tlr_bestiary_catalog();assert(catalog.count==268);
    assert(tlr_bestiary_kills_valid_configs().count==286);
    NSDictionary *multi=nil;
    for (NSDictionary *entry in catalog) if ([entry[@"configs"] count]>1) {multi=entry;break;}
    assert(multi);
    int first=[multi[@"configs"][0][@"id"] intValue],second=[multi[@"configs"][1][@"id"] intValue];
    tlr_bestiary_kills_new_game();assert(!saved_configs().count);
    tlr_bestiary_kills_defeat(first,YES);tlr_bestiary_kills_finish(YES);assert(!saved_configs().count);
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(first,NO);tlr_bestiary_kills_defeat(-1,YES);
    tlr_bestiary_kills_defeat(99999,YES);tlr_bestiary_kills_finish(YES);assert(!saved_configs().count);
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(first,YES);assert(!saved_configs().count);
    tlr_bestiary_kills_finish(NO);assert(!saved_configs().count); // Defeat / escape does not commit.
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(first,YES);
    tlr_bestiary_kills_cancel();tlr_bestiary_kills_finish(YES);assert(!saved_configs().count);
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(first,YES);
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(second,YES);tlr_bestiary_kills_defeat(second,YES);
    tlr_bestiary_kills_finish(YES);assert([saved_configs() isEqual:@[@(second)]]);
    assert(tlr_bestiary_kills_contains(multi)); // One exact rare variant completes the named row.
    assert(!tlr_bestiary_kills_contains(@{@"configs":@[@{@"id":@(first)}]}));
    tlr_bestiary_kills_defeat(first,YES);tlr_bestiary_kills_finish(YES);assert(saved_configs().count==1);
    NSData *saved=tlr_bestiary_kills_export();
    tlr_bestiary_kills_new_game();assert(!saved_configs().count);
    tlr_bestiary_kills_import(saved);assert(tlr_bestiary_kills_contains(multi));
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(first,YES);
    tlr_bestiary_kills_import(saved);tlr_bestiary_kills_finish(YES);assert([saved_configs() isEqual:@[@(second)]]);
    // Strict identities, not coercion of numbers, string IDs or stale build data.
    tlr_bestiary_kills_import(record(@[@(first),@(first),@(-1),@99999,@(first+.5),@"10",@YES]));
    assert([saved_configs() isEqual:@[@(first)]]);
    tlr_bestiary_kills_import([@"[]" dataUsingEncoding:NSUTF8StringEncoding]);assert(!saved_configs().count);
    tlr_bestiary_kills_import([@"{\"schema\":1,\"build\":\"wrong\",\"configs\":[10]}" dataUsingEncoding:NSUTF8StringEncoding]);assert(!saved_configs().count);
    NSMutableArray *tooMany=[NSMutableArray array];for (int i=0;i<4097;i++) [tooMany addObject:@(first)];
    tlr_bestiary_kills_import(record(tooMany));assert(!saved_configs().count);
    // Every native rare config is accepted while no other config is accepted.
    tlr_bestiary_kills_begin();for (int i=0;i<2344;i++) tlr_bestiary_kills_defeat(i,YES);
    tlr_bestiary_kills_finish(YES);assert(saved_configs().count==286);
    for (NSDictionary *entry in catalog) assert(tlr_bestiary_kills_contains(entry));
    // Save/UI readers can race with native battle/load callbacks safely.
    dispatch_group_t group=dispatch_group_create();dispatch_queue_t queue=dispatch_get_global_queue(QOS_CLASS_DEFAULT,0);
    dispatch_group_async(group,queue,^{for(int i=0;i<500;i++) {@autoreleasepool {tlr_bestiary_kills_import(saved);}}});
    dispatch_group_async(group,queue,^{for(int i=0;i<500;i++) {@autoreleasepool {tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(first,YES);tlr_bestiary_kills_finish(YES);}}});
    dispatch_group_async(group,queue,^{for(int i=0;i<500;i++) {@autoreleasepool {assert(saved_configs().count<=286);(void)tlr_bestiary_kills_contains(multi);}}});
    dispatch_group_wait(group,DISPATCH_TIME_FOREVER);
    tlr_bestiary_kills_new_game();assert(!saved_configs().count);
    puts("PASS bestiary kills: exact 286 rare configs, victory-only staging, enemy filtering, dedup, same-name union, reset/load/new-game, validation and concurrent snapshots");
}return 0;}
