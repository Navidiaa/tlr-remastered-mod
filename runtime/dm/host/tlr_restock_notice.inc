// Observe only the native city purchase routine, before and after its inventory update.
typedef struct {
    uintptr_t unit;
    uint32_t member, item;
    int held;
} TlrRestockPurchase;

static _Thread_local TlrRestockPurchase tlr_restock_before;
static pthread_mutex_t tlr_member_notice_lock = PTHREAD_MUTEX_INITIALIZER;
static NSMutableDictionary<NSNumber *, NSMutableDictionary<NSNumber *, NSNumber *> *> *tlr_restock_pending;
static NSMutableDictionary<NSNumber *, NSArray<NSNumber *> *> *tlr_weapon_upgrade_pending;
static uint64_t tlr_member_notice_epoch, tlr_restock_latest, tlr_weapon_upgrade_latest;

static void tlr_member_notice_reset_pending(uint64_t epoch) {
    if (tlr_member_notice_epoch == epoch) return;
    tlr_member_notice_epoch = epoch;
    tlr_restock_pending = nil;
    tlr_weapon_upgrade_pending = nil;
    tlr_restock_latest = tlr_weapon_upgrade_latest = 0;
}

static void tlr_restock_observe(uint64_t *registers, int param) {
    uintptr_t unit = registers[8];
    uint32_t member = (uint32_t)registers[19], item = (uint32_t)registers[21];
    uint8_t inventory[0x140];
    if (param == 0) tlr_restock_before = (TlrRestockPurchase){0};
    if (member >= TLR_MATERIAL_UNIT_COUNT || (item >> 16) != 0x8a ||
        !tlr_rare_read(unit, inventory, sizeof(inventory))) return;
    int held = tlr_material_member_held(inventory, item);
    if (param == 0) {
        tlr_restock_before = (TlrRestockPurchase){unit, member, item, held};
        return;
    }

    TlrRestockPurchase before = tlr_restock_before;
    tlr_restock_before = (TlrRestockPurchase){0};
    int added = held - before.held;
    if (before.unit != unit || before.member != member || before.item != item || added <= 0) return;
    @autoreleasepool {
        uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
        pthread_mutex_lock(&tlr_member_notice_lock);
        tlr_member_notice_reset_pending(epoch);
        if (!tlr_restock_pending) tlr_restock_pending = [NSMutableDictionary dictionary];
        NSMutableDictionary *items = tlr_restock_pending[@(member)];
        if (!items) tlr_restock_pending[@(member)] = items = [NSMutableDictionary dictionary];
        items[@(item)] = @([items[@(item)] intValue] + added);
        tlr_restock_latest = now_ns();
        pthread_mutex_unlock(&tlr_member_notice_lock);
    }
}

typedef struct {
    unsigned member, completed;
    uint32_t old_weapon[2];
    uint64_t epoch;
} TlrWeaponUpgrade;

static _Thread_local TlrWeaponUpgrade tlr_weapon_before;

static const uint8_t *tlr_member_notice_data(uintptr_t base) {
    if (!base) for (int i = 0; i < g_nmod; ++i)
        if (!strcmp(g_mod[i].name, "main")) { base = (uintptr_t)g_mod[i].base; break; }
    return base ? tlr_game_data_link((const uint8_t *)base) : NULL;
}

static const uint8_t *tlr_upgrade_weapon(const uint8_t *manager, uint32_t key) {
    if ((key >> 16) != 0x7f) return NULL;
    const uint8_t *weapon = tlr_row(tlr_table(manager, 0x7f), key & 0xffff, 128);
    return weapon && tlr_weapon_type(tlr_table(manager, 0x7e), tlr_table(manager, 0x83), weapon) ? weapon : NULL;
}

static uint32_t tlr_upgrade_equipped_key(const uint8_t *manager, const uint8_t *unit, unsigned slot) {
    const uint8_t *item = tlr_equip_item(manager, unit, (int)slot);
    return item ? (uint32_t)tlr_i32(item) : UINT32_MAX;
}

static void tlr_weapon_upgrade_observe(uint64_t *registers, int phase) {
    if (phase == 1) {
        // Native weapon recipe results in w25 (main hand) and w27 (off hand).
        if (tlr_weapon_before.member == (uint32_t)registers[19])
            tlr_weapon_before.completed = (!!(uint32_t)registers[25]) | ((!!(uint32_t)registers[27]) << 1);
        return;
    }
    TlrWeaponUpgrade before = tlr_weapon_before;
    tlr_weapon_before = (TlrWeaponUpgrade){0};
    unsigned member = (uint32_t)registers[20];
    uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
    if (!member || member >= TLR_MATERIAL_UNIT_COUNT ||
        (phase == 2 && (member != before.member || !before.completed || epoch != before.epoch))) return;
    const uint8_t *link = tlr_member_notice_data(tlr_rare_frame.main_base);
    const uint8_t *manager = link ? tlr_pointer(link + 0x28) : NULL;
    const uint8_t *unit = manager ? tlr_row(tlr_table(manager, 0xf5), member, 0x210) : NULL;
    if (!unit) return;
    if (phase == 0) {
        tlr_weapon_before = (TlrWeaponUpgrade){.member=member, .epoch=epoch,
            .old_weapon={tlr_upgrade_equipped_key(manager, unit, 0), tlr_upgrade_equipped_key(manager, unit, 1)}};
        return;
    }

    @autoreleasepool {
        pthread_mutex_lock(&tlr_member_notice_lock);
        tlr_member_notice_reset_pending(epoch);
        for (unsigned slot = 0; slot < 2; ++slot) {
            if (!(before.completed & (1u << slot))) continue;
            uint32_t current = tlr_upgrade_equipped_key(manager, unit, slot);
            if (current == before.old_weapon[slot] || !tlr_upgrade_weapon(manager, current)) continue;
            if (!tlr_weapon_upgrade_pending) tlr_weapon_upgrade_pending = [NSMutableDictionary dictionary];
            NSNumber *hand = @(member * 2 + slot);
            NSNumber *original = [tlr_weapon_upgrade_pending[hand] firstObject] ?: @(before.old_weapon[slot]);
            if (original.unsignedIntValue != current) tlr_weapon_upgrade_pending[hand] = @[original, @(current)];
            else [tlr_weapon_upgrade_pending removeObjectForKey:hand];
            tlr_weapon_upgrade_latest = now_ns();
        }
        pthread_mutex_unlock(&tlr_member_notice_lock);
    }
}

static uint64_t tlr_member_notice_tick(TlrNativeFrame *frame, NSString *scene, BOOL city, uint64_t now) {
    if (!gate_obs_present(OBS_TLR_RESTOCK) && !gate_obs_present(OBS_TLR_WEAPON_UPGRADE)) return 0;
    static NSString *visible_scene;
    static NSMutableArray<NSArray *> *rows;
    static uint64_t epoch, next_page;
    uint64_t current_epoch = atomic_load(&tlr_tracking_load_epoch);
    if (current_epoch != epoch || (scene.length && ![visible_scene isEqualToString:scene])) {
        if (rows.count || next_page) frame->show = 0;
        rows = nil;
        next_page = 0;
        visible_scene = scene;
        epoch = current_epoch;
    }
    if (!scene.length) return 0;

    pthread_mutex_lock(&tlr_member_notice_lock);
    tlr_member_notice_reset_pending(epoch);
    NSDictionary *batch = nil, *weapons = nil;
    if (city && tlr_restock_pending && now >= tlr_restock_latest + UINT64_C(150000000)) {
        batch = tlr_restock_pending;
        tlr_restock_pending = nil;
    }
    if (tlr_weapon_upgrade_pending && now >= tlr_weapon_upgrade_latest + UINT64_C(150000000)) {
        weapons = tlr_weapon_upgrade_pending;
        tlr_weapon_upgrade_pending = nil;
    }
    pthread_mutex_unlock(&tlr_member_notice_lock);
    if (epoch != atomic_load(&tlr_tracking_load_epoch)) return 0;

    if (weapons.count) {
        const uint8_t *link = tlr_member_notice_data(frame->main_base);
        const uint8_t *manager = link ? tlr_pointer(link + 0x28) : NULL;
        if (manager) {
            if (!rows) rows = [NSMutableArray array];
            for (NSNumber *hand in [weapons.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
                NSArray<NSNumber *> *change = weapons[hand];
                NSString *after = tlr_equip_weapon_name(link, manager, tlr_upgrade_weapon(manager, change[1].unsignedIntValue));
                if (!after.length) continue;
                NSString *before = tlr_equip_weapon_name(link, manager, tlr_upgrade_weapon(manager, change[0].unsignedIntValue));
                NSString *member = tlr_material_member_name(frame->main_base, hand.intValue / 2);
                NSString *slot = hand.intValue & 1 ? @"\u526f\u624b" : @"\u4e3b\u624b";
                NSString *detail = before.length ? [NSString stringWithFormat:@"%@ 换为 %@", before, after] : after;
                NSString *row = [NSString stringWithFormat:@"%@  %@  %@", member, slot, detail];
                [rows addObject:@[row,@YES]];
                LOG("TLR Weapon Upgrade: %s / %s", scene.UTF8String, row.UTF8String);
            }
        }
    }
    if (batch.count) {
        if (!rows) rows = [NSMutableArray array];
        NSDictionary *catalog = tlr_item_catalog()[@"items"];
        for (NSNumber *member in [batch.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            NSString *name = tlr_material_member_name(frame->main_base, member.intValue);
            NSDictionary *items = batch[member];
            for (NSNumber *item in [items.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
                NSString *label = catalog[item.stringValue][@"name"] ?: @"素材";
                NSString *row = [NSString stringWithFormat:@"%@  购入 %@ x%@", name, label, items[item]];
                [rows addObject:@[row,@NO]];
                LOG("TLR Restock: %s / %s", scene.UTF8String, row.UTF8String);
            }
        }
    }
    if (now < next_page) {
        frame->show = 6;
        return next_page;
    }
    next_page = 0;
    if (!rows.count) return 0;

    NSUInteger count = MIN(rows.count, 6);
    frame->count = 0;
    frame->rect_count = 2;
    frame->rects[0] = (TlrNativeRect){390,125,1140,68+36*count,{.012f,.023f,.05f,.88f}};
    frame->rects[1] = (TlrNativeRect){390,125,1140,2,{.68f,.73f,.82f,.9f}};
    BOOL has_restock = NO, has_upgrades = NO;
    for (NSUInteger i = 0; i < count; ++i) {
        if ([rows[i][1] boolValue]) has_upgrades = YES;
        else has_restock = YES;
    }
    NSString *title = has_upgrades ? (has_restock ? @"\u961f\u5458\u66f4\u65b0" : @"\u961f\u5458\u6b66\u5668\u5347\u7ea7") : @"队员补货";
    tlr_frame_line(frame,420,141,1.0f,TLR_GOLD,title);
    for (NSUInteger i = 0; i < count; ++i) {
        NSString *row = rows[i][0];
        float scale = MIN(.90f, 1060 / (30.f * tlr_text_units(row)));
        tlr_frame_line(frame,430,180+36*i,scale,TLR_WHITE,row);
    }
    [rows removeObjectsInRange:NSMakeRange(0, count)];
    frame->show = 6;
    frame->revision++;
    return next_page = now + UINT64_C(5500000000);
}
