// The battle initializer runs before EE is populated. Wait for the first
// enemy HUD draw before reading the roster and starting the display timer.
static _Atomic uint64_t tlr_battle_loot_serial, tlr_battle_loot_active, tlr_battle_loot_ready;

static void tlr_battle_touch_state(bool active) {
    tlr_touch_reset();
#if TARGET_OS_IPHONE
    extern void dm_gamepad_tlr_battle_changed(bool active);
    dm_gamepad_tlr_battle_changed(active);
#endif
}

static void tlr_battle_loot_begin(void) {
    tlr_battle_touch_state(true);
    atomic_store(&tlr_battle_loot_active, atomic_fetch_add(&tlr_battle_loot_serial, 1) + 1);
}

static void tlr_battle_loot_end(void) {
    if (atomic_exchange(&tlr_battle_loot_active, 0)) tlr_battle_touch_state(false);
}

static void tlr_battle_loot_hud_ready(void) {
    uint64_t active = atomic_load(&tlr_battle_loot_active);
    if (active && atomic_load(&tlr_battle_loot_ready) != active)
        atomic_store(&tlr_battle_loot_ready, active);
}

static NSDictionary *tlr_battle_loot_rows(TlrTable roster, NSDictionary *direct, NSDictionary *catalog) {
    NSMutableDictionary *rows = [NSMutableDictionary dictionary];
    if (roster.stride != 724 || roster.count > 80) return rows;
    for (int i = 40; i < roster.count; ++i) {
        const uint8_t *unit = tlr_scale_row(roster, i, 14);
        if (!unit || !unit[0]) continue; // km_is_entry
        NSNumber *config = @(tlr_s16(unit + 0xc));
        NSString *key = config.stringValue;
        NSString *name = catalog[@"battleNames"][key];
        NSArray *drops = direct[config], *dissections = catalog[@"battleDissections"][key];
        if (!name.length || (!drops.count && !dissections.count)) continue;
        NSDictionary *loot = rows[name];
        if (!loot) rows[name] = loot = @{@"direct":[NSMutableOrderedSet orderedSet],
                                         @"capture":[NSMutableOrderedSet orderedSet]};
        [loot[@"direct"] addObjectsFromArray:drops ?: @[]];
        [loot[@"capture"] addObjectsFromArray:dissections ?: @[]];
    }
    return rows;
}

static void tlr_battle_loot_format(TlrNativeFrame *frame, NSDictionary *rows, NSDictionary *items) {
    NSArray *names = [rows.allKeys sortedArrayUsingSelector:@selector(compare:)];
    if (!names.count) return;
    const float left = 540, top = 122, width = 840, padding = 26;
    unsigned columns = names.count > 8 ? 2 : 1;
    unsigned row_count = (unsigned)((names.count + columns - 1) / columns);
    float spacing = MIN(32.f, 420.f / row_count);
    frame->rect_count = 2;
    frame->rects[0] = (TlrNativeRect){left,top,width,54 + spacing*row_count,{.012f,.023f,.05f,.88f}};
    frame->rects[1] = (TlrNativeRect){left,top,width,2,{.99f,.77f,.31f,1}};
    tlr_frame_line(frame,left+padding,top+10,.86f,TLR_GOLD,@"注意：限量素材");
    [names enumerateObjectsUsingBlock:^(NSString *name, NSUInteger index, BOOL *stop) {
        NSMutableString *text = [name mutableCopy];
        NSArray *methods = @[@[@"direct", @"直接掉落"], @[@"capture", @"捕获后分解"]];
        for (NSArray *method in methods) {
            NSOrderedSet *outputs = rows[name][method[0]];
            if (!outputs.count) continue;
            NSMutableArray *labels = [NSMutableArray array];
            for (NSString *item in outputs) [labels addObject:items[item][0]];
            [text appendFormat:@"　%@ %@", method[1], [labels componentsJoinedByString:@"、"]];
        }
        float scale = MIN(MIN(.72f, spacing/32.f), (width/columns - 2*padding) / (32.f * tlr_text_units(text)));
        tlr_frame_line(frame,left+padding+(index/row_count)*(width/columns),top+43+(index%row_count)*spacing,
            scale,TLR_WHITE,text);
    }];
    frame->show = 6;
}

static uintptr_t tlr_battle_loot_tick(uintptr_t base, uint64_t now) {
    static TlrNativeFrame frame;
    static uint64_t displayed, until;
    uint64_t active = atomic_load(&tlr_battle_loot_active);
    if (!base || !active || atomic_load(&tlr_battle_loot_ready) != active) return 0;
    if (active != displayed) {
        displayed = active;
        until = 0;
        frame.count = frame.rect_count = frame.show = 0;
        const uint8_t *manager = tlr_scale_manager();
        if (!manager) return 0;
        NSDictionary *catalog = tlr_field_hud_catalog(), *items = catalog[@"items"];
        NSDictionary *configs = tlr_material_drop_configs((uintptr_t)manager, items);
        NSDictionary *rows = tlr_battle_loot_rows(tlr_table(manager, 0xee), configs, catalog);
        if (!rows.count) return 0;
        frame.main_base = base;
        tlr_battle_loot_format(&frame, rows, items);
        until = now + UINT64_C(10000000000);
        LOG("TLR BattleLoot: showing %lu monster rows for 10 seconds", (unsigned long)rows.count);
    }
    return now < until ? (uintptr_t)&frame : 0;
}
