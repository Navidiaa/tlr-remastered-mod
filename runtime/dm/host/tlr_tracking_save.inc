// TLR tracking and bestiary sidecars live in the native work tree and join its
// clone/swap transaction. Native load completion, never menu reads, restores them.
#import <CommonCrypto/CommonDigest.h>
#include <errno.h>
#include <pthread.h>

static pthread_mutex_t tlr_tracking_save_lock = PTHREAD_MUTEX_INITIALIZER;
static NSMutableDictionary *tlr_tracking_files, *tlr_tracking_pending, *tlr_tracking_reads;
static _Atomic int tlr_tracking_save_enabled;
#ifndef TLR_TRACKING_SAVE_TEST
static void tlr_wiki_tracking_commit(NSArray *requests);
#endif

static NSString *tlr_tracking_digest(NSData *data) {
    if (!data || data.length > 16 * 1024 * 1024) return nil;
    unsigned char bytes[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, bytes);
    NSMutableString *s = [NSMutableString stringWithCapacity:64];
    for (unsigned i = 0; i < sizeof bytes; i++) [s appendFormat:@"%02x", bytes[i]];
    return s;
}
static NSNumber *tlr_tracking_save_slot(NSString *path) {
    NSString *name = path.lastPathComponent;
    if (name.length != 10 || ![name hasPrefix:@"savegame"]) return nil;
    unichar a = [name characterAtIndex:8], b = [name characterAtIndex:9];
    if (a < '0' || a > '9' || b < '0' || b > '9') return nil;
    return @((a - '0') * 10 + b - '0');
}
static NSString *tlr_tracking_sidecar(NSString *work, NSNumber *slot) {
    return [[work stringByAppendingPathComponent:@".tlr-mod"] stringByAppendingPathComponent:
            [NSString stringWithFormat:@"tracking-%02d.json", slot.intValue]];
}
static NSString *tlr_bestiary_kills_sidecar(NSString *work, NSNumber *slot) {
    return [[work stringByAppendingPathComponent:@".tlr-mod"] stringByAppendingPathComponent:
            [NSString stringWithFormat:@"bestiary-%02d.json", slot.intValue]];
}
void dm_fs_observe_open(int fd, const char *path, const char *work) {
    if (!atomic_load(&tlr_tracking_save_enabled)) return;
    @autoreleasepool {
        NSString *p = [NSString stringWithUTF8String:path], *w = [NSString stringWithUTF8String:work];
        NSNumber *slot = tlr_tracking_save_slot(p);
        pthread_mutex_lock(&tlr_tracking_save_lock);
        if (slot) tlr_tracking_files[@(fd)] = @{@"path":p, @"work":w, @"slot":slot, @"coverage":[NSMutableIndexSet indexSet]};
        else [tlr_tracking_files removeObjectForKey:@(fd)];
        pthread_mutex_unlock(&tlr_tracking_save_lock);
    }
}
void dm_fs_observe_read(int fd, int64_t off, size_t size) {
    if (!atomic_load(&tlr_tracking_save_enabled) || off < 0 || !size) return;
    @autoreleasepool {
        pthread_mutex_lock(&tlr_tracking_save_lock);
        NSDictionary *f = tlr_tracking_files[@(fd)];
        if (f) {
            NSData *data = [NSData dataWithContentsOfFile:f[@"path"]];
            NSString *sha = tlr_tracking_digest(data);
            NSMutableIndexSet *coverage = f[@"coverage"];
            if (sha && (uint64_t)off <= data.length && size <= data.length - (NSUInteger)off)
                [coverage addIndexesInRange:NSMakeRange((NSUInteger)off, size)];
            // Support chunked reads too; a prefix alone cannot become a candidate.
            if (sha && [coverage containsIndexesInRange:NSMakeRange(0, data.length)]) tlr_tracking_reads[f[@"slot"]] =
                @{@"sha":sha, @"work":f[@"work"], @"path":f[@"path"]};
        }
        pthread_mutex_unlock(&tlr_tracking_save_lock);
    }
}
void dm_fs_observe_write(int fd) {
    if (!atomic_load(&tlr_tracking_save_enabled)) return;
    @autoreleasepool {
        pthread_mutex_lock(&tlr_tracking_save_lock);
        NSDictionary *f = tlr_tracking_files[@(fd)];
        if (f && !tlr_tracking_pending[f[@"path"]]) {
            NSData *snapshot = tlr_tracking_export();
            NSData *kills = tlr_bestiary_kills_export();
            tlr_tracking_pending[f[@"path"]] =
                @{@"file":f, @"data":snapshot ? [snapshot copy] : [NSData data],
                  @"kills":kills ? [kills copy] : [NSData data]};
        }
        pthread_mutex_unlock(&tlr_tracking_save_lock);
    }
}
void dm_fs_observe_close(int fd) {
    if (!atomic_load(&tlr_tracking_save_enabled)) return;
    pthread_mutex_lock(&tlr_tracking_save_lock);
    [tlr_tracking_files removeObjectForKey:@(fd)];
    pthread_mutex_unlock(&tlr_tracking_save_lock);
}
int dm_fs_observe_prepare(const char *work) {
    if (!atomic_load(&tlr_tracking_save_enabled)) return 0;
    @autoreleasepool {
        NSString *w = [NSString stringWithUTF8String:work];
        int result = 0;
        pthread_mutex_lock(&tlr_tracking_save_lock);
        for (NSDictionary *p in tlr_tracking_pending.allValues) {
            NSDictionary *f = p[@"file"];
            if (![f[@"work"] isEqualToString:w]) continue;
            NSString *sha = tlr_tracking_digest([NSData dataWithContentsOfFile:f[@"path"]]);
            id payload = [NSJSONSerialization JSONObjectWithData:p[@"data"] options:0 error:NULL];
            id kills = [NSJSONSerialization JSONObjectWithData:p[@"kills"] options:0 error:NULL];
            if (!sha || ![payload isKindOfClass:NSDictionary.class] || ![kills isKindOfClass:NSDictionary.class]) { result = EIO; break; }
            NSArray *records = @[
                @{@"version":@1, @"slot":f[@"slot"], @"sha256":sha, @"tracking":payload},
                @{@"version":@1, @"slot":f[@"slot"], @"sha256":sha, @"bestiary":kills}];
            NSArray *paths = @[tlr_tracking_sidecar(w, f[@"slot"]), tlr_bestiary_kills_sidecar(w, f[@"slot"])];
            for (unsigned i=0;i<records.count;i++) {
                NSData *json = [NSJSONSerialization dataWithJSONObject:records[i] options:0 error:NULL];
                NSString *path = paths[i];
                NSError *error = nil;
                if (!json || ![[NSFileManager defaultManager] createDirectoryAtPath:path.stringByDeletingLastPathComponent
                        withIntermediateDirectories:YES attributes:nil error:&error] ||
                    ![json writeToFile:path options:NSDataWritingAtomic error:&error]) {
                    result = error.code == NSFileWriteOutOfSpaceError ? ENOSPC : EIO; break;
                }
            }
            // Both sidecars must prepare successfully before the native work
            // tree is committed. Partial staging is discarded by FS rollback.
            if (result) break;
        }
        pthread_mutex_unlock(&tlr_tracking_save_lock);
        return result;
    }
}
void dm_fs_observe_finish(const char *work, int success) {
    if (!atomic_load(&tlr_tracking_save_enabled)) return;
    @autoreleasepool {
        NSString *w = [NSString stringWithUTF8String:work];
        pthread_mutex_lock(&tlr_tracking_save_lock);
        for (NSString *key in [tlr_tracking_pending.allKeys copy]) {
            NSDictionary *pending = tlr_tracking_pending[key];
            if (![pending[@"file"][@"work"] isEqualToString:w]) continue;
#ifndef TLR_TRACKING_SAVE_TEST
            if (success) {
                NSDictionary *state = [NSJSONSerialization JSONObjectWithData:pending[@"data"] options:0 error:NULL];
                tlr_wiki_tracking_commit(state[@"wikiRequests"]);
            }
#endif
            [tlr_tracking_pending removeObjectForKey:key];
        }
        // A rollback replaces the work inode tree. Never reuse candidates for it.
        if (!success) for (NSNumber *key in [tlr_tracking_reads.allKeys copy])
            if ([tlr_tracking_reads[key][@"work"] isEqualToString:w])
                [tlr_tracking_reads removeObjectForKey:key];
        pthread_mutex_unlock(&tlr_tracking_save_lock);
    }
}
static void tlr_tracking_native_load_complete(int slot, int success) {
    if (!atomic_load(&tlr_tracking_save_enabled) || !success) return;
    @autoreleasepool {
        NSData *restore = nil, *kills_restore = nil;
        pthread_mutex_lock(&tlr_tracking_save_lock);
        NSDictionary *f = tlr_tracking_reads[@(slot)];
        if (f) {
            NSData *raw = [NSData dataWithContentsOfFile:tlr_tracking_sidecar(f[@"work"], @(slot))];
            id record = raw ? [NSJSONSerialization JSONObjectWithData:raw options:0 error:NULL] : nil;
            if ([record isKindOfClass:[NSDictionary class]] && [record[@"version"] isEqual:@1] &&
                [record[@"slot"] isEqual:@(slot)] && [record[@"sha256"] isEqual:f[@"sha"]] &&
                [record[@"tracking"] isKindOfClass:[NSDictionary class]])
                restore = [NSJSONSerialization dataWithJSONObject:record[@"tracking"] options:0 error:NULL];
            NSData *kills_raw = [NSData dataWithContentsOfFile:tlr_bestiary_kills_sidecar(f[@"work"], @(slot))];
            id kills_record = kills_raw ? [NSJSONSerialization JSONObjectWithData:kills_raw options:0 error:NULL] : nil;
            if ([kills_record isKindOfClass:NSDictionary.class] && [kills_record[@"version"] isEqual:@1] &&
                [kills_record[@"slot"] isEqual:@(slot)] && [kills_record[@"sha256"] isEqual:f[@"sha"]] &&
                [kills_record[@"bestiary"] isKindOfClass:NSDictionary.class])
                kills_restore = [NSJSONSerialization dataWithJSONObject:kills_record[@"bestiary"] options:0 error:NULL];
        }
        [tlr_tracking_reads removeAllObjects];
        pthread_mutex_unlock(&tlr_tracking_save_lock);
        // Old, missing, mismatched and damaged sidecars deliberately load an empty list.
        tlr_tracking_import(restore);
        tlr_bestiary_kills_import(kills_restore);
        LOG("TLR Tracking: validated native load slot=%d sidecar=%s", slot, restore ? "matched" : "empty");
        LOG("TLR BestiaryKills: validated native load slot=%d sidecar=%s", slot, kills_restore ? "matched" : "empty");
    }
}
#ifndef TLR_TRACKING_SAVE_TEST
static void (*tlr_tracking_did_load)(int slot, bool success);

// t_union_param is serialized in saves. Refresh values previously clipped by
// the menu calculator using the same t_unit_param formation attributes.
static void tlr_refresh_capped_union_stats(void) {
    const uint8_t *manager = tlr_scale_manager();
    if (!manager) return;
    TlrTable unions = tlr_table(manager, 0xed), units = tlr_table(manager, 0xf5);
    const int offsets[] = {0x18, 0x1c, 0x20};
    const int prior_caps[] = {9999, 999, 999};
    for (int slot = 0; slot < 8; ++slot) {
        uint8_t *row = (uint8_t *)tlr_row(unions, slot, 88);
        if (!row || !row[0]) continue;
        bool clipped = false;
        for (int i = 0; i < 3; ++i) clipped |= tlr_u16(row + offsets[i]) == prior_caps[i];
        if (!clipped) continue;
        int total[3] = {0};
        bool valid = true;
        for (int member = 0; member < 5; ++member) {
            int id = tlr_s16(row + 0xe + 2 * member);
            if (id < 0) continue;
            const uint8_t *unit = tlr_row(units, id, 528);
            if (!unit) { valid = false; break; }
            for (int i = 0; i < 3; ++i) total[i] += tlr_s16(unit + 0xbc + 2 * i);
        }
        if (!valid) continue;
        for (int i = 0; i < 3; ++i) {
            uint8_t *base = row + offsets[i];
            int previous = tlr_u16(base);
            if (previous != prior_caps[i] || total[i] <= previous) continue;
            uint16_t value = MIN(total[i], i == 0 ? UINT16_MAX : 9999);
            if (tlr_u16(base + 2) == previous) memcpy(base + 2, &value, sizeof value);
            memcpy(base, &value, sizeof value);
            LOG("TLR union stats: restored slot=%d attribute=%d from %d to %u", slot, i, previous, (unsigned)value);
        }
    }
}

static void tlr_tracking_load_observe(uint64_t *registers, int param) {
    (void)param;
    uint8_t slot = 0;
    if (!registers[19]) return;
    memcpy(&slot, (const void *)(uintptr_t)registers[19], sizeof slot);
    bool success = (registers[0] & 1) != 0;
    if (success) tlr_refresh_capped_union_stats();
    tlr_tracking_native_load_complete(slot, success);
    if (tlr_tracking_did_load) tlr_tracking_did_load(slot, success);
}
static void tlr_tracking_save_init(void) {
    if (strcmp(dm_main_build(), "3a8d0f8ee79cf08a48e975dbcb8de5ff") || !gate_obs_present(42)) return;
    tlr_tracking_files = [NSMutableDictionary dictionary];
    tlr_tracking_pending = [NSMutableDictionary dictionary];
    tlr_tracking_reads = [NSMutableDictionary dictionary];
    gate_obs_set(42, tlr_tracking_load_observe);
    atomic_store(&tlr_tracking_save_enabled, 1);
}
#endif
