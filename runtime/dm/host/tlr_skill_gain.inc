#include <stdbool.h>
#include "tlr_skill_gain_core.h"
// These ADD sites cover the award paths before the native clamping and
// level checks. The two variant sites use signed deltas and pending XP in w10.
static void tlr_skill_gain_observe(uint64_t *r, int param) {
    static const struct { uint8_t gain_reg, table, row_reg, slot_reg; } sites[] = {
        {21,0xf6,19,20}, {21,0xfa,19,20}, {21,0xfc,19,20},
        {21,0xf8,22,19}, {19,0xf8,21,20},
        {21,0xf9,22,19}, {19,0xf9,21,20},
        {21,0xfd,22,19}, {20,0xfd,21,19},
        {21,0xfb,22,20}, {20,0xfb,21,19},
        {22,0xf6,21,23}, {19,0xf6,25,20},
    };
    if (param < 0 || param >= (int)(sizeof(sites)/sizeof(sites[0]))) return;
    bool variant = param >= 11;
    unsigned reg = sites[param].gain_reg;
    int32_t before = (int32_t)r[reg], old = (int32_t)r[variant ? 10 : 8];
    int multiplier = atomic_load(&tlr_scale_skill_multiplier);
    int32_t after = variant ? tlr_skill_variant_gain_amount(old, before, multiplier)
                            : tlr_skill_gain_amount(old, before, multiplier);
    if (after != before) r[reg] = (uint32_t)after;
    if (getenv("DM_TLR_SKILL_GAIN_PROBE") && (variant ? before != 0 : before > 0)) {
        const uint8_t *manager = tlr_scale_manager();
        int row_id = (int32_t)r[sites[param].row_reg], slot = (int32_t)r[sites[param].slot_reg];
        TlrTable table = manager ? tlr_table(manager, sites[param].table) : (TlrTable){0};
        const uint8_t *row = table.data && row_id >= 0 && row_id < table.count ? table.data+(size_t)row_id*table.stride : NULL;
        int step = sites[param].table == 0xf6 ? 24 : 12;
        int base = row && slot >= 0 && slot < table.stride/step ? tlr_i32(row+(size_t)slot*step+(variant ? 12 : 0)) : -1;
        LOG("TLR skill XP: site=%d table=%02x row=%d slot=%d base=%d pending=%d gain=%d scaled=%d multiplier=%d",
            param, sites[param].table, row_id, slot, base, old, before, after, multiplier);
    }
}
