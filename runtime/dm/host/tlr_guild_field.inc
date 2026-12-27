// Switch 1.0.1. Match the commission desk's live eligibility and objective counters.
static NSDictionary *tlr_field_guild_progress(uintptr_t owner, uintptr_t manager) {
    int32_t story;
    TlrTable definitions, records, defeats, stock, members;
    // main+0x2859D30(0) reads the field owner's story variable at +0xb80.
    if (!tlr_rare_read(owner + 0xb80, &story, sizeof(story)) || story < 0 ||
        !tlr_rare_table(manager, 0x9a, 88, &definitions) || definitions.count != 201 ||
        !tlr_rare_table(manager, 0xe2, 4, &records) || records.count != definitions.count ||
        !tlr_rare_table(manager, 0xe5, 4, &defeats) || defeats.count != 424 ||
        !tlr_rare_table(manager, 0xe9, 12, &stock) || stock.count > 4096) return nil;

    uint8_t tasks[201][88], progress[201][4], kill_rows[424][4];
    NSMutableData *bag_rows = [NSMutableData dataWithLength:(size_t)stock.count * stock.stride];
    if (!tlr_rare_read((uintptr_t)definitions.data, tasks, sizeof(tasks)) ||
        !tlr_rare_read((uintptr_t)records.data, progress, sizeof(progress)) ||
        !tlr_rare_read((uintptr_t)defeats.data, kill_rows, sizeof(kill_rows)) ||
        !tlr_rare_read((uintptr_t)stock.data, bag_rows.mutableBytes, bag_rows.length)) return nil;

    NSMutableDictionary *bag = [NSMutableDictionary dictionary];
    const uint8_t *stock_data = bag_rows.bytes;
    for (int i = 0; i < stock.count; ++i) {
        const uint8_t *row = stock_data + i * stock.stride;
        if (row[4]) bag[@((uint32_t)tlr_i32(row))] = @(row[4]);
    }
    int kill_count[424] = {0};
    for (int i = 0; i < defeats.count; ++i) {
        int type = tlr_s16(kill_rows[i]);
        if (type >= 0 && type < defeats.count) kill_count[type] = tlr_u16(kill_rows[i] + 2);
    }

    NSMutableDictionary *kills[2] = {[NSMutableDictionary dictionary], [NSMutableDictionary dictionary]};
    NSMutableDictionary *items[2] = {[NSMutableDictionary dictionary], [NSMutableDictionary dictionary]};
    for (int i = 0; i < definitions.count; ++i) {
        const uint8_t *task = tasks[i];
        if (tlr_u16(progress[i]) != i || progress[i][3]) continue;
        int min_story = tlr_i32(task + 0xc), max_story = tlr_i32(task + 0x10);
        int prerequisite = tlr_s16(task + 0x20);
        if (!progress[i][2] && max_story && story > max_story) continue;
        BOOL locked = !progress[i][2] && (story < min_story ||
            (prerequisite >= 0 && !bag[@(0x880000u | (unsigned)prerequisite)]));
        if (task[0x38] == 1) {
            int type = tlr_s16(task + 0x3a);
            if (type < 0 || type >= defeats.count) continue;
            int remaining = tlr_u16(task + 0x3c) - kill_count[type];
            NSNumber *key = @(type);
            if (remaining > [kills[locked][key] intValue]) kills[locked][key] = @(remaining);
        } else if (task[0x38] == 2) {
            uint32_t item = (uint32_t)tlr_i32(task + 0x40);
            if (item >> 16 != 0x8a) continue;
            NSNumber *key = @(item);
            int quantity = tlr_u16(task + 0x48);
            if (quantity > [items[locked][key] intValue]) items[locked][key] = @(quantity);
        }
    }
    if (items[0].count || items[1].count) {
        // main+0x2716EF0 counts the shared bag and all recruited members' material slots.
        NSMutableData *rows = nil;
        if (tlr_rare_table(manager, 0xf5, 0x210, &members) && members.count <= 512)
            rows = [NSMutableData dataWithLength:(size_t)members.count * members.stride];
        if (rows && tlr_rare_read((uintptr_t)members.data, rows.mutableBytes, rows.length)) {
            const uint8_t *units = rows.bytes;
            for (int i = 0; i < members.count; ++i) {
                const uint8_t *unit = units + i * members.stride;
                if (unit[1] != 1) continue;
                for (int slot = 0; slot < 8; ++slot) {
                    const uint8_t *held = unit + 0xfc + 8 * slot;
                    NSNumber *key = @((uint32_t)tlr_i32(held));
                    if (items[0][key] || items[1][key]) bag[key] = @([bag[key] intValue] + (int8_t)held[4]);
                }
            }
            for (NSMutableDictionary *goals in @[items[0], items[1]]) {
                for (NSNumber *key in goals.allKeys) {
                    int remaining = [goals[key] intValue] - [bag[key] intValue];
                    if (remaining > 0) goals[key] = @(remaining);
                    else [goals removeObjectForKey:key];
                }
            }
        } else {
            [items[0] removeAllObjects];
            [items[1] removeAllObjects];
        }
    }
    return @{@"kills": kills[0], @"items": items[0], @"lockedKills": kills[1], @"lockedItems": items[1]};
}
