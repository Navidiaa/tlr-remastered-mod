// Inline equipment upgrade progress on the game's native Unit Info page.
// The table indices and row layouts match TLRSkillXP's original item lookup.
static TlrNativeFrame tlr_equip_frame;
static uintptr_t tlr_equip_panel;
static uint64_t tlr_equip_seen;
static float tlr_text_units(NSString *text);

static void tlr_equip_observe(uint64_t *registers, int param) {
    (void)param;
    tlr_equip_panel = registers[19];
    tlr_equip_seen = now_ns();
    static int last_mode = -1;
    uint8_t mode[2];
    if (tlr_rare_read(tlr_equip_panel + 0x2a8, mode, 2) && mode[0] != last_mode) {
        LOG("TLR UnitInfo: controller=%p mode=%u next=%u", (void *)tlr_equip_panel, mode[0], mode[1]);
        last_mode = mode[0];
    }
    tlr_item_sources_input(registers);
}

static const uint8_t *tlr_equip_item(const uint8_t *manager, const uint8_t *unit, int slot) {
    int inventory_id = tlr_s16(unit + 0xa2 + 2 * slot);
    if (slot && inventory_id == tlr_s16(unit + 0xa2)) return NULL;
    return tlr_row(tlr_table(manager, 0xf2), inventory_id, 0xc0);
}

static NSString *tlr_equip_remaining(const uint8_t *manager, const uint8_t *item) {
    if (!item) return nil;
    uint32_t key = (uint32_t)tlr_i32(item);
    int level = (int8_t)item[8];
    if ((key >> 16) != 0x7f || level < -9 || level > 9) return nil;
    const uint8_t *definition = tlr_row(tlr_table(manager, 0x7f), key & 0xffff, 0x80);
    if (!definition) return nil;
    int curve_id = tlr_s16(definition + 0x36);
    const uint8_t *curve = tlr_row(tlr_table(manager, 0x81), curve_id, 0x98);
    if (!curve) return nil;
    if (level == 9) return @"MAX";
    // Each native curve entry is eight bytes. The PC mod first packed the
    // first u32 from all 19 entries, then selected the next level's entry.
    int threshold = tlr_i32(curve + 8 * (level + 10));
    int experience = tlr_i32(item + 4);
    if (threshold < 0 || experience < 0) return nil;
    return [@(MAX(0, threshold - experience)) stringValue];
}

static const uint8_t *tlr_equip_next_weapon(const uint8_t *manager, const uint8_t *unit,
                                            const uint8_t *item, int slot) {
    uint32_t current = item ? (uint32_t)tlr_i32(item) : UINT32_MAX;
    if (current >> 16 != 0x7f) return NULL;
    // City equipment processing consumes the selected per-hand recipe.
    // The route goal at +0x13c/+0x148 can be several upgrades farther away.
    uint32_t recipe = (uint32_t)tlr_i32(unit + 0x140 + 12 * slot);
    unsigned table = recipe >> 16;
    if (table != 0x98 && table != 0x99) return NULL;
    const uint8_t *row = tlr_row(tlr_table(manager, table), recipe & 0xffff, table == 0x98 ? 52 : 48);
    if (!row) return NULL;
    uint32_t result = (uint32_t)tlr_i32(row);
    if (result >> 16 != 0x7f || result == current) return NULL;
    const uint8_t *weapon = tlr_row(tlr_table(manager, 0x7f), result & 0xffff, 0x80);
    return weapon && !weapon[0x22] && tlr_weapon_type(tlr_table(manager, 0x7e),
                                                    tlr_table(manager, 0x83), weapon) ? weapon : NULL;
}

static NSString *tlr_equip_weapon_name(const uint8_t *link, const uint8_t *manager,
                                       const uint8_t *weapon) {
    if (!weapon) return nil;
    const uint8_t *word = tlr_row(tlr_table(manager, 0x25), tlr_s16(weapon), 20);
    if (!word) return nil;
    int id = tlr_i32(word), count = tlr_i32(link + 0x40);
    uintptr_t texts = (uintptr_t)tlr_pointer(link + 0x38);
    if (!texts || count <= 0 || count > TLR_WEAPON_TEXT_ID_LIMIT || id < 0 || id >= count) return nil;
    NSString *name = tlr_rare_text(texts, count, id);
    if (!name.length) return nil;
    const uint16_t *tags = gate_obs_present(OBS_TLR_WEAPON_NAME) ? tlr_weapon_name_tags(link, count) : NULL;
    uint16_t marker = tags ? tlr_weapon_marker(tags[id]) : 0;
    return marker ? [NSString stringWithFormat:@"%@ %C", name, marker] : name;
}

static NSString *tlr_equip_target_name(const uint8_t *link, const uint8_t *manager,
                                       const uint8_t *unit, const uint8_t *item, int slot) {
    return tlr_equip_weapon_name(link, manager, tlr_equip_next_weapon(manager, unit, item, slot));
}

static void tlr_unit_focus_observe(uint64_t *registers, int param) {
    (void)param;
    // The race setter has the selected unit in x21 and its native text array in x2.
    const uint8_t *unit = (const uint8_t *)registers[21];
    const uint8_t *race = (const uint8_t *)registers[2];
    if (!unit || unit[1] != 1 || !race) return;
    unsigned focus = unit[0x1a2]; // km_aim_type
    static const uint16_t suffixes[][7] = {
        {' ', 0x00b7, ' ', 0x5747, 0x8861, 0x503e, 0x5411},
        {' ', 0x00b7, ' ', 0x7269, 0x7406, 0x503e, 0x5411},
        {' ', 0x00b7, ' ', 0x672f, 0x6cd5, 0x503e, 0x5411},
    };
    if (!focus || focus > sizeof(suffixes) / sizeof(suffixes[0])) return;

    int bytes = tlr_i32(race + 8);
    if (bytes <= 0 || bytes > tlr_i32(race + 12)) return;
    static _Thread_local uint16_t buffer[TLR_NATIVE_TEXT_CAPACITY];
    const uint16_t *suffix = suffixes[focus - 1];
    size_t words = sizeof(suffixes[0]) / sizeof(suffixes[0][0]);
    size_t size = tlr_native_text_append(tlr_pointer(race), (size_t)bytes, suffix, words, buffer);
    if (size <= 2 * (words + 2)) return;

    // The native setter copies the replacement before returning.
    static _Thread_local struct {
        const uint16_t *text;
        uint32_t bytes, capacity;
    } replacement;
    replacement.text = buffer;
    replacement.bytes = replacement.capacity = (uint32_t)size;
    registers[2] = (uintptr_t)&replacement;
}

// The game's actual awakening flag and percentage rewards are independent of
// the six forbidden arts counted by the class-route requirement.
static void tlr_awakening_biography(TlrNativeFrame *frame, const uint8_t *link,
                                    const uint8_t *manager, const uint8_t *unit) {
    int battle_id = tlr_u16(unit + 6);
    static int last_battle_id = -1, last_awakened = -1;
    if (battle_id != last_battle_id || unit[0x20a] != last_awakened) {
        LOG("TLR AwakeningStatus: battle_unit=%d awakened=%u", battle_id, unit[0x20a]);
        last_battle_id = battle_id; last_awakened = unit[0x20a];
    }
    if (unit[0x20a] != 1) return;
    TlrTable rewards = tlr_table(manager, 0x12a);
    if (rewards.stride != 8 || rewards.count < 1 || rewards.count > 64) return;
    const uint8_t *reward = NULL;
    for (int i = 0; i < rewards.count; i++) {
        const uint8_t *row = tlr_row(rewards, i, 8);
        if (row && tlr_s16(row) == battle_id) { reward = row; break; }
    }
    if (!reward) return;
    const uint8_t *character = tlr_row(tlr_table(manager, 0x106), tlr_u16(unit + 4), 128);
    if (!character) return;
    const uint8_t *word = tlr_row(tlr_table(manager, 9), tlr_s16(character + 2), 8);
    if (!word) return;
    const uint8_t *texts = tlr_pointer(link + 0x38);
    int id = tlr_i32(word), text_count = tlr_i32(link + 0x40);
    if (!texts || id < 0 || id >= text_count || text_count > 200000) return;
    const uint8_t *entry = texts + 16 * id;
    const uint8_t *text = tlr_pointer(entry);
    int bytes = tlr_i32(entry + 8);
    if (!text || bytes < 4 || bytes > sizeof(frame->biography) || bytes % 2) return;
    static NSString *const names[] = {@"HP", @"AP", @"\u529b\u91cf", @"\u667a\u529b", @"\u901f\u5ea6"};
    NSMutableArray *bonuses = [NSMutableArray array];
    for (int i = 0; i < 5; i++) if (reward[2 + i])
        [bonuses addObject:[NSString stringWithFormat:@"%@+%u%%", names[i], reward[2 + i]]];
    if (!bonuses.count) return;
    NSString *caption = [NSString stringWithFormat:@"\u5df2\u89c9\u9192\uff08%@\uff09", [bonuses componentsJoinedByString:@"\u3001"]];
    if (caption.length > 250) return;
    [caption getCharacters:frame->awakening_text range:NSMakeRange(0, caption.length)];
    frame->awakening_text[caption.length] = 0xe003;
    memcpy(frame->biography, text, bytes);
    memcpy(frame->awakening_text + caption.length + 1, text, bytes);
    frame->biography_bytes = bytes;
    frame->awakening_bytes = bytes + 2 * (uint32_t)(caption.length + 1);
}

static uintptr_t tlr_equip_tick(void) {
    TlrNativeFrame *frame = &tlr_equip_frame;
    frame->show = frame->count = frame->rect_count = 0;
    frame->biography_bytes = frame->awakening_bytes = 0;
    if (!tlr_equip_panel || now_ns() - tlr_equip_seen > UINT64_C(100000000)) return 0;
    unsigned char panel[0x320];
    if (!tlr_rare_read(tlr_equip_panel, panel, sizeof(panel))) return 0;
    if (panel[0x2a8] != 0 || panel[0x2a9] != 0) return 0;
    int row = tlr_i32(panel + 0x2f4), count = tlr_i32(panel + 0x2b8);
    uintptr_t commands = (uintptr_t)tlr_pointer(panel + 0x2b0);
    uint8_t command = 0xff;
    if (row < 0 || row >= count || count < 1 || count > 8 || !commands ||
        !tlr_rare_read(commands + row, &command, 1)) return 0;
    if (!frame->main_base) for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main")) { frame->main_base = (uintptr_t)g_mod[i].base; break; }
    const uint8_t *link = frame->main_base ? tlr_game_data_link((const uint8_t *)frame->main_base) : NULL;
    const uint8_t *manager = link ? tlr_pointer(link + 0x28) : NULL;
    // +0x228 belongs to a different Unit Info subview and remains stale when
    // LB/RB changes the selected unit. Follow the menu's live unit-index list.
    int selected_slot = -1, unit_id = -1;
    int unit_count = tlr_i32(panel + 0x300);
    uintptr_t unit_indices = (uintptr_t)tlr_pointer(panel + 0x2f8);
    if (!unit_indices || unit_count < 1 || unit_count > 404 ||
        !tlr_rare_read(frame->main_base + 0x742befc, &selected_slot, 4) ||
        selected_slot < 0 || selected_slot >= unit_count ||
        !tlr_rare_read(unit_indices + 4 * selected_slot, &unit_id, 4)) return 0;
    const uint8_t *unit = manager ? tlr_row(tlr_table(manager, 0xf5), unit_id, 0x210) : NULL;
    if (!unit) return 0;
    @autoreleasepool {
        tlr_awakening_biography(frame, link, manager, unit);
        if (command == 0) {
            BOOL have_xp = NO, have_target = NO;
            for (int slot = 0; slot < 2; slot++) {
                const uint8_t *item = tlr_equip_item(manager, unit, slot);
                float y = 246 + 78 * slot;
                NSString *xp = tlr_equip_remaining(manager, item);
                if (xp) {
                    tlr_frame_line(frame, 1444, y, .83f, TLR_WHITE, xp);
                    have_xp = YES;
                }
                NSString *target = unit_id > 0 ? tlr_equip_target_name(link, manager, unit, item, slot) : nil;
                if (target) {
                    float scale = MIN(.77f, 211 / (30.f * tlr_text_units(target)));
                    tlr_frame_line(frame, 1218, y + 9, scale, TLR_AQUA, target);
                    have_target = YES;
                }
            }
            if (have_xp) tlr_frame_line(frame, 1438, 190, .76f, TLR_GOLD, @"\u4e0b\u4e00\u7ea7");
            if (have_target) tlr_frame_line(frame, 1218, 190, .76f, TLR_GOLD, @"\u5347\u7ea7\u76ee\u6807");
        }
        if (!frame->count && !frame->awakening_bytes) return 0;
        frame->show = 1;
        frame->revision++;
    }
    return (uintptr_t)frame;
}
