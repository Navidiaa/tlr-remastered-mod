// Position lists are independent of save slots. Each installation publishes its
// own iCloud file, so two offline devices never replace each other's changes.
#include "save_sync.h"

static pthread_mutex_t tlr_position_sync_lock = PTHREAD_MUTEX_INITIALIZER;
static NSString *tlr_position_file;
static NSDictionary *tlr_position_state;
static uint64_t tlr_position_dirty, tlr_position_uploaded;
static _Atomic bool tlr_position_synced;
static _Atomic bool tlr_position_sync_queued;
static dispatch_queue_t tlr_position_sync_queue;
static dispatch_group_t tlr_position_sync_group;

static NSDictionary *tlr_position_clean_point(id entry, bool favorite) {
    if (![entry isKindOfClass:NSDictionary.class]) return nil;
    NSString *area = entry[@"area"], *scene = entry[@"scene"], *package = entry[@"package"];
    NSDate *date = entry[@"time"];
    NSData *position = entry[@"position"];
    NSString *name = entry[@"name"], *key = entry[@"key"];
    float xyz[3];
    if (![area isKindOfClass:NSString.class] || ![scene isKindOfClass:NSString.class] ||
        !tlr_position_scene_in_area(scene, area) ||
        ![package isKindOfClass:NSString.class] || !package.length ||
        ![date isKindOfClass:NSDate.class] ||
        ![position isKindOfClass:NSData.class] || position.length != sizeof xyz ||
        ![key isKindOfClass:NSString.class] || !key.length ||
        (favorite && (![name isKindOfClass:NSString.class] || !name.length || name.length > 60))) return nil;
    [position getBytes:xyz length:sizeof xyz];
    if (!tlr_position_valid_coordinates(xyz)) return nil;
    NSMutableDictionary *point = [@{@"key":key, @"area":area, @"scene":scene,
        @"package":package, @"time":date, @"position":position} mutableCopy];
    if (favorite) point[@"name"] = name;
    return [point copy];
}

static NSArray *tlr_position_latest_points(NSArray *points, NSUInteger limit) {
    NSArray *sorted = [points sortedArrayUsingDescriptors:@[
        [NSSortDescriptor sortDescriptorWithKey:@"time" ascending:NO],
        [NSSortDescriptor sortDescriptorWithKey:@"key" ascending:YES],
    ]];
    return sorted.count > limit ? [sorted subarrayWithRange:NSMakeRange(0, limit)] : sorted;
}

static NSDictionary *tlr_position_merge(NSDictionary *local, NSDictionary *incoming) {
    NSMutableDictionary *records = [NSMutableDictionary dictionary];
    for (NSDictionary *file in @[incoming, local]) {
        if (![file[@"records"] isKindOfClass:NSArray.class]) continue;
        for (id value in file[@"records"]) {
            NSDictionary *point = tlr_position_clean_point(value, false);
            if (point) records[point[@"key"]] = point;
        }
    }
    NSMutableDictionary *favorites = [local[@"favorites"] mutableCopy];
    id changes = incoming[@"favorites"];
    if ([changes isKindOfClass:NSDictionary.class]) {
        for (NSString *key in changes) {
            id edit = changes[key];
            if (![edit isKindOfClass:NSDictionary.class] || ![edit[@"changed"] isKindOfClass:NSDate.class] ||
                ![edit[@"editor"] isKindOfClass:NSString.class]) continue;
            NSDictionary *point = tlr_position_clean_point(edit[@"point"], true);
            if (edit[@"point"] && ![point[@"key"] isEqual:key]) continue;
            NSDictionary *old = favorites[key];
            NSComparisonResult order = old ? [old[@"changed"] compare:edit[@"changed"]] : NSOrderedAscending;
            if (order == NSOrderedAscending ||
                (order == NSOrderedSame && [old[@"editor"] compare:edit[@"editor"]] == NSOrderedAscending)) {
                NSDate *added = [edit[@"added"] isKindOfClass:NSDate.class] ? edit[@"added"] : edit[@"changed"];
                favorites[key] = point ?
                    @{@"changed":edit[@"changed"], @"editor":edit[@"editor"], @"added":added, @"point":point} :
                    @{@"changed":edit[@"changed"], @"editor":edit[@"editor"]};
            }
        }
    }
    return @{@"version":@2, @"replica":local[@"replica"],
        @"records":tlr_position_latest_points(records.allValues, TLR_POSITION_LIMIT), @"favorites":favorites};
}

static BOOL tlr_position_write_file(NSDictionary *state, NSString *path) {
    if (!path) return NO;
    // XML plists round dates to seconds, which can discard quick consecutive edits.
    NSData *data = [NSPropertyListSerialization dataWithPropertyList:state
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
    return [data writeToFile:path options:NSDataWritingAtomic error:nil];
}

// All local state and file writes use the short lock. iCloud I/O runs outside it.
static void tlr_position_sync_load_locked(void) {
    if (tlr_position_state) return;
    const char *save = getenv("DM_SAVE"), *position_dir = getenv("DM_TLR_POSITION_DIR");
    NSString *directory = position_dir && *position_dir ? @(position_dir) :
        save && *save ? [@(save).stringByStandardizingPath stringByDeletingLastPathComponent] : nil;
    tlr_position_file = [directory stringByAppendingPathComponent:@"tlr-positions.plist"];
    NSDictionary *old = tlr_position_file ? [NSDictionary dictionaryWithContentsOfFile:tlr_position_file] : nil;
    NSString *replica = old[@"replica"];
    if (![replica isKindOfClass:NSString.class] || ![[NSUUID alloc] initWithUUIDString:replica])
        replica = NSUUID.UUID.UUIDString;
    NSDictionary *empty = @{@"version":@2, @"replica":replica, @"records":@[], @"favorites":@{}};
    if ([old[@"version"] isEqual:@2]) {
        tlr_position_state = tlr_position_merge(empty, old);
    } else if ([old[@"version"] isEqual:@1]) {
        NSMutableArray *records = [NSMutableArray array];
        NSMutableDictionary *favorites = [NSMutableDictionary dictionary];
        NSDate *favoriteOrder = [[NSFileManager.defaultManager attributesOfItemAtPath:tlr_position_file error:nil] fileModificationDate] ?: NSDate.date;
        for (NSString *section in @[@"records", @"favorites"]) {
            if (![old[section] isKindOfClass:NSArray.class]) continue;
            BOOL favorite = [section isEqual:@"favorites"];
            for (id entry in old[section]) {
                if (![entry isKindOfClass:NSDictionary.class]) continue;
                NSMutableDictionary *legacy = [entry mutableCopy];
                if (![legacy[@"key"] isKindOfClass:NSString.class] || ![legacy[@"key"] length])
                    legacy[@"key"] = NSUUID.UUID.UUIDString;
                NSDictionary *point = tlr_position_clean_point(legacy, favorite);
                if (!point) continue;
                if (favorite) {
                    favorites[point[@"key"]] = @{@"changed":favoriteOrder, @"editor":replica,
                        @"added":favoriteOrder, @"point":point};
                    favoriteOrder = [favoriteOrder dateByAddingTimeInterval:-.001];
                } else [records addObject:point];
            }
        }
        tlr_position_state = tlr_position_merge(empty, @{@"records":records, @"favorites":favorites});
    } else {
        tlr_position_state = empty;
    }
    if ([tlr_position_state[@"records"] count] || [tlr_position_state[@"favorites"] count])
        tlr_position_dirty = 1;
}

static void tlr_position_sync_once(NSString *cloud) {
    NSFileManager *files = NSFileManager.defaultManager;
    NSError *error = nil;
    if (![files createDirectoryAtPath:cloud withIntermediateDirectories:YES attributes:nil error:&error]) {
        LOG("TLR position sync: cannot open cloud directory: %s", error.localizedDescription.UTF8String);
        return;
    }
    NSString *work = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    if (![files createDirectoryAtPath:work withIntermediateDirectories:NO attributes:nil error:nil]) return;
    NSString *temporary = [work stringByAppendingPathComponent:@"positions.plist"];
    pthread_mutex_lock(&tlr_position_sync_lock);
    tlr_position_sync_load_locked();
    NSString *replica = tlr_position_state[@"replica"];
    NSDictionary *outgoing = tlr_position_dirty != tlr_position_uploaded ? tlr_position_state : nil;
    uint64_t revision = tlr_position_dirty;
    // Persist the migration's replica ID before using it as a cloud filename.
    if (outgoing && !tlr_position_write_file(outgoing, tlr_position_file)) outgoing = nil;
    pthread_mutex_unlock(&tlr_position_sync_lock);

    NSString *own = [replica stringByAppendingPathExtension:@"plist"];
    if (outgoing && tlr_position_write_file(outgoing, temporary)) {
        NSString *path = [cloud stringByAppendingPathComponent:own];
        if (front_save_sync_store(temporary.fileSystemRepresentation, path.fileSystemRepresentation)) {
            tlr_position_uploaded = revision; // Only the serial worker accesses this counter.
            LOG("TLR position sync: published positions and favorites");
        } else {
            LOG("TLR position sync: publish failed; kept local points for retry");
        }
    }

    NSArray *entries = [files contentsOfDirectoryAtPath:cloud error:nil];
    NSMutableSet *peers = [NSMutableSet set];
    for (NSString *entry in entries) {
        NSString *name = entry;
        if ([name hasPrefix:@"."] && [name hasSuffix:@".icloud"])
            name = [[name substringFromIndex:1] stringByDeletingPathExtension];
        if (![name isEqual:own] && [name.pathExtension isEqual:@"plist"] &&
            [[NSUUID alloc] initWithUUIDString:name.stringByDeletingPathExtension]) [peers addObject:name];
    }
    NSMutableArray *received = [NSMutableArray array];
    for (NSString *peer in peers) {
        NSString *path = [cloud stringByAppendingPathComponent:peer];
        NSString *local = [work stringByAppendingPathComponent:peer];
#if !TARGET_OS_IPHONE
        [files startDownloadingUbiquitousItemAtURL:[NSURL fileURLWithPath:path] error:nil];
#endif
        if (save_sync_fetch_timed(path.fileSystemRepresentation, local.fileSystemRepresentation, 3000) != 1) continue;
        NSDictionary *snapshot = [NSDictionary dictionaryWithContentsOfFile:local];
        if ([snapshot[@"version"] isEqual:@2] && [snapshot[@"replica"] isEqual:peer.stringByDeletingPathExtension])
            [received addObject:snapshot];
    }

    pthread_mutex_lock(&tlr_position_sync_lock);
    NSDictionary *merged = tlr_position_state;
    for (NSDictionary *snapshot in received) merged = tlr_position_merge(merged, snapshot);
    if (![merged isEqual:tlr_position_state] && tlr_position_write_file(merged, tlr_position_file)) {
        tlr_position_state = merged;
        atomic_store(&tlr_position_synced, true);
        LOG("TLR position sync: merged cloud positions and favorites");
    }
    pthread_mutex_unlock(&tlr_position_sync_lock);
    [files removeItemAtPath:work error:nil];
}

static void tlr_position_sync_request(void) {
    char path[PATH_MAX];
    if (!tlr_position_available() || !save_sync_cloud_directory("0100AC800D022000", path, sizeof(path))) return;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        tlr_position_sync_queue = dispatch_queue_create("tlr.position-sync", DISPATCH_QUEUE_SERIAL);
        tlr_position_sync_group = dispatch_group_create();
    });
    if (atomic_exchange(&tlr_position_sync_queued, true)) return;
    NSString *cloud = [@(path) stringByAppendingPathComponent:@"positions"];
    dispatch_group_async(tlr_position_sync_group, tlr_position_sync_queue, ^{
        atomic_store(&tlr_position_sync_queued, false);
        @autoreleasepool { tlr_position_sync_once(cloud); }
    });
}

static void tlr_position_sync_flush(void) {
    tlr_position_sync_request();
    dispatch_group_t group = tlr_position_sync_group;
    if (group) dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC));
}

static bool tlr_position_sync_edit(NSDictionary *point, bool favorite, bool remove) {
    point = tlr_position_clean_point(point, favorite);
    if (!point) return false;
    pthread_mutex_lock(&tlr_position_sync_lock);
    tlr_position_sync_load_locked();
    NSDictionary *other;
    if (favorite) {
        NSString *key = point[@"key"], *replica = tlr_position_state[@"replica"];
        NSDictionary *prior = tlr_position_state[@"favorites"][key];
        NSDate *changed = NSDate.date, *previous = prior[@"changed"];
        if (previous && [previous compare:changed] != NSOrderedAscending)
            changed = [previous dateByAddingTimeInterval:.001];
        NSDictionary *edit = remove ? @{@"changed":changed, @"editor":replica} :
            @{@"changed":changed, @"editor":replica, @"added":prior[@"added"] ?: changed, @"point":point};
        other = @{@"favorites":@{key:edit}};
    } else {
        other = @{@"records":@[point]};
    }
    NSDictionary *updated = tlr_position_merge(tlr_position_state, other);
    bool ok = tlr_position_write_file(updated, tlr_position_file);
    if (ok) {
        tlr_position_state = updated;
        tlr_position_dirty++;
    }
    pthread_mutex_unlock(&tlr_position_sync_lock);
    if (ok) tlr_position_sync_request();
    return ok;
}
