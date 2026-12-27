// Observe real grants to the shared inventory. The save transaction never reads this file.
static dispatch_queue_t tlr_acquisition_queue;
static _Atomic bool tlr_acquisition_ready;
static NSURL *tlr_acquisition_file;
static uintptr_t tlr_acquisition_main;
static NSMutableOrderedSet<NSNumber *> *tlr_acquisition_order;
static NSMutableDictionary<NSNumber *, NSNumber *> *tlr_acquisition_counts;
static uint64_t tlr_acquisition_revision;

static void tlr_acquisition_publish(void) {
    if (!tlr_acquisition_order.count) return;
    NSMutableArray *items = [NSMutableArray arrayWithCapacity:tlr_acquisition_order.count];
    for (NSNumber *item in tlr_acquisition_order)
        [items addObject:@{@"id": item, @"quantity": tlr_acquisition_counts[item]}];
    NSDictionary *snapshot = @{@"schema": @1, @"id": NSUUID.UUID.UUIDString,
                               @"updatedAt": @(NSDate.date.timeIntervalSince1970), @"items": items};
    NSError *error = nil;
    NSData *json = [NSJSONSerialization dataWithJSONObject:snapshot options:0 error:&error];
    if (!json || ![json writeToURL:tlr_acquisition_file options:NSDataWritingAtomic error:&error]) {
        LOG("TLR ItemAcquisition: could not publish snapshot: %s", error.localizedDescription.UTF8String);
        return;
    }
    [tlr_acquisition_order removeAllObjects];
    [tlr_acquisition_counts removeAllObjects];
}

static void tlr_acquisition_flush(void) {
    if (atomic_load(&tlr_acquisition_ready))
        dispatch_sync(tlr_acquisition_queue, ^{ tlr_acquisition_publish(); });
}

static void tlr_acquisition_observe(uint64_t *r, int param) {
    uint32_t item = (uint32_t)r[19];
    int quantity = (int32_t)r[param == 1 ? 24 : 20];
    if (param == 2 || param == 4) {
        uint64_t caller;
        if (tlr_rare_read(r[29] + 8, &caller, sizeof(caller))) {
            uintptr_t offset = caller - tlr_acquisition_main;
            // New inventory initialization seeds the default recipe and formations;
            // the load path restores stored key items through the same strict grant.
            if (param == 4 && ((offset >= 0x2757370 && offset <= 0x27573d4) ||
                               offset == 0x2cb78a4 || offset == 0x2cb78d8)) return;
            // Unequipping an accessory returns it to the shared spare slots.
            if (param == 2 && offset == 0x2701970) return;
        }
    }
    if (param == 2 || param == 3) {
        item = (uint32_t)r[20];
        quantity = 1;
        if (param == 3 && (uint32_t)r[0] != 0) return;
        if (item >> 16 != 0x7f) return;
    } else if (item >> 16 < 0x88 || item >> 16 > 0x8b) {
        return;
    }
    if (quantity < 1 || quantity > UINT8_MAX) return;
    dispatch_async(tlr_acquisition_queue, ^{
        NSNumber *key = @(item);
        if (tlr_acquisition_order.count >= 512 && !tlr_acquisition_counts[key]) {
            tlr_acquisition_publish();
            if (tlr_acquisition_order.count >= 512) return;
        }
        [tlr_acquisition_order addObject:key];
        tlr_acquisition_counts[key] = @([tlr_acquisition_counts[key] unsignedLongLongValue] + (unsigned)quantity);
        uint64_t revision = ++tlr_acquisition_revision;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 450 * NSEC_PER_MSEC), tlr_acquisition_queue, ^{
            if (revision == tlr_acquisition_revision) tlr_acquisition_publish();
        });
    });
}

static void tlr_acquisition_init(void) {
    if (!gate_obs_present(OBS_TLR_ITEM_ACQUIRED) || atomic_load(&tlr_acquisition_ready)) return;
    NSURL *directory = tlr_wiki_share_directory();
    if (!directory) return;
    tlr_acquisition_file = [directory URLByAppendingPathComponent:@"acquisition.json"];
    for (int i = 0; i < g_nmod; ++i) {
        if (!strcmp(g_mod[i].name, "main")) { tlr_acquisition_main = (uintptr_t)g_mod[i].base; break; }
    }
    tlr_acquisition_order = [NSMutableOrderedSet orderedSet];
    tlr_acquisition_counts = [NSMutableDictionary dictionary];
    tlr_acquisition_queue = dispatch_queue_create("tlr.item-acquisition",
        dispatch_queue_attr_make_with_autorelease_frequency(DISPATCH_QUEUE_SERIAL, DISPATCH_AUTORELEASE_FREQUENCY_WORK_ITEM));
    atomic_store(&tlr_acquisition_ready, true);
    gate_obs_set(OBS_TLR_ITEM_ACQUIRED, tlr_acquisition_observe);
#if !TARGET_OS_IPHONE
    atexit(tlr_acquisition_flush);
#endif
}
