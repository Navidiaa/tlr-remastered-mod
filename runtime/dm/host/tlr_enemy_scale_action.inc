// EnemyScale's action hook runs once before the game applies either side of
// an action. Table 0x124 stores the source/recipient and both scalar outcomes.
static uint8_t *tlr_scale_action_record(const uint8_t *manager, int id, TlrTable *out) {
    TlrTable table = tlr_table(manager, 0x124);
    if (out) *out = table;
    return (uint8_t *)tlr_scale_row(table, id, 0x1d0);
}

static BOOL tlr_scale_enemy_action(const uint8_t *action) {
    return action && (action[0] & 3) == 1 && (int8_t)action[6] >= 40;
}

static int tlr_scale_action_value(int value, BOOL enemy_recipient) {
    if (value > 0 && tlr_scale_damage_percent != 100)
        return tlr_scale_round(value, tlr_scale_damage_percent, 999999);
    if (value < 0 && enemy_recipient && tlr_scale_heal_percent != 100)
        return -tlr_scale_round(-(int64_t)value, tlr_scale_heal_percent, 9999999);
    return value;
}

// Match the original mod's aggregate rounding: scale the positive and negative
// totals separately, then divide the rounded total across cumulative shares.
// Independent rounding of hits would change the action's total damage/healing.
static void tlr_scale_action_hits(uint8_t *bytes, unsigned count, BOOL enemy_recipient) {
    int values[32];
    if (!count || count > 32) return;
    memcpy(values, bytes, count * sizeof(*values));
    for (int negative = 0; negative < 2; negative++) {
        int percent = negative ? tlr_scale_heal_percent : tlr_scale_damage_percent;
        if (percent == 100 || (negative && !enemy_recipient)) continue;
        uint64_t total = 0;
        for (unsigned i = 0; i < count; i++) {
            int v = values[i];
            if (negative ? v < 0 : v > 0)
                total += negative ? -(int64_t)v : (int64_t)v;
        }
        if (!total) continue;
        uint64_t scaled = (uint64_t)tlr_scale_round((int64_t)total, percent,
                                                   negative ? 9999999 : 999999);
        uint64_t cumulative = 0, previous = 0;
        for (unsigned i = 0; i < count; i++) {
            int v = values[i];
            if (!(negative ? v < 0 : v > 0)) continue;
            cumulative += negative ? -(int64_t)v : (int64_t)v;
            uint64_t share = (cumulative * scaled + total / 2) / total;
            int result = (int)(share - previous);
            values[i] = negative ? -result : result;
            previous = share;
        }
    }
    memcpy(bytes, values, count * sizeof(*values));
}

static void tlr_scale_action_lower(uint64_t *registers) {
    const uint8_t *manager = tlr_scale_manager();
    if (!manager || !tlr_scale_battle_allowed(manager)) return;
    const uint8_t *action = tlr_scale_action_record(manager, (int32_t)registers[19], NULL);
    if (tlr_scale_enemy_action(action) && (int8_t)action[7] >= 40)
        registers[10] = (uint32_t)-9999999;
}

static void tlr_scale_action(uint64_t *registers, int param) {
    if (param == 1) { tlr_scale_action_lower(registers); return; }
    if (tlr_scale_damage_percent == 100 && tlr_scale_heal_percent == 100) return;
    const uint8_t *manager = tlr_scale_manager();
    if (!manager || !tlr_scale_battle_allowed(manager)) return;
    TlrTable table;
    int action_id = (int32_t)registers[21];
    uint8_t *action = tlr_scale_action_record(manager, action_id, &table);
    if (!tlr_scale_enemy_action(action)) return;
    BOOL enemy_recipient = (int8_t)action[7] >= 40;
    const uint8_t *metadata = manager + 0x124 * 64;
    int scalar_offset = tlr_i32(metadata + 0x1c);
    if (scalar_offset < 0 || scalar_offset > table.stride - 12) return;
    uint8_t *scalar = action + scalar_offset;
    int before = tlr_i32(scalar);
    for (int offset = 0; offset <= 8; offset += 8) {
        int value = tlr_i32(scalar + offset);
        value = tlr_scale_action_value(value, enemy_recipient);
        memcpy(scalar + offset, &value, sizeof(value));
    }
    if (action[0x13c] <= 4)
        tlr_scale_action_hits(action + 0x140, action[0x13c], enemy_recipient);
    if (action[0x13d] <= 32)
        tlr_scale_action_hits(action + 0x150, action[0x13d], enemy_recipient);
    static unsigned logged;
    if (logged++ < 40)
        LOG("TLR enemy scale: action=%d source=%d recipient=%d scalar=%d->%d damage=%d%% heal=%d%% hits=%u/%u",
            action_id, (int8_t)action[6], (int8_t)action[7], before, tlr_i32(scalar),
            tlr_scale_damage_percent, tlr_scale_heal_percent, action[0x13c], action[0x13d]);
}
