static NSURL *tlr_wiki_share_directory(void) {
#if TARGET_OS_IPHONE
    return [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory
                                                 inDomains:NSUserDomainMask].firstObject;
#else
    const char *save = getenv("DM_SAVE");
    NSString *path = save ? [NSString stringWithUTF8String:save] : nil;
    return path.length ? [NSURL fileURLWithPath:path].URLByDeletingLastPathComponent : nil;
#endif
}

// This file describes the encounter, independently of the native save.
static void tlr_battle_share_tick(uint64_t now) {
    static uint64_t encounter = UINT64_MAX;
    static uint64_t next_scan, next_publish;
    static NSMutableOrderedSet<NSNumber *> *configs;
    static NSUInteger published_count;
    static NSURL *file;

    uint64_t active = atomic_load(&tlr_battle_loot_active);
    if (active == encounter && (!active || now < next_scan)) return;
    @autoreleasepool {
        if (!file) {
            NSURL *directory = tlr_wiki_share_directory();
            if (!directory) return;
            file = [directory URLByAppendingPathComponent:@"battle.json"];
        }
        if (active != encounter) {
            encounter = active;
            next_scan = next_publish = 0;
            configs = [NSMutableOrderedSet orderedSet];
            published_count = 0;
            NSError *error;
            if (![NSFileManager.defaultManager removeItemAtURL:file error:&error] && error.code != NSFileNoSuchFileError)
                LOG("TLR BattleShare: could not clear snapshot: %s", error.localizedDescription.UTF8String);
        }
        if (!active || atomic_load(&tlr_battle_loot_ready) != active) return;
        next_scan = now + UINT64_C(250000000);
        const uint8_t *manager = tlr_scale_manager();
        if (!manager) return;
        TlrTable roster = tlr_table(manager, 0xee);
        if (roster.stride != 724 || roster.count > 80) return;
        for (int i = 40; i < roster.count; ++i) {
            const uint8_t *unit = tlr_scale_row(roster, i, 14);
            if (!unit || !unit[0]) continue;
            int config = tlr_s16(unit + 0xc);
            if (config >= 0) [configs addObject:@(config)];
        }
        if (!configs.count || atomic_load(&tlr_battle_loot_active) != active) return;
        if (published_count == configs.count && now < next_publish) return;
        NSDictionary *snapshot = @{@"schema": @1, @"updatedAt": @(NSDate.date.timeIntervalSince1970),
                                   @"configurations": configs.array};
        NSError *error;
        NSData *json = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
        if (json && [json writeToURL:file options:NSDataWritingAtomic error:&error]) {
            published_count = configs.count;
            next_publish = now + UINT64_C(30000000000);
        } else {
            LOG("TLR BattleShare: could not publish snapshot: %s", error.localizedDescription.UTF8String);
            next_scan = now + UINT64_C(2000000000);
        }
    }
}
