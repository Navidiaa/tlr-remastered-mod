// Snapshot the inventories that the game's loot distribution has already updated.
static NSDictionary *tlr_material_stock(uintptr_t manager, NSDictionary *needs) {
    TlrTable table;
    if (!manager || !tlr_rare_table(manager, 0xe9, 12, &table)) return nil;
    NSMutableData *rows = [NSMutableData dataWithLength:(size_t)table.count * table.stride];
    if (!tlr_rare_read((uintptr_t)table.data, rows.mutableBytes, rows.length)) return nil;

    const uint8_t *data = rows.bytes;
    NSMutableDictionary *stock = [NSMutableDictionary dictionaryWithCapacity:needs.count];
    for (int i = 0; i < table.count; i++) {
        const uint8_t *row = data + (size_t)i * table.stride;
        NSString *key = [@(tlr_i32(row)) stringValue];
        if (needs[key]) stock[key] = @(row[4]);
    }
    return stock;
}

static int tlr_material_member_held(const uint8_t *unit, uint32_t key) {
    int held = 0;
    for (int slot = 0; slot < 8; slot++) {
        const uint8_t *item = unit + 0xfc + 8 * slot;
        if ((uint32_t)tlr_i32(item) == key) held += MAX(0, (int8_t)item[4]);
    }
    return held;
}

// Both hands share the member's stock. Negative native deficits are surplus.
static BOOL tlr_material_member_remaining(const uint8_t *unit, uint32_t key, int *remaining) {
    BOOL found = NO;
    *remaining = 0;
    for (int hand = 0; hand < 2; ++hand) {
        const uint8_t *request = unit + (hand ? 0x180 : 0x158);
        for (int i = 0; i < 4; ++i, request += 8) {
            if ((uint32_t)tlr_i32(request) != key) continue;
            found = YES;
            *remaining += (int8_t)request[4];
        }
    }
    return found;
}

static NSDictionary *tlr_material_progress(uintptr_t base, NSDictionary *needs) {
    if (!base || !needs.count) return @{};
    const uint8_t *manager = tlr_skill_manager((const uint8_t *)base);
    TlrTable units;
    BOOL haveUnits = manager && tlr_rare_table((uintptr_t)manager, 0xf5, 0x210, &units);
    NSMutableDictionary *unitRows = [NSMutableDictionary dictionary];
    NSMutableDictionary *progress = [NSMutableDictionary dictionaryWithCapacity:needs.count];
    NSDictionary *stock = nil;
    BOOL triedStock = NO;

    for (NSString *item in needs) {
        NSDictionary *goals = needs[item];
        NSMutableDictionary *memberStock = [NSMutableDictionary dictionary];
        NSMutableDictionary *memberGoals = [NSMutableDictionary dictionary];
        long long missing = 0, publicGoal = 0;
        BOOL known = YES;
        for (NSString *source in goals) {
            if ([source isEqualToString:tlr_material_wiki_source]) continue;
            int goal = [goals[source] intValue];
            int member = tlr_material_source_index(source, tlr_material_member_prefix, TLR_MATERIAL_UNIT_COUNT);
            if (member < 0) {
                publicGoal += goal;
                continue;
            }
            id savedRow = unitRows[source];
            if (!savedRow) {
                uint8_t row[0x210];
                savedRow = haveUnits && tlr_rare_row(units, member, row)
                    ? [NSData dataWithBytes:row length:sizeof(row)] : NSNull.null;
                unitRows[source] = savedRow;
            }
            if (savedRow == NSNull.null) { known = NO; continue; }
            const uint8_t *unit = [savedRow bytes];
            if (!unit[1]) { known = NO; continue; } // Unit is not in the recruited roster.
            uint32_t key = (uint32_t)item.intValue;
            int held = tlr_material_member_held(unit, key);
            memberStock[source] = @(held);
            int remaining;
            if (tlr_material_member_remaining(unit, key, &remaining)) {
                memberGoals[source] = @(MAX(0, held + remaining));
                missing += MAX(0, remaining);
            }
        }
        publicGoal = MAX(publicGoal, [goals[tlr_material_wiki_source] longLongValue]);
        NSMutableDictionary *row = [NSMutableDictionary dictionary];
        if (publicGoal) {
            if (!triedStock) {
                stock = tlr_material_stock((uintptr_t)manager, needs);
                triedStock = YES;
            }
            row[@"publicGoal"] = @(publicGoal);
            if (stock) {
                int held = [stock[item] intValue];
                row[@"publicHeld"] = @(held);
                // All recipes share this stock. Apply it once against their total.
                missing += MAX(0, publicGoal - held);
            } else {
                known = NO;
            }
        }
        row[@"members"] = memberStock;
        row[@"memberGoals"] = memberGoals;
        if (known) {
            row[@"missing"] = @(missing);
            if (!publicGoal && !memberGoals.count && memberStock.count) row[@"ended"] = @YES;
        }
        progress[item] = row;
    }
    return progress;
}

static NSDictionary *tlr_material_live_progress(uintptr_t base, NSDictionary *needs) {
    static NSDictionary *previous, *progress;
    static uintptr_t previousBase;
    static uint64_t nextRefresh, previousEpoch;
    uint64_t now = now_ns(), epoch = atomic_load(&tlr_tracking_load_epoch);
    if (previous != needs || previousBase != base || previousEpoch != epoch || now >= nextRefresh) {
        progress = tlr_material_progress(base, needs);
        previous = needs;
        previousBase = base;
        previousEpoch = epoch;
        nextRefresh = now + UINT64_C(100000000);
    }
    return progress;
}

static NSString *tlr_material_progress_text(NSDictionary *row) {
    if ([row[@"ended"] boolValue]) return @"\u5df2\u7ed3\u675f";
    NSNumber *missing = row[@"missing"];
    if (!missing) return @"\u2014";
    return missing.longLongValue ? [NSString stringWithFormat:@"\u7f3a %@", missing] : @"\u5df2\u9f50";
}
