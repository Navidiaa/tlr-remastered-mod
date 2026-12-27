// Publish the live material deficits independently of the native save transaction.
static BOOL tlr_material_share_write(NSString *directory, NSArray *items) {
    NSDictionary *snapshot = @{
        @"schema": @1,
        @"updatedAt": @(NSDate.date.timeIntervalSince1970),
        @"items": items
    };
    NSFileManager *files = NSFileManager.defaultManager;
    NSError *error = nil;
    NSURL *folder = [NSURL fileURLWithPath:directory isDirectory:YES];
    NSURL *file = [folder URLByAppendingPathComponent:@"tracking.json"];
    NSData *json = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
    if (json && [files createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:&error] &&
        [json writeToURL:file options:NSDataWritingAtomic error:&error]) return YES;
    LOG("TLR Tracking: could not publish material snapshot: %s", error.localizedDescription.UTF8String ?: "unknown error");
    return NO;
}

static void tlr_material_share_tick(uintptr_t base) {
    static NSArray *published;
    static NSDictionary *checked_needs;
    static uint64_t next_check, checked_epoch, published_epoch;
    uint64_t now = now_ns();
    if (!base) return;
    @autoreleasepool {
        uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
        NSDictionary *needs = tlr_material_snapshot();
        if (epoch == checked_epoch && needs == checked_needs && now < next_check) return;
        checked_needs = needs;
        checked_epoch = epoch;
        next_check = now + UINT64_C(500000000);
        NSString *root;
#if TARGET_OS_IPHONE
        root = [NSFileManager.defaultManager URLsForDirectory:NSDocumentDirectory inDomains:NSUserDomainMask].firstObject.path;
#else
        const char *save = getenv("DM_SAVE");
        if (!save || !*save) return;
        root = [NSString stringWithUTF8String:save].stringByDeletingLastPathComponent;
#endif
        if (!root.length) return;
        NSString *directory = [root stringByAppendingPathComponent:@"\u7d20\u6750\u8ffd\u8e2a"];
        NSDictionary *progress = tlr_material_live_progress(base, needs);
        needs = tlr_tracking_prune_wiki(needs, progress, epoch);
        NSDictionary *catalog = tlr_item_catalog()[@"items"];
        NSMutableArray *items = [NSMutableArray arrayWithCapacity:needs.count];
        for (NSString *key in [needs.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            [items addObject:@{@"id": key, @"name": catalog[key][@"name"] ?: key,
                               @"missing": progress[key][@"missing"] ?: NSNull.null}];
        }
        if (epoch != atomic_load(&tlr_tracking_load_epoch)) return;
        if (epoch == published_epoch && [published isEqualToArray:items]) return;
        if (tlr_material_share_write(directory, items)) {
            published = [items copy];
            published_epoch = epoch;
        } else {
            next_check = now + UINT64_C(5000000000);
        }
    }
}
