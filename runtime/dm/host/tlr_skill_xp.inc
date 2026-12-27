// Included after tlr_frame_line. All state belongs to the guest menu thread.
#include "tlr_skill_variant_xp.h"

enum { TLR_SKILL_ROWS = 228 };
typedef struct { int id; BOOL category, valid; } TlrSkillRow;
typedef struct { float y; BOOL visible; } TlrSkillPosition;
typedef struct { int level, xp, next, speed, power; } TlrSkillXP;
enum { TLR_XP_BLANK = -1, TLR_XP_MAX = TLR_VARIANT_XP_MAX, TLR_XP_UNLEARNED = -3 };

static const uint8_t *tlr_skill_panel;
static TlrSkillRow tlr_skill_rows[TLR_SKILL_ROWS];
static TlrSkillPosition tlr_skill_positions[TLR_SKILL_ROWS];
static TlrNativeFrame tlr_skill_frame;
static unsigned tlr_skill_passes;
static uint64_t tlr_skill_fingerprint;

static const uint8_t *tlr_game_data_link(const uint8_t *base) {
    const uint8_t *slot = tlr_pointer(base + 0x6b66db0);
    const uint8_t *root = slot ? tlr_pointer(slot) : NULL;
    return root ? tlr_pointer(root + 0x28) : NULL;
}

static const uint8_t *tlr_skill_manager(const uint8_t *base) {
    const uint8_t *link = tlr_game_data_link(base);
    return link ? tlr_pointer(link + 0x28) : NULL;
}

static int tlr_skill_gap(int threshold, int xp, int pending, int adjustment) {
    int64_t remaining = (int64_t)threshold - xp - pending + adjustment;
    return (int)MIN(MAX(remaining, 0), INT32_MAX);
}

static TlrSkillXP tlr_skill_category(const uint8_t *manager, const uint8_t *unit, int id) {
    TlrSkillXP result = { -1, -1, -1, -1, -1 };
    static const struct { int first, count, unit_index, table, threshold; } groups[] = {
        {1, 7, 0x1ea, 0xf9, 0x04}, {8, 6, 0x1ec, 0xf8, 0x20},
        {14, 7, 0x1ee, 0xfd, 0x38}, {21, 6, 0x1f0, 0xfb, 0x54},
    };
    for (size_t i = 0; i < sizeof(groups) / sizeof(groups[0]); i++) {
        int slot = id - groups[i].first;
        if (slot < 0 || slot >= groups[i].count) continue;
        const uint8_t *row = tlr_row(tlr_table(manager, groups[i].table),
                                     tlr_s16(unit + groups[i].unit_index), groups[i].count * 12);
        const uint8_t *entry = row ? row + slot * 12 : NULL;
        if (!entry || entry[8] == 0xff) {
            result.level = result.xp = result.next = TLR_XP_UNLEARNED;
            break;
        }
        result.level = entry[8];
        result.xp = tlr_i32(entry);
        result.next = TLR_XP_MAX;
        TlrTable thresholds = tlr_table(manager, 0x110);
        if (result.level < 32) {
            result.next = TLR_XP_BLANK;
            for (int j = 0; j < thresholds.count && j < 64; j++) {
                const uint8_t *curve = tlr_row(thresholds, j, 108);
                if (curve && curve[0] == result.level + 1) {
                    result.next = tlr_skill_gap(tlr_i32(curve + groups[i].threshold + 4 * slot),
                                               result.xp, tlr_i32(entry + 4), 1);
                    break;
                }
            }
        }
        break;
    }
    return result;
}

static int tlr_skill_category_id(int menu_id) {
    // The menu lists wield, mystic and item headers, then special arts.
    // Weapon proficiency is separate in the progress tables.
    if (menu_id >= 1 && menu_id <= 7) return menu_id;
    if (menu_id >= 8 && menu_id <= 20) return menu_id + 6;
    return -1;
}

static TlrSkillXP tlr_skill_art(const uint8_t *manager, const uint8_t *unit, int id) {
    TlrSkillXP result = { -1, -1, -1, -1, -1 };
    const uint8_t *def = tlr_row(tlr_table(manager, 0x48), id, 164);
    if (!def || def[0x29] != 0) return result;
    int category = tlr_s16(def + 0x2c), slot = (int8_t)def[0x2e], table, offset, stride;
    BOOL weapon = category >= 1 && category <= 7;
    if (weapon) {
        const uint8_t *row = tlr_row(tlr_table(manager, 0x45), category, 12);
        int style = row ? tlr_s16(row + 2) : -1;
        if (style < 0 || style >= 7) return result;
        table = 0xf6; offset = 0x1b4 + 2 * style; stride = 24;
    } else if (category >= 14 && category <= 20) {
        table = 0xfc; offset = 0x1c2 + 2 * (category - 14); stride = 12;
    } else if (category >= 21 && category <= 26) {
        table = 0xfa; offset = 0x1d0 + 2 * (category - 21); stride = 12;
    } else return result;
    if (slot < 0 || slot >= 16) return result;
    const uint8_t *record = tlr_row(tlr_table(manager, table), tlr_s16(unit + offset), stride * 16);
    if (!record) return result;
    const uint8_t *entry = record + stride * slot;
    int level = entry[8];
    if (level < 1 || level > 5 || level != def[0x14]) return result;
    result.level = level;
    result.xp = tlr_i32(entry);
    const uint8_t *curve = tlr_row(tlr_table(manager, 0x49), tlr_s16(def + 0x2a), 20);
    result.next = level == 5 ? TLR_XP_MAX : curve ?
        tlr_skill_gap(tlr_i32(curve + 4 * level), result.xp, tlr_i32(entry + 4), 0) : TLR_XP_BLANK;
    if (weapon) {
        const uint8_t *limits = tlr_row(tlr_table(manager, 0x46), 0, 76);
        TlrSkillVariantXp variants = tlr_skill_variant_xp(def, entry, limits);
        if (variants.valid) {
            result.speed = variants.speed;
            result.power = variants.power;
        }
    }
    return result;
}

static NSString *tlr_xp_value(int value) {
    if (value == TLR_XP_MAX) return @"MAX";
    if (value == TLR_XP_UNLEARNED) return @"-";
    return value < 0 ? @"" : [@(value) stringValue];
}

static uint64_t tlr_skill_retire(void) {
    if (tlr_skill_passes) {
        tlr_skill_passes = 0;
        return 0;
    }
    if (!tlr_skill_frame.allocated) return 0;
    tlr_skill_frame.show = 0;
    tlr_skill_fingerprint = 0;
    return (uintptr_t)&tlr_skill_frame;
}

static void tlr_skill_xp(uint64_t *registers, int param) {
    const uint8_t *panel = (const uint8_t *)registers[19];
    if (param == 4) registers[13] = 0;
    if (panel != tlr_skill_panel || param == 0) {
        tlr_skill_panel = panel;
        memset(tlr_skill_rows, 0, sizeof(tlr_skill_rows));
        memset(tlr_skill_positions, 0, sizeof(tlr_skill_positions));
    }
    if (param <= 2) {
        if (!param) return;
        NSUInteger row = (uint32_t)registers[24];
        if (row < TLR_SKILL_ROWS) {
            int id = param == 1 ? tlr_i32((const uint8_t *)registers[22]) : (int)registers[26];
            tlr_skill_rows[row] = (TlrSkillRow){id, param == 1, YES};
        }
        return;
    }
    const uint8_t *controller = (const uint8_t *)registers[21];
    if (controller[0x2a8] != 3) return;
    if (param == 3) {
        NSUInteger row = registers[26];
        int handle = (int)registers[23];
        const uint8_t *text = (const uint8_t *)registers[0];
        if (row >= TLR_SKILL_ROWS || !tlr_skill_rows[row].valid || handle < 1 ||
            handle >= tlr_i32(text + 16)) return;
        const uint8_t *entry = tlr_pointer(text + 8) + 400 * handle;
        if (tlr_i32(entry + 16) != handle) return;
        float y, alpha;
        memcpy(&y, entry + 0x24, sizeof(y));
        memcpy(&alpha, entry + 0x60, sizeof(alpha));
        if (y >= 250 && y <= 602 && alpha > .55f)
            tlr_skill_positions[row] = (TlrSkillPosition){y, YES};
        return;
    }
    if (!tlr_skill_frame.main_base) {
        for (int i = 0; i < g_nmod; i++)
            if (!strcmp(g_mod[i].name, "main")) { tlr_skill_frame.main_base = (uintptr_t)g_mod[i].base; break; }
    }
    const uint8_t *base = (const uint8_t *)tlr_skill_frame.main_base;
    const uint8_t *manager = base ? tlr_skill_manager(base) : NULL;
    int unit_id = tlr_i32(panel + 0x228);
    const uint8_t *unit = manager ? tlr_row(tlr_table(manager, 0xf5), unit_id, 528) : NULL;
    if (!unit) return;

    @autoreleasepool {
        TlrNativeFrame *frame = &tlr_skill_frame;
        uint64_t fingerprint = (uint32_t)unit_id + 1;
        frame->count = 0;
        static const float columns[] = {1280, 1370, 1470, 1590, 1705};
        NSArray *labels = @[@"等级", @"经验", @"下一级", @"速度派生", @"力量派生"];
        for (int i = 0; i < 5; i++) tlr_frame_line(frame, columns[i], 249, .60f, TLR_GOLD, labels[i]);
        for (int i = 0; i < TLR_SKILL_ROWS; i++) {
            if (!tlr_skill_positions[i].visible) continue;
            float y = tlr_skill_positions[i].y;
            tlr_skill_positions[i].visible = NO;
            TlrSkillRow row = tlr_skill_rows[i];
            TlrSkillXP xp = row.category ? tlr_skill_category(manager, unit, tlr_skill_category_id(row.id)) :
                                           tlr_skill_art(manager, unit, row.id);
            int values[] = {row.category ? xp.level : TLR_XP_BLANK, xp.xp, xp.next, xp.speed, xp.power};
            fingerprint = fingerprint * 131 + (uint32_t)row.id + ((uint32_t)y << 12);
            for (int j = 0; j < 5; j++) {
                fingerprint = fingerprint * 131 + (uint32_t)values[j];
                tlr_frame_line(frame, columns[j], y, .67f, TLR_WHITE, tlr_xp_value(values[j]));
            }
        }

        tlr_frame_line(frame, 925, 670, .65f, TLR_GOLD, @"武器熟练度  等级 / 经验 / 下一级");
        NSArray *weapons = @[@"剑", @"刀", @"斧", @"槌", @"枪", @"杖"];
        for (int i = 0; i < 6; i++) {
            TlrSkillXP xp = tlr_skill_category(manager, unit, 8 + i);
            fingerprint = (fingerprint * 131 + (uint32_t)xp.level) * 131 + (uint32_t)xp.xp;
            fingerprint = fingerprint * 131 + (uint32_t)xp.next;
            NSString *weapon = [NSString stringWithFormat:@"%@  %@ / %@ / %@", weapons[i],
                                tlr_xp_value(xp.level), tlr_xp_value(xp.xp), tlr_xp_value(xp.next)];
            tlr_frame_line(frame, 925 + 299 * (i % 3), 700 + 32 * (i / 3), .63f, TLR_WHITE, weapon);
        }

        if (fingerprint != tlr_skill_fingerprint || !frame->show) {
            tlr_skill_fingerprint = fingerprint;
            frame->revision++;
            static int last_unit = -1, last_tab = -1;
            int tab = tlr_i32(panel + 0x22c);
            if (last_unit != unit_id || last_tab != tab) {
                LOG("TLR Skill XP: unit=%d tab=%d native text lines=%u", unit_id, tab, frame->count);
                last_unit = unit_id;
                last_tab = tab;
            }
        }
        frame->show = 2;
        tlr_skill_passes = 1;
        registers[13] = (uintptr_t)frame;
    }
}
