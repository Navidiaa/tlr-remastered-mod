// Draw the game's eight live transaction-point counters on the native shop UI.
// TLRSkillXP reads row zero of table 0x114 as eight uint16 values and caps the
// displayed values at 999. The Switch build retains the same row layout.
static TlrNativeFrame tlr_trade_frame;

static uintptr_t tlr_trade_tick(void) {
    TlrNativeFrame *frame = &tlr_trade_frame;
    unsigned visible = tlr_trade_visible_mask;
    unsigned locked = tlr_trade_locked_mask;
    tlr_trade_visible_mask = 0;
    tlr_trade_locked_mask = 0;
    frame->show = frame->count = frame->rect_count = 0;
    if (!tlr_trade_owner) return 0;
    uintptr_t shop = tlr_rare_ptr(tlr_trade_owner + 0x70);
    if (!shop) return 0; // The game clears m_ShopMenu when the shop closes.
    if (!frame->main_base) for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main")) { frame->main_base = (uintptr_t)g_mod[i].base; break; }
    const uint8_t *manager = frame->main_base ? tlr_skill_manager((const uint8_t *)frame->main_base) : NULL;
    if (!manager) return 0;
    TlrTable points = tlr_table(manager, 0x114);
    const uint8_t *row = tlr_row(points, 0, 16);
    if (!row) return 0;
    static NSString *const names[] = {@"基本", @"宝石", @"素材", @"古董", @"皮革", @"配方", @"装具", @"神祖"};
    static const TlrInk colors[] = {TLR_WHITE, TLR_AQUA, TLR_AQUA, TLR_PURPLE,
                                    TLR_GOLD, TLR_PINK, TLR_GOLD, TLR_PINK};
    @autoreleasepool {
        tlr_frame_line(frame, 1060, 168, .8f, TLR_GOLD, @"交易点数");
        for (int i = 0; i < 8; i++) {
            int value = MIN(999, tlr_u16(row + 2 * i));
            tlr_frame_line(frame, 1190 + 86 * i, 170, .6f, colors[i],
                           [NSString stringWithFormat:@"%@%d", names[i], value]);
        }
        TlrTable captures = tlr_table(manager, 0x8b);
        TlrTable inventory = tlr_table(manager, 0xe9);
        TlrTable shop_records = tlr_table(manager, 0x112);
        TlrTable unlock_rules = tlr_table(manager, 0xa9);
        TlrTable unlock_states = tlr_table(manager, 0x113);
        for (int line = 0; line < 7; line++) {
            if (!(locked & (1u << line))) continue;
            uint32_t key = tlr_trade_locked_items[line];
            uint32_t record = tlr_trade_locked_records[line];
            if ((record >> 16) != 0 && (record >> 16) != 0x112) continue;
            const uint8_t *sale = tlr_row(shop_records, record & 0xffff, 24);
            uint32_t sale_key = 0;
            if (sale) memcpy(&sale_key, sale, 4);
            if (!sale || sale_key != key) continue;
            int rule_id = (int16_t)tlr_u16(sale + 0xc);
            const uint8_t *rule = rule_id >= 0 ? tlr_row(unlock_rules, rule_id, 44) : NULL;
            uint32_t rule_key = 0;
            if (rule) memcpy(&rule_key, rule + 4, 4);
            if (!rule || rule_key != key) continue;
            const uint8_t *state = NULL;
            BOOL duplicate = NO;
            for (int i = 0; i < unlock_states.count; i++) {
                const uint8_t *s = tlr_row(unlock_states, i, 8);
                if (s && tlr_u16(s) == rule_id) {
                    if (state) { duplicate = YES; break; }
                    state = s;
                }
            }
            if (!state || duplicate || state[2] != 0 || state[3] > 1) continue;
            int slot = 0;
            for (int category = 0; category < 8; category++) {
                unsigned required = tlr_u16(rule + 0x10 + category * 2);
                if (required <= tlr_u16(row + category * 2)) continue;
                tlr_frame_line(frame, 1295 + 74 * (slot % 4),
                               339 + 48.4f * line + 18 * (slot / 4), .48f, colors[category],
                               [NSString stringWithFormat:@"%@%u", names[category], required]);
                slot++;
            }
        }
        for (int line = 0; line < 7; line++) {
            if (!(visible & (1u << line))) continue;
            uint32_t key = tlr_trade_visible_items[line];
            const uint8_t *owned = tlr_row(inventory, tlr_trade_visible_inventory[line] & 0xffff, 12);
            uint32_t owned_key = 0;
            if (owned) memcpy(&owned_key, owned, 4);
            if (!owned || owned_key != key || !owned[4]) continue;
            const uint8_t *capture = tlr_row(captures, key & 0xffff, 64);
            if (!capture) continue;
            int slot = 0;
            for (int category = 0; category < 8; category++) {
                unsigned gain = capture[0x36 + category];
                if (!gain) continue;
                tlr_frame_line(frame, 1295 + 74 * (slot % 4),
                               339 + 48.4f * line + 18 * (slot / 4), .48f, colors[category],
                               [NSString stringWithFormat:@"%@+%u", names[category], gain]);
                slot++;
            }
        }
        frame->show = 1;
        frame->revision++;
    }
    return (uintptr_t)frame;
}
