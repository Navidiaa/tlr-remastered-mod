// clang -fobjc-arc -framework Foundation -o /tmp/tlr-tracking-save-test tests/test_tlr_tracking_save.m
#import <Foundation/Foundation.h>
#include <stdatomic.h>
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
static NSData *working;
static NSData *tlr_tracking_export(void) { return working; }
static void tlr_tracking_import(NSData *data) { working = data; }
#define LOG(...) do {} while (0)
static NSArray *tlr_bestiary_catalog(void) {
    return @[@{@"configs":@[@{@"id":@10},@{@"id":@20}]},@{@"configs":@[@{@"id":@30}]}];
}
#include "tlr_bestiary_kills.inc"
#define TLR_TRACKING_SAVE_TEST 1
#include "tlr_tracking_save.inc"
static NSData *list(int value) {
    return [NSJSONSerialization dataWithJSONObject:@{@"version":@1,@"keys":@[@(value)]} options:0 error:NULL];
}
static void set_kill(int value) {
    NSData *data=[NSJSONSerialization dataWithJSONObject:@{@"schema":@1,@"build":@"3a8d0f8ee79cf08a48e975dbcb8de5ff",@"configs":@[@(value)]} options:0 error:NULL];
    tlr_bestiary_kills_import(data);
}
static BOOL has_kill(int value) {
    return tlr_bestiary_kills_contains(@{@"configs":@[@{@"id":@(value)}]});
}
static void rewrite(NSString *work, int slot, NSString *content) {
    NSString *path = [work stringByAppendingPathComponent:[NSString stringWithFormat:@"savegame%02d",slot]];
    dm_fs_observe_open(100, path.UTF8String, work.UTF8String);
    dm_fs_observe_write(100);
    assert([content writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:NULL]);
    dm_fs_observe_close(100);
}
static void read_slot(NSString *work, int slot) {
    NSString *path = [work stringByAppendingPathComponent:[NSString stringWithFormat:@"savegame%02d",slot]];
    dm_fs_observe_open(100,path.UTF8String,work.UTF8String);
    dm_fs_observe_read(100,0,[NSData dataWithContentsOfFile:path].length);
    dm_fs_observe_close(100);
}
static void replace_tree(NSString *from, NSString *to) {
    NSFileManager *fm = NSFileManager.defaultManager;
    [fm removeItemAtPath:to error:NULL];
    assert([fm copyItemAtPath:from toPath:to error:NULL]);
}
int main(void) { @autoreleasepool {
    NSString *root = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSString *work = [root stringByAppendingPathComponent:@"save.work"];
    NSString *committed = [root stringByAppendingPathComponent:@"save"];
    assert([NSFileManager.defaultManager createDirectoryAtPath:work withIntermediateDirectories:YES attributes:nil error:NULL]);
    tlr_tracking_files = [NSMutableDictionary dictionary];
    tlr_tracking_pending = [NSMutableDictionary dictionary];
    tlr_tracking_reads = [NSMutableDictionary dictionary];
    atomic_store(&tlr_tracking_save_enabled,1);
    NSData *a = list(10), *b = list(20), *c = list(30);
    working = a; set_kill(10); rewrite(work,1,@"native-save-one");
    working = b; set_kill(20); // Both snapshots freeze at the first native write.
    assert(!dm_fs_observe_prepare(work.UTF8String));
    replace_tree(work,committed); dm_fs_observe_finish(work.UTF8String,1);
    NSString *chunked = [work stringByAppendingPathComponent:@"savegame01"];
    dm_fs_observe_open(101,chunked.UTF8String,work.UTF8String);
    dm_fs_observe_read(101,0,3);
    assert(!tlr_tracking_reads[@1]);
    dm_fs_observe_read(101,3,[NSData dataWithContentsOfFile:chunked].length - 3);
    dm_fs_observe_close(101);
    assert(tlr_tracking_reads[@1]); // Complete chunk coverage is accepted.
    read_slot(work,1); // Merely viewing metadata cannot change the working list.
    assert([working isEqual:b] && has_kill(20) && !has_kill(10));
    tlr_tracking_native_load_complete(1,0); assert([working isEqual:b] && has_kill(20));
    tlr_tracking_native_load_complete(1,1); assert([working isEqual:a] && has_kill(10) && !has_kill(20));
    working = b; set_kill(20); rewrite(work,2,@"native-save-two"); // Save-as inherits both lists.
    assert(!dm_fs_observe_prepare(work.UTF8String));
    replace_tree(work,committed); dm_fs_observe_finish(work.UTF8String,1);
    working = c; set_kill(30); read_slot(work,2); tlr_tracking_native_load_complete(2,1); assert([working isEqual:b] && has_kill(20));
    working = c; set_kill(30); rewrite(work,0,@"auto-save"); // Autosave is slot0, no special global list.
    assert(!dm_fs_observe_prepare(work.UTF8String));
    replace_tree(work,committed); dm_fs_observe_finish(work.UTF8String,1);
    working = b; set_kill(20); read_slot(work,0); tlr_tracking_native_load_complete(0,1); assert([working isEqual:c] && has_kill(30));
    NSData *oldSidecar = [NSData dataWithContentsOfFile:tlr_tracking_sidecar(committed,@1)];
    NSData *oldKills = [NSData dataWithContentsOfFile:tlr_bestiary_kills_sidecar(committed,@1)];
    working = c; set_kill(30); rewrite(work,1,@"failed-native-write");
    dm_fs_observe_finish(work.UTF8String,0); replace_tree(committed,work);
    assert([[NSData dataWithContentsOfFile:tlr_tracking_sidecar(committed,@1)] isEqual:oldSidecar]);
    assert([[NSData dataWithContentsOfFile:tlr_bestiary_kills_sidecar(committed,@1)] isEqual:oldKills]);
    assert([working isEqual:c] && has_kill(30));
    read_slot(work,1); tlr_tracking_native_load_complete(1,1); assert([working isEqual:a] && has_kill(10));
    working = b; set_kill(20); rewrite(work,1,@"clone-fails-after-prepare");
    assert(!dm_fs_observe_prepare(work.UTF8String));
    dm_fs_observe_finish(work.UTF8String,0); replace_tree(committed,work);
    assert([[NSData dataWithContentsOfFile:tlr_tracking_sidecar(committed,@1)] isEqual:oldSidecar]);
    assert([[NSData dataWithContentsOfFile:tlr_bestiary_kills_sidecar(committed,@1)] isEqual:oldKills]);
    assert([working isEqual:b] && has_kill(20));
    // Hash mismatch (externally replaced native save) cannot resurrect stale tracking.
    NSString *one = [work stringByAppendingPathComponent:@"savegame01"];
    assert([@"different-valid-save" writeToFile:one atomically:YES encoding:NSUTF8StringEncoding error:NULL]);
    read_slot(work,1); tlr_tracking_native_load_complete(1,1); assert(!working && !has_kill(10) && !has_kill(20));
    replace_tree(committed,work);
    // Corrupt or absent sidecars reset only after the game accepts the load.
    assert([@"broken" writeToFile:tlr_tracking_sidecar(work,@1) atomically:YES encoding:NSUTF8StringEncoding error:NULL]);
    working = c; set_kill(30); read_slot(work,1); tlr_tracking_native_load_complete(1,0); assert([working isEqual:c] && has_kill(30));
    tlr_tracking_native_load_complete(1,1); assert(!working && has_kill(10)); // Independent valid bestiary survives damaged tracking.
    [NSFileManager.defaultManager removeItemAtPath:tlr_tracking_sidecar(work,@1) error:NULL];
    working = b; read_slot(work,1); tlr_tracking_native_load_complete(1,1); assert(!working && has_kill(10));
    replace_tree(committed,work);
    assert([@"broken" writeToFile:tlr_bestiary_kills_sidecar(work,@1) atomically:YES encoding:NSUTF8StringEncoding error:NULL]);
    working = c; set_kill(30); read_slot(work,1); tlr_tracking_native_load_complete(1,1);
    assert([working isEqual:a] && !has_kill(10) && !has_kill(30)); // Damaged bestiary cannot erase tracking.
    [NSFileManager.defaultManager removeItemAtPath:tlr_bestiary_kills_sidecar(work,@1) error:NULL];
    set_kill(30); read_slot(work,1); tlr_tracking_native_load_complete(1,1); assert([working isEqual:a] && !has_kill(30));
    // A failed read preserves an ongoing battle; successful load cancels it.
    replace_tree(committed,work); read_slot(work,1);tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(20,YES);
    tlr_tracking_native_load_complete(1,0);tlr_bestiary_kills_finish(YES);assert(has_kill(20));
    read_slot(work,1);tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(30,YES);
    tlr_tracking_native_load_complete(1,1);tlr_bestiary_kills_finish(YES);assert(has_kill(10) && !has_kill(20) && !has_kill(30));
    // Bestiary-specific staging failure vetoes the entire shared native commit.
    working=b;set_kill(20);rewrite(work,1,@"bestiary-stage-fails");
    [NSFileManager.defaultManager removeItemAtPath:tlr_bestiary_kills_sidecar(work,@1) error:NULL];
    assert([NSFileManager.defaultManager createDirectoryAtPath:tlr_bestiary_kills_sidecar(work,@1) withIntermediateDirectories:NO attributes:nil error:NULL]);
    assert(dm_fs_observe_prepare(work.UTF8String));dm_fs_observe_finish(work.UTF8String,0);replace_tree(committed,work);
    assert([[NSData dataWithContentsOfFile:tlr_tracking_sidecar(committed,@1)] isEqual:oldSidecar]);
    assert([[NSData dataWithContentsOfFile:tlr_bestiary_kills_sidecar(committed,@1)] isEqual:oldKills]);
    // Sidecar write errors veto native commit, preserving committed native + JSON.
    replace_tree(committed,work); working = c; rewrite(work,1,@"must-not-commit");
    [NSFileManager.defaultManager removeItemAtPath:[work stringByAppendingPathComponent:@".tlr-mod"] error:NULL];
    assert([@"blocking-file" writeToFile:[work stringByAppendingPathComponent:@".tlr-mod"] atomically:YES encoding:NSUTF8StringEncoding error:NULL]);
    assert(dm_fs_observe_prepare(work.UTF8String)); dm_fs_observe_finish(work.UTF8String,0);
    assert([[NSData dataWithContentsOfFile:tlr_tracking_sidecar(committed,@1)] isEqual:oldSidecar]);
    assert([[NSData dataWithContentsOfFile:tlr_bestiary_kills_sidecar(committed,@1)] isEqual:oldKills]);
    [NSFileManager.defaultManager removeItemAtPath:root error:NULL];
    puts("PASS tracking + bestiary save bridge: frozen dual snapshots, metadata/failed load, slot binding, save-as, autosave, dual rollback, SHA mismatch, independent corrupt/missing sidecars, active battle reset and bestiary-specific commit veto");
} return 0; }
