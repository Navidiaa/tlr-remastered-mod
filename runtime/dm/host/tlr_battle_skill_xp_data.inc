/* Included after tlr_skill_xp.inc. Uses the same build-gated table accessors;
 * no native state is modified and no text/widget handle is retained. */
#include "tlr_battle_skill_xp_core.h"

static TlrBattleXpPair tlr_battle_category_xp(const uint8_t *manager,
                                             const uint8_t *unit, int id, int *level_out) {
    static const struct { int first, count, unit_index, table, threshold; } groups[] = {
        {1, 7, 0x1ea, 0xf9, 0x04}, {8, 6, 0x1ec, 0xf8, 0x20},
        {14, 7, 0x1ee, 0xfd, 0x38}, {21, 6, 0x1f0, 0xfb, 0x54},
    };
    for (size_t i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
        int slot = id - groups[i].first;
        if (slot < 0 || slot >= groups[i].count) continue;
        const uint8_t *row = tlr_row(tlr_table(manager, groups[i].table),
                                     tlr_s16(unit + groups[i].unit_index), groups[i].count * 12);
        if (!row) return (TlrBattleXpPair){0};
        const uint8_t *entry = row + slot * 12;
        int level = entry[8];
        if (level > 32) return (TlrBattleXpPair){0};
        if (level_out) *level_out = level;
        if (level == 32)
            return tlr_battle_xp_pair(tlr_i32(entry), tlr_i32(entry + 4), 0, 0, true);
        TlrTable thresholds = tlr_table(manager, 0x110);
        for (int j = 0; j < thresholds.count && j < 64; j++) {
            const uint8_t *curve = tlr_row(thresholds, j, 108);
            if (curve && curve[0] == level + 1)
                /* Native categories promote only after exceeding the curve. */
                return tlr_battle_xp_pair(tlr_i32(entry), tlr_i32(entry + 4),
                    tlr_i32(curve + groups[i].threshold + 4 * slot), 1, false);
        }
        return (TlrBattleXpPair){0};
    }
    return (TlrBattleXpPair){0};
}

static bool tlr_battle_is_basic_attack(const uint8_t *def) {
    return def && tlr_s16(def + 0x10) == 3 && tlr_s16(def + 0x2c) == 0 &&
           def[0x29] == 0 && def[0x3c] > 0;
}

static bool tlr_battle_wield_xp_text(const uint8_t *manager, const uint8_t *battle_unit, int unit_id,
                                    char *out, size_t capacity) {
    // EE's equipped style reflects the battle actor. F5 owns its XP record.
    int style = tlr_s16(battle_unit + 0x100);
    const uint8_t *unit = tlr_row(tlr_table(manager, 0xf5), unit_id, 528);
    if (!unit || style < 0 || style >= 7) return false;
    int level = 0;
    TlrBattleXpPair xp = tlr_battle_category_xp(manager, unit, style + 1, &level);
    if (!xp.valid) return false;
    char progress[64];
    tlr_battle_xp_pair_text(progress, sizeof(progress), xp);
    int bytes = snprintf(out, capacity, "Lv.%d %s", level, progress);
    return bytes > 0 && (size_t)bytes < capacity;
}

static TlrBattleSkillXp tlr_battle_skill_xp_read(const uint8_t *manager, int unit_id, int art_id) {
    TlrBattleSkillXp result = {0};
    if (!manager) return result;
    const uint8_t *unit = tlr_row(tlr_table(manager, 0xf5), unit_id, 528);
    const uint8_t *def = tlr_row(tlr_table(manager, 0x48), art_id, 164);
    if (!unit || !def || def[0x29] != 0) return result;
    int category = tlr_s16(def + 0x2c), slot = (int8_t)def[0x2e];
    int table, offset, stride;
    if (category >= 1 && category <= 7) {
        const uint8_t *category_row = tlr_row(tlr_table(manager, 0x45), category, 12);
        int style = category_row ? tlr_s16(category_row + 2) : -1;
        if (style < 0 || style >= 7) return result;
        table = 0xf6; offset = 0x1b4 + 2 * style; stride = 24;
    } else if (category >= 14 && category <= 20) {
        table = 0xfc; offset = 0x1c2 + 2 * (category - 14); stride = 12;
    } else if (category >= 21 && category <= 26) {
        table = 0xfa; offset = 0x1d0 + 2 * (category - 21); stride = 12;
    } else return result;
    if (slot < 0 || slot >= 16) return result;
    result.category = tlr_battle_category_xp(manager, unit, category, NULL);
    const uint8_t *record = tlr_row(tlr_table(manager, table), tlr_s16(unit + offset), stride * 16);
    if (!record) return result;
    const uint8_t *entry = record + stride * slot;
    int level = entry[8];
    if (level < 1 || level > 5 || level != def[0x14]) return result;
    if (table == 0xf6) {
        const uint8_t *limits = tlr_row(tlr_table(manager, 0x46), 0, 76);
        result.variants = tlr_skill_variant_xp(def, entry, limits);
    }
    if (level == 5) {
        result.art = tlr_battle_xp_pair(tlr_i32(entry), tlr_i32(entry + 4), 0, 0, true);
    } else {
        const uint8_t *curve = tlr_row(tlr_table(manager, 0x49), tlr_s16(def + 0x2a), 20);
        if (curve) result.art = tlr_battle_xp_pair(tlr_i32(entry), tlr_i32(entry + 4),
                                                 tlr_i32(curve + 4 * level), 0, false);
    }
    return result;
}
