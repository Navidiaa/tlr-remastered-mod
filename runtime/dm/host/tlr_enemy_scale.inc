// Percentages share the original mod's rounding and tutorial exclusions.
static int tlr_scale_hp_percent = 100;
static int tlr_scale_damage_percent = 100;
static int tlr_scale_heal_percent = 100;
static atomic_int tlr_scale_skill_multiplier = 1;

// Battle handlers need a readable prefix, not an exact row layout. tlr_row's
// third argument is an exact stride contract (used by fixed-layout UI tables).
// Live battle rows are DB=12, D8=32, EC=700, EE=724 and action124=468 bytes.
static const uint8_t *tlr_scale_row(TlrTable table, int id, int minimum) {
    if (table.stride < minimum) return NULL;
    return tlr_row(table, id, table.stride);
}

static const uint8_t *tlr_scale_manager(void) {
    for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main"))
            return tlr_skill_manager((const uint8_t *)g_mod[i].base);
    return NULL;
}

static BOOL tlr_scale_battle_allowed(const uint8_t *manager) {
    if (!manager) return NO;
    const uint8_t *battle = tlr_scale_row(tlr_table(manager, 0xdb), 0, 8);
    if (!battle || (uint32_t)tlr_i32(battle) < 2) return NO;
    if (tlr_i32(battle) < 0 && battle[6] == 1) {
        const uint8_t *opening = tlr_scale_row(tlr_table(manager, 0xd8), 0, 2);
        if (!opening || (!opening[0] && !opening[1])) return NO;
    }
    return YES;
}

static int tlr_scale_round(int64_t value, int percent, int cap) {
    if (value <= 0) return 0;
    int64_t result = (value * percent + 50) / 100;
    return (int)MIN(cap, MAX(INT64_C(0), result));
}

static void tlr_scale_union_cap(int id) {
    if (id < 8 || tlr_scale_hp_percent == 100) return;
    const uint8_t *manager = tlr_scale_manager();
    if (!tlr_scale_battle_allowed(manager)) return;
    const uint8_t *group = tlr_scale_row(tlr_table(manager, 0xec), id, 0x18);
    if (!group) return;
    uint8_t *members[5]; int ids[5], count = 0, old_max[5], old_hp[5];
    for (int i = 0; i < 5; i++) {
        int unit = tlr_s16(group + 0xe + i * 2);
        if (unit < 40) continue;
        BOOL seen = NO;
        for (int j = 0; j < count; j++) if (ids[j] == unit) seen = YES;
        if (seen) continue;
        uint8_t *record = (uint8_t *)tlr_scale_row(tlr_table(manager, 0xee), unit, 0xc0);
        if (!record) continue;
        ids[count] = unit; members[count] = record;
        old_max[count] = tlr_i32(record + 0x14); old_hp[count] = tlr_i32(record + 0x18); count++;
    }
    const int fields[] = {0x8c, 0xbc, 0x14};
    for (int f = 0; f < 3; f++) {
        int values[5], alive = 0; int64_t total = 0;
        for (int i = 0; i < count; i++) {
            values[i] = MIN(9999999, MAX(0, tlr_i32(members[i] + fields[f])));
            total += values[i]; if (values[i]) alive++;
        }
        int64_t cumulative = 0, previous = 0;
        for (int i = 0; i < count; i++) {
            int value = values[i];
            if (total > 9999999 && value) {
                cumulative += value;
                int64_t share = (cumulative * (9999999 - alive) + total / 2) / total;
                value = 1 + (int)(share - previous); previous = share;
            }
            memcpy(members[i] + fields[f], &value, 4);
        }
    }
    for (int i = 0; i < count; i++) {
        int next_max = tlr_i32(members[i] + 0x14), next = MIN(next_max, MAX(0, old_hp[i]));
        if (old_max[i] > next_max && old_max[i] > 0 && old_hp[i] > 0)
            next = (int)MIN(next_max, MAX(INT64_C(1), ((int64_t)old_hp[i] * next_max + old_max[i] / 2) / old_max[i]));
        memcpy(members[i] + 0x18, &next, 4);
    }
}

// This native loop always reloads its unscaled intermediate attribute before
// setting the effective maximum. Scaling the outgoing argument is repeatable.
static void tlr_scale_hp(uint64_t *r, int param) {
    if (param == 1) { tlr_scale_union_cap((int32_t)r[0]); return; }
    // Both native initialization paths reload raw EE+BC after computing the
    // effective maximum, then write current HP. Scale that final store too;
    // do not alter EE+BC (attribute recalculation must remain repeatable).
    if (param == 2) {
        int unit = (int32_t)r[19];
        if (unit < 40 || tlr_scale_hp_percent == 100) return;
        const uint8_t *manager = tlr_scale_manager();
        if (!tlr_scale_battle_allowed(manager)) return;
        const uint8_t *record = tlr_scale_row(tlr_table(manager, 0xee), unit, 0x1c);
        if (!record) return;
        int before = (int32_t)r[20];
        int after = tlr_scale_round(before, tlr_scale_hp_percent, 9999999);
        if (before > 0) after = MAX(1, after);
        after = MIN(MAX(0, tlr_i32(record + 0x14)), after);
        r[20] = (uint32_t)after;
        LOG("TLR scale initial HP: unit=%d raw=%d scaled=%d percent=%d", unit, before, after, tlr_scale_hp_percent);
        return;
    }
    int unit = (int32_t)r[19], mode = (int32_t)r[20];
    if (unit < 40 || mode != 0 || tlr_scale_hp_percent == 100) return;
    const uint8_t *manager = tlr_scale_manager();
    if (!tlr_scale_battle_allowed(manager)) return;
    int before = (int32_t)r[2];
    int after = tlr_scale_round(before, tlr_scale_hp_percent, 9999999);
    if (before > 0) after = MAX(1, after);
    uint8_t *record = (uint8_t *)tlr_scale_row(tlr_table(manager, 0xee), unit, 0x1c);
    if (!record) return;
    int old_max = tlr_i32(record + 0x14), current = tlr_i32(record + 0x18);
    if (old_max > 0 && old_max != after && current > 0) {
        int next = (int)MIN(after, MAX(INT64_C(1), ((int64_t)current * after + old_max / 2) / old_max));
        memcpy(record + 0x18, &next, sizeof(next));
    }
    r[2] = (uint32_t)after;
    static unsigned logged;
    if (logged++ < 32) LOG("TLR scale HP: unit=%d raw=%d scaled=%d percent=%d", unit, before, after, tlr_scale_hp_percent);
}

#include "tlr_enemy_scale_action.inc"
