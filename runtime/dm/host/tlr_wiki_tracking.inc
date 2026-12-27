// Requests are shared with the local guide or the paired Mac LAN bridge.
static NSURL *tlr_wiki_tracking_directory(void) {
    return [tlr_wiki_share_directory() URLByAppendingPathComponent:@".tlr-monster-requests" isDirectory:YES];
}

static dispatch_queue_t tlr_wiki_tracking_queue(void) {
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        queue = dispatch_queue_create("tlr.wiki-monster-tracking", DISPATCH_QUEUE_SERIAL);
    });
    return queue;
}

static NSString *tlr_wiki_tracking_uuid(id value) {
    if (![value isKindOfClass:NSString.class] || [value length] != 36) return nil;
    return [[[NSUUID alloc] initWithUUIDString:value] UUIDString];
}

static void tlr_wiki_tracking_read(uint64_t epoch) {
    NSURL *directory = tlr_wiki_tracking_directory();
    if (!directory) return;
    NSArray<NSURL *> *files = [NSFileManager.defaultManager contentsOfDirectoryAtURL:directory
        includingPropertiesForKeys:@[NSURLIsRegularFileKey, NSURLFileSizeKey] options:0 error:NULL];
    if (!files) return;
    NSMutableSet<NSString *> *pending = [NSMutableSet set];
    NSMutableDictionary<NSString *, NSDictionary *> *commands = [NSMutableDictionary dictionary];
    for (NSURL *file in files) {
        if (![file.pathExtension isEqualToString:@"json"]) continue;
        NSString *stem = file.URLByDeletingPathExtension.lastPathComponent;
        NSString *request = tlr_wiki_tracking_uuid(stem);
        if (!request || ![request isEqualToString:stem]) continue;
        [pending addObject:request];
    }
    pthread_mutex_lock(&tlr_tracking_lock);
    if (epoch != atomic_load(&tlr_tracking_load_epoch)) {
        pthread_mutex_unlock(&tlr_tracking_lock);
        return;
    }
    [tlr_tracking_wiki_requests intersectSet:pending];
    NSSet *applied = [tlr_tracking_wiki_requests copy];
    pthread_mutex_unlock(&tlr_tracking_lock);
    for (NSURL *file in files) {
        if (![file.pathExtension isEqualToString:@"json"]) continue;
        NSString *request = file.URLByDeletingPathExtension.lastPathComponent;
        NSNumber *regular = nil, *size = nil;
        if (![pending containsObject:request] || [applied containsObject:request] ||
            ![file getResourceValue:&regular forKey:NSURLIsRegularFileKey error:NULL] || !regular.boolValue ||
            ![file getResourceValue:&size forKey:NSURLFileSizeKey error:NULL] ||
            size.unsignedLongLongValue == 0 || size.unsignedLongLongValue > 64 * 1024) continue;
        NSData *data = [NSData dataWithContentsOfURL:file options:0 error:NULL];
        if (!data || data.length > 64 * 1024) continue;
        id record = [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
        if (![record isKindOfClass:NSDictionary.class]) continue;
        if ([record[@"schema"] isEqual:@2]) {
            NSDictionary *items = record[@"items"];
            NSArray *configs = record[@"configurations"];
            if ([request isEqualToString:tlr_wiki_tracking_uuid(record[@"id"])] &&
                [items isKindOfClass:NSDictionary.class] && [configs isKindOfClass:NSArray.class] &&
                (items.count || configs.count) && items.count <= 256 && configs.count <= 256)
                commands[request] = record;
            continue;
        }
        if (![record[@"schema"] isEqual:@1] || data.length > 256) continue;
        NSNumber *config = record[@"configuration"];
        if (![config isKindOfClass:NSNumber.class] || CFGetTypeID((__bridge CFTypeRef)config) == CFBooleanGetTypeID() ||
            ![config isEqual:@(config.intValue)] || config.intValue < 0 || config.intValue > INT16_MAX) continue;
        commands[request] = record;
    }
    for (NSString *request in [commands.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        NSDictionary *record = commands[request];
        if ([record[@"schema"] isEqual:@2]) {
            id links = record[@"monsterMaterials"];
            tlr_tracking_add_wiki_batch(request, record[@"items"], record[@"configurations"],
                                       [links isKindOfClass:NSDictionary.class] ? links : nil, epoch);
        }
        else tlr_tracking_add_wiki_request(request, record[@"configuration"], epoch);
    }
}

static void tlr_wiki_tracking_commit(NSArray *requests) {
    if (![requests isKindOfClass:NSArray.class] || !requests.count || requests.count > 256) return;
    dispatch_async(tlr_wiki_tracking_queue(), ^{
        @autoreleasepool {
            NSURL *directory = tlr_wiki_tracking_directory();
            if (!directory) return;
            NSFileManager *files = NSFileManager.defaultManager;
            NSMutableArray<NSString *> *completed = [NSMutableArray array];
            for (id value in requests) {
                NSString *request = tlr_wiki_tracking_uuid(value);
                if (!request) continue;
                NSURL *pending = [directory URLByAppendingPathComponent:[request stringByAppendingString:@".json"]];
                NSURL *receipt = [directory URLByAppendingPathComponent:[request stringByAppendingString:@".done"]];
                if ([files moveItemAtURL:pending toURL:receipt error:NULL] || ![files fileExistsAtPath:pending.path])
                    [completed addObject:request];
            }
            pthread_mutex_lock(&tlr_tracking_lock);
            [tlr_tracking_wiki_requests minusSet:[NSSet setWithArray:completed]];
            pthread_mutex_unlock(&tlr_tracking_lock);
        }
    });
}

static void tlr_wiki_tracking_poll(void) {
    static _Atomic bool polling;
    if (atomic_exchange(&polling, true)) return;
    uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
    dispatch_async(tlr_wiki_tracking_queue(), ^{
        @autoreleasepool { tlr_wiki_tracking_read(epoch); }
        atomic_store(&polling, false);
    });
}
