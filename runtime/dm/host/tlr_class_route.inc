// Class Route model for The Last Remnant Remastered 1.0.1. Included by the Mac front end.
// The rules follow TLRClassRoute 0.1.14 and read Switch table rows, never PC pointers.
#include <stdatomic.h>
#include "tlr_class_route_game.h"

typedef struct {
    const uint8_t *data;
    int stride, count;
} TlrTable;

typedef struct {
    int unit, job, strength, intellect, awakening, skill[27];
    uint32_t available;
    TlrTable classes, names, bonuses, bonus_names;
    const uint8_t *texts;
    int text_count;
} TlrRoute;

typedef struct { int unit_offset, table, first, count, requirements; } TlrSkillGroup;

static const TlrSkillGroup tlr_groups[] = {
    {0x1ea, 0xf9, 1, 7, 0x1e}, {0x1ec, 0xf8, 8, 6, 0x25},
    {0x1ee, 0xfd, 14, 6, 0x2b}, {0x1f0, 0xfb, 21, 6, 0x33}
};

static int tlr_u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, sizeof(v)); return v; }
static int tlr_s16(const uint8_t *p) { return (int16_t)tlr_u16(p); }
static int tlr_i32(const uint8_t *p) { int v; memcpy(&v, p, sizeof(v)); return v; }
static const uint8_t *tlr_pointer(const uint8_t *p) { const uint8_t *v; memcpy(&v, p, sizeof(v)); return v; }

static TlrTable tlr_table(const uint8_t *manager, int index) {
    const uint8_t *p = manager + index * 0x40;
    return (TlrTable){tlr_pointer(p + 0x30), tlr_i32(p + 8), tlr_i32(p + 12)};
}

static const uint8_t *tlr_row(TlrTable table, int i, int stride) {
    return table.data && table.stride == stride && i >= 0 && i < table.count
        ? table.data + (size_t)i * stride : NULL;
}

static NSString *tlr_text(const TlrRoute *route, int id) {
    if (!route->texts || id < 0 || id >= route->text_count) return @"";
    const uint8_t *entry = route->texts + 16 * id;
    const uint8_t *data = tlr_pointer(entry);
    int length = tlr_i32(entry + 8);
    if (!data || length < 2 || length > 2048 || length % 2) return @"";

    unichar buffer[1024];
    int count = 0;
    for (int i = 0; i < length; i += 2) {
        int c = tlr_u16(data + i);
        if (c == 0xe00b) break;
        if (c == 0xe01b) { i += 4; continue; } // color plus its two parameters
        if (c == 0xe003) c = '\n';
        if (c && (c < 0xe000 || c > 0xe0ff) && c != 0xffff) buffer[count++] = (unichar)c;
    }
    return [[NSString stringWithCharacters:buffer length:(NSUInteger)count]
            stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

static NSString *tlr_class_name(const TlrRoute *route, const uint8_t *job) {
    const uint8_t *row = tlr_row(route->names, tlr_s16(job), 20);
    return row ? tlr_text(route, tlr_i32(row)) : @"";
}

static BOOL tlr_snapshot(const uint8_t *base, const uint8_t *controller, TlrRoute *route) {
    const uint8_t *global = tlr_pointer(base + 0x6b66db0);
    const uint8_t *root = global ? tlr_pointer(global) : NULL;
    const uint8_t *link = root ? tlr_pointer(root + 0x28) : NULL;
    const uint8_t *manager = link ? tlr_pointer(link + 0x28) : NULL;
    const uint8_t *indices = tlr_pointer(controller + 0x2f8);
    int slot = tlr_i32(base + 0x742befc), count = tlr_i32(controller + 0x300);
    if (!manager || !indices || slot < 0 || slot >= count || count > 404) return NO;

    route->unit = tlr_i32(indices + 4 * slot);
    const uint8_t *unit = tlr_row(tlr_table(manager, 0xf5), route->unit, 528);
    if (!unit) return NO;
    route->job = tlr_s16(unit + 0xa);
    route->strength = tlr_s16(unit + 0x3a) / 100;
    route->intellect = tlr_s16(unit + 0x46) / 100;
    route->classes = tlr_table(manager, 0x107);
    route->names = tlr_table(manager, 0x3c);
    route->bonuses = tlr_table(manager, 0x54);
    route->bonus_names = tlr_table(manager, 0x21);
    route->texts = tlr_pointer(link + 0x38);
    route->text_count = tlr_i32(link + 0x40);
    if (!tlr_row(route->classes, route->job, 72) || route->classes.count > 1024 ||
        route->text_count < 1 || route->text_count > 200000) return NO;

    for (size_t g = 0; g < sizeof(tlr_groups) / sizeof(tlr_groups[0]); g++) {
        TlrSkillGroup spec = tlr_groups[g];
        TlrTable t = tlr_table(manager, spec.table);
        int index = tlr_s16(unit + spec.unit_offset);
        if (index < 0) continue;
        const uint8_t *row = tlr_row(t, index, (g == 2 ? 7 : spec.count) * 12);
        if (!row) return NO;
        for (int i = 0; i < spec.count; i++) {
            int v = row[12 * i + 8];
            if (v == 255) continue;
            route->skill[spec.first + i] = v;
            route->available |= 1u << (spec.first + i);
        }
    }

    const uint8_t *arts = tlr_row(tlr_table(manager, 0xfe), tlr_s16(unit + 0x1f2), 1056);
    TlrTable defs = tlr_table(manager, 0x48);
    if (arts) for (int i = 0; i < 200; i++) {
        const uint8_t *def = tlr_row(defs, tlr_s16(arts + 2 * i), 164);
        if (!def) break;
        int type = tlr_s16(def + 0x10);
        if (type < 0) break;
        if ((type >= 100 && type <= 104) || type == 0x153) route->awakening++;
    }
    return YES;
}

static void tlr_add_check(NSMutableArray *rows, NSString *name, NSString *need, NSString *have, BOOL met) {
    if (rows) [rows addObject:@[name, need, have, @(met)]];
}

static NSString *tlr_skill_label(int id) {
    static NSString *const names[] = {
        @"", @"\u5355\u624b\u6301", @"\u5355\u624b\u53cc\u6301", @"\u53cc\u624b\u6301", @"\u53cc\u6b66\u5668", @"\u4e8c\u5200\u6d41", @"\u56db\u624b\u6301", @"\u56db\u6b66\u5668",
        @"\u5251", @"\u5200", @"\u65a7", @"\u69cc", @"\u67aa", @"\u6756",
        @"\u7a81\u51fb\u9b54\u6cd5", @"\u72d9\u51fb\u9b54\u6cd5", @"\u5de5\u4f5c\u9b54\u6cd5", @"\u6551\u52a9\u9b54\u6cd5", @"\u6218\u7565\u9b54\u6cd5", @"\u6218\u672f\u9b54\u6cd5", @"",
        @"\u8349\u836f", @"\u836f\u6c34", @"\u7206\u5f39", @"\u9677\u9631", @"\u4e73\u6db2", @"\u788e\u7247"
    };
    return names[id];
}

static int tlr_sum(const TlrRoute *route, int first, int count) {
    int total = 0;
    for (int i = first; i < first + count; i++) total += route->skill[i];
    return total;
}

static BOOL tlr_requirements(const TlrRoute *route, const uint8_t *job, BOOL sameFamily, NSMutableArray *rows) {
    int flags = tlr_u16(job + 0x18);
    if (flags & 0x8000) return NO;
    BOOL str = route->strength >= job[0x1c], intel = route->intellect >= job[0x1d];
    BOOL met = (flags & 1) ? str || intel : str && intel;
    if ((flags & 1) && job[0x1c] && job[0x1d]) {
        tlr_add_check(rows, @"\u529b\u91cf\u6216\u667a\u529b", [NSString stringWithFormat:@"%d / %d", job[0x1c], job[0x1d]],
                      [NSString stringWithFormat:@"%d / %d", route->strength, route->intellect], met);
    } else {
        if (job[0x1c]) tlr_add_check(rows, @"\u529b\u91cf", [@(job[0x1c]) stringValue], [@(route->strength) stringValue], str);
        if (job[0x1d]) tlr_add_check(rows, @"\u667a\u529b", [@(job[0x1d]) stringValue], [@(route->intellect) stringValue], intel);
    }
    if (sameFamily && !(flags & 0x4000)) return met;
    for (int g = 0; g < 4; g++) {
        TlrSkillGroup spec = tlr_groups[g];
        int sum = tlr_sum(route, spec.first, spec.count), learned = 0, highest = 0;
        for (int i = spec.first; i < spec.first + spec.count; i++) {
            int v = route->skill[i];
            if (v > 0) learned++;
            if (v > highest) highest = v;
        }
        BOOL any = NO, all = YES, present = NO;
        BOOL alternatives = (flags & (2 << g)) != 0;
        NSMutableArray *options = rows && alternatives ? [NSMutableArray array] : rows;
        for (int i = 0; i < spec.count; i++) {
            int need = job[spec.requirements + i], id = spec.first + i;
            if (!need) continue;
            int have = route->skill[id];
            present = YES;
            BOOL pass = have >= need;
            NSString *target = rows ? [@(need) stringValue] : nil;
            if (need == 0xfe) {
                pass = have > 0 && (sameFamily || learned <= 1 || have * learned > sum);
                target = @"\u663e\u8457";
            } else if (need == 0xff) {
                pass = have > 0 && (sameFamily || have == highest);
                target = @"\u6700\u9ad8";
            }
            any |= pass; all &= pass;
            if (rows) {
                NSString *level = route->available & (1u << id) ? [@(have) stringValue] : @"—";
                tlr_add_check(options, tlr_skill_label(id), target, level, pass);
            }
        }
        if (present) met &= alternatives ? any : all;
        if (rows && alternatives && present) {
            tlr_add_check(rows, @"\u4ee5\u4e0b\u4efb\u4e00\u9879", @"\u4efb\u9009", any ? @"1" : @"0", any);
            [rows addObjectsFromArray:options];
        }
    }
    if (job[0x31]) {
        int count = 0;
        for (int i = 14; i < 20; i++) if (route->skill[i] >= job[0x32]) count++;
        BOOL pass = count >= job[0x31];
        met &= pass;
        if (rows) tlr_add_check(rows, [NSString stringWithFormat:@"\u8fbe\u5230 Lv.%d \u7684\u9b54\u6cd5\u7cfb", job[0x32]],
                                [@(job[0x31]) stringValue], [@(count) stringValue], pass);
    }
    int balance = flags & 0x300;
    if (!sameFamily && balance) {
        int mystic = tlr_sum(route, 14, 6), item = tlr_sum(route, 21, 6);
        int diff = mystic - item, margin = (mystic + item) / 20 + 1;
        BOOL pass = balance == 0x100 ? diff > margin : balance == 0x200 ? -diff > margin : abs(diff) <= margin;
        met &= pass;
        if (rows) tlr_add_check(rows, @"\u9b54\u6cd5\u4e0e\u9053\u5177\u5408\u8ba1",
                                balance == 0x100 ? @"\u9b54\u6cd5\u5360\u4f18" : balance == 0x200 ? @"\u9053\u5177\u5360\u4f18" : @"\u5747\u8861",
                                [NSString stringWithFormat:@"%d / %d", mystic, item], pass);
    }
    if (flags & 0x400) {
        BOOL pass = route->awakening == 6;
        met &= pass;
        if (rows) tlr_add_check(rows, @"\u89c9\u9192", @"6", [@(route->awakening) stringValue], pass);
    }
    return met;
}

static int tlr_select_group(const TlrRoute *route, const uint8_t *current, const BOOL eligible[6], int *byAttribute) {
    int strength = route->strength, intellect = route->intellect;
    int margin = (strength + intellect) / 20 + 1;
    *byAttribute = strength - intellect > margin && eligible[1] ? 1 :
                   intellect - strength > margin && eligible[5] ? 5 : -1;
    if (*byAttribute > 0) return *byAttribute;

    int weapon = tlr_sum(route, 8, 6), mystic = tlr_sum(route, 14, 6), item = tlr_sum(route, 21, 6);
    int total = weapon + mystic + item;
    BOOL w = weapon * 3 > total, m = mystic * 3 > total, i = item * 3 > total;
    int dominant = w + m + i;
    if (w && dominant == 1 && eligible[1]) return 1;
    if (m && dominant == 1 && eligible[5]) return 5;
    if (i && eligible[3]) return 3;
    if ((!dominant || (m && dominant != 1)) && eligible[4]) return 4;
    if (i && eligible[2]) return 2;
    int group = tlr_u16(current + 2);
    return group >= 1 && group <= 5 && eligible[group] ? group : -1;
}

static NSArray *tlr_rewards(const TlrRoute *route, const uint8_t *job) {
    NSMutableArray *rewards = [NSMutableArray array];
    for (int offset = 0x3a; offset <= 0x40; offset += 2) {
        int index = tlr_s16(job + offset);
        const uint8_t *bonus = tlr_row(route->bonuses, index, 132);
        if (!bonus) continue;
        int first = index >= 1 && index <= 42 ? index + 1 : index == 50 ? 49 : tlr_s16(bonus);
        int last = index == 50 ? 50 : first;
        for (int id = first; id >= 2 && id <= last; id++) {
            const uint8_t *nameRow = tlr_row(route->bonus_names, id, 20);
            NSString *name = nameRow ? tlr_text(route, tlr_i32(nameRow)) : @"";
            name = [name stringByReplacingOccurrencesOfString:@"\u53cc\u624b OK" withString:@"\u53ef\u5207\u6362\u4e3a\u53cc\u624b\u6301\u63e1"];
            name = [name stringByReplacingOccurrencesOfString:@"\u5355\u624b OK" withString:@"\u53ef\u5207\u6362\u4e3a\u5355\u624b\u6301\u63e1"];
            if (name.length && ![rewards containsObject:name]) [rewards addObject:name];
        }
    }
    return rewards;
}

static void tlr_add_pure_training(const TlrRoute *route, int group, NSMutableArray *rows) {
    if (group != 1 && group != 5) return;
    BOOL fighter = group == 1;
    int attribute = fighter ? route->strength : route->intellect;
    int other = fighter ? route->intellect : route->strength;
    int threshold = (21 * other + 20) / 19 + 1;
    [rows addObject:@[fighter ? @"属性方案 · 力量" : @"属性方案 · 智力",
                      [@(threshold) stringValue], [@(attribute) stringValue], NSNull.null]];

    int weapon = tlr_sum(route, 8, 6), mystic = tlr_sum(route, 14, 6), item = tlr_sum(route, 21, 6);
    int primary = fighter ? weapon : mystic;
    int secondary = fighter ? mystic : weapon;
    int needed = MAX((secondary + item) / 2 + 1, MAX(2 * secondary - item, 2 * item - secondary));
    [rows addObject:@[fighter ? @"技能方案 · 武器合计" : @"技能方案 · 魔法合计",
                      [@(needed) stringValue], [@(primary) stringValue], NSNull.null]];
}

static NSArray *tlr_routes(const TlrRoute *route) {
    const uint8_t *current = tlr_row(route->classes, route->job, 72);
    int family = tlr_u16(current + 6), group = tlr_u16(current + 2);
    BOOL fixed = (tlr_u16(current + 0x18) & 0x8000) != 0;
    BOOL qualifies[1024] = {0}, eligible[6] = {0};
    int first[1024], next = -1;
    for (int i = 0; i < 1024; i++) first[i] = -1;
    for (int i = 0; i < route->classes.count; i++) {
        const uint8_t *job = tlr_row(route->classes, i, 72);
        int other = tlr_u16(job + 6), style = tlr_u16(job + 2);
        if (other >= 1024 || style < 1 || style > 5 || (tlr_u16(job + 0x18) & 0x8000)) continue;
        BOOL same = other == family;
        if (same && job[8] > current[8] && (next < 0 || job[8] < tlr_row(route->classes, next, 72)[8])) next = i;
        if (!(same ? job[8] > current[8] : job[4] > current[4])) continue;
        if (!same && other > 0 && job[8] == 1) first[other] = i;
        if (!fixed && tlr_requirements(route, job, same, nil)) { qualifies[i] = YES; eligible[style] = YES; }
    }

    int byAttribute = -1;
    int selectedGroup = tlr_select_group(route, current, eligible, &byAttribute);
    BOOL cross = (group == 1 && selectedGroup == 5) || (group == 5 && selectedGroup == 1);
    BOOL advanceClass = current[9] || cross;
    int bestTier = -1, bestStage = -1;
    int bestCount = 0;
    BOOL winningFamily[1024] = {0};
    for (int i = 0; i < route->classes.count; i++) {
        if (!qualifies[i]) continue;
        const uint8_t *job = tlr_row(route->classes, i, 72);
        if (advanceClass ? tlr_u16(job + 2) != selectedGroup : tlr_u16(job + 6) != family) continue;
        int tier = advanceClass ? job[4] : 0;
        if (tier > bestTier || (tier == bestTier && job[8] > bestStage)) {
            bestTier = tier;
            bestStage = job[8];
            bestCount = 0;
            memset(winningFamily, 0, sizeof(winningFamily));
        }
        if (tier == bestTier && job[8] == bestStage) {
            winningFamily[tlr_u16(job + 6)] = YES;
            bestCount++;
        }
    }

    NSMutableArray *result = [NSMutableArray array];
    for (int i = 0; i < route->classes.count; i++) {
        const uint8_t *job = tlr_row(route->classes, i, 72);
        int other = tlr_u16(job + 6), style = tlr_u16(job + 2);
        BOOL isCurrent = i == route->job;
        if (!isCurrent && (fixed || other < 1 || other >= 1024 || i != first[other])) continue;
        const uint8_t *target = isCurrent && next >= 0 ? tlr_row(route->classes, next, 72) : job;
        NSString *name = tlr_class_name(route, job);
        if (!name.length) name = [NSString stringWithFormat:@"#%d", i];
        NSString *targetName = tlr_class_name(route, target);
        NSMutableArray *rows = [NSMutableArray array];
        NSString *summary;
        BOOL ready = NO;
        if (fixed) {
            summary = @"\u56fa\u5b9a\u804c\u4e1a\uff0c\u65e0\u6cd5\u8fdb\u884c\u901a\u5e38\u8f6c\u804c";
        } else if (isCurrent && next < 0) {
            summary = @"\u5f53\u524d\u804c\u4e1a\u5df2\u8fbe\u6700\u9ad8\u9636\u6bb5";
        } else {
            BOOL own = tlr_requirements(route, target, isCurrent, rows);
            if (!own) {
                summary = @"\u5148\u6ee1\u8db3\u76ee\u6807\u81ea\u8eab\u6761\u4ef6\uff0c\u518d\u68c0\u67e5\u9009\u7cfb\u4e0e\u4f18\u5148\u7ea7\u3002";
            } else if (advanceClass && style != selectedGroup) {
                summary = @"\u5f53\u524d\u5c5e\u6027\u4e0e\u6280\u80fd\u5408\u8ba1\u6307\u5411\u5176\u4ed6\u804c\u4e1a\u7cfb\u3002";
            } else if (!advanceClass && !isCurrent) {
                summary = @"\u5f53\u524d\u9636\u6bb5\u4f18\u5148\u5728\u539f\u804c\u4e1a\u7cfb\u664b\u7ea7\u3002";
            } else if (!bestCount) {
                summary = @"当前没有符合条件的候选。属性不含装备加成。";
            } else if (!winningFamily[other]) {
                summary = @"\u5176\u4ed6\u804c\u4e1a\u4f18\u5148";
            } else {
                ready = YES;
                if (bestCount > 1) summary = @"并列候选，结算时随机选择。";
                else summary = @"\u5f53\u524d\u6761\u4ef6\u6ee1\u8db3\uff0c\u8bf7\u4ee5\u6218\u6597\u7ed3\u7b97\u4e3a\u51c6\u3002";
            }
            if (own && advanceClass && style != selectedGroup) {
                tlr_add_check(rows, @"\u804c\u4e1a\u9009\u7cfb", [@(style) stringValue],
                              selectedGroup > 0 ? [@(selectedGroup) stringValue] : @"—", NO);
                tlr_add_pure_training(route, style, rows);
            }
        }
        int tier = MAX(1, MIN(job[4], 7));
        [result addObject:@{@"name": name, @"target": targetName, @"tier": @(tier), @"current": @(isCurrent),
                            @"ready": @(ready), @"style": @(style), @"rows": rows, @"summary": summary,
                            @"rewards": tlr_rewards(route, target)}];
    }
    return result;
}

// UI controls and formatting stay on the unit menu's guest thread. The guest
// renderer owns every text handle and consumes this frame before the next callback.
static NSArray<NSDictionary *> *tlr_native_routes;
static NSString *tlr_native_summary;
static TlrNativeFrame tlr_native_frame;
static uintptr_t tlr_trade_owner;
static BOOL tlr_rare_read(uintptr_t address, void *buffer, size_t length);
static uint32_t tlr_trade_visible_items[7], tlr_trade_visible_inventory[7];
static unsigned tlr_trade_visible_mask;
static void tlr_item_sources_input(uint64_t *r);
static uint32_t tlr_trade_locked_items[7], tlr_trade_locked_records[7];
static unsigned tlr_trade_locked_mask;
static void tlr_trade_item_observe(uint64_t *r, int param) {
    (void)param;
    uint8_t item[0x40]; int32_t first = 0;
    if (!tlr_rare_read(r[25], item, sizeof(item)) ||
        !tlr_rare_read(r[20] + 0x284, &first, sizeof(first))) return;
    int64_t line = (int64_t)r[22] - first;
    uint32_t key, inventory;
    memcpy(&key, item + 0x24, 4); memcpy(&inventory, item + 0x28, 4);
    if (line < 0 || line >= 7) return;
    if (item[0x3c] & 1) {
        tlr_trade_locked_items[line] = key;
        tlr_trade_locked_records[line] = inventory;
        tlr_trade_locked_mask |= 1u << line;
    }
    if (item[0x20] != 6 ||
        (key >> 16) != 0x8b || (inventory >> 16) != 0xe9) return;
    tlr_trade_visible_items[line] = key;
    tlr_trade_visible_inventory[line] = inventory;
    tlr_trade_visible_mask |= 1u << line;
}
static void tlr_trade_observe(uint64_t *registers, int param) {
    (void)param;
    tlr_trade_owner = registers[20];
    LOG("TLR trade probe: shop owner=%p", (void *)tlr_trade_owner);
}
static NSUInteger tlr_native_selected, tlr_native_page;
static uint64_t tlr_native_last_buttons;
static BOOL tlr_native_closing;
static _Atomic BOOL tlr_native_open;

typedef enum { TLR_WHITE, TLR_GOLD, TLR_AQUA, TLR_RED, TLR_GRAY, TLR_PURPLE, TLR_SALMON, TLR_PINK, TLR_GREEN } TlrInk;
static void tlr_frame_line(TlrNativeFrame *frame, float x, float y, float scale, TlrInk ink, NSString *text) {
    if (!text.length || frame->count >= TLR_NATIVE_LINES) return;
    static const float inks[][4] = {
        {1, 1, 1, 1}, {.99f, .77f, .31f, 1}, {.37f, .94f, .98f, 1},
        {1, .37f, .39f, 1}, {.68f, .70f, .76f, 1},
        {.88f, .48f, .89f, 1}, {1, .65f, .56f, 1}, {1, .27f, .72f, 1}, {.52f, 1, .49f, 1},
    };
    TlrNativeLine *line = &frame->lines[frame->count++];
    line->x = x;
    line->y = y;
    line->scale = tlr_custom_text_scale(scale);
    memcpy(line->color, inks[ink], sizeof(line->color));
    NSUInteger n = MIN(text.length, TLR_NATIVE_CHARS - 2);
    [text getCharacters:line->text range:NSMakeRange(0, n)];
    line->text[n] = 0xe001;
    line->text[n + 1] = 0xe00b;
    line->bytes = (uint32_t)(2 * (n + 2));
}

static void tlr_line(float x, float y, float scale, TlrInk ink, NSString *text) {
    tlr_frame_line(&tlr_native_frame, x * 1.5f, y * 1.5f, scale * 1.5f, ink, text);
}

#include "tlr_skill_xp.inc"
#include "tlr_battle_skill_xp.inc"
#include "tlr_weapon_name.inc"
static NSDictionary *tlr_rare_map_snapshot(void);
#include "tlr_tracking_core.inc"
#include "tlr_chest_map.inc"
static void tlr_battle_loot_hud_ready(void);
#include "tlr_enemy_hp.inc"
static uint64_t tlr_member_notice_tick(TlrNativeFrame *frame, NSString *scene, BOOL city, uint64_t now);
#include "tlr_rare_notice.inc"
#include "tlr_equip_xp.inc"
#include "tlr_trade_points.inc"
#include "tlr_enemy_scale.inc"
#include "tlr_enemy_scale_menu.inc"
#include "tlr_direct_touch.inc"
#include "tlr_skill_gain.inc"
#include "tlr_material_progress.inc"
#include "tlr_guild_field.inc"
static const uint64_t tlr_quick_load_chord = DM_BTN_LS | DM_BTN_L;
static const uint64_t tlr_return_title_chord = DM_BTN_LS | DM_BTN_RS;
static const uint64_t tlr_position_face_buttons = DM_BTN_X | DM_BTN_Y | DM_BTN_A | DM_BTN_B;
#include "tlr_tracking_menu.inc"
#include "tlr_bestiary_kills.inc"
#include "tlr_bestiary.inc"
#include "tlr_quest_auto.inc"
#include "tlr_quest_menu.inc"
static void tlr_battle_loot_begin(void);
static void tlr_battle_loot_end(void);
#include "tlr_bestiary_battle.inc"
#include "tlr_tracking_save.inc"
#include "tlr_rare_minimap.inc"
#include "tlr_field_hud.inc"
#include "tlr_material_hud.inc"
#include "tlr_field_enemy_hp.inc"
#include "tlr_awakening_talk.inc"
#include "tlr_item_sources.inc"
#include "tlr_field_exit.inc"
#include "tlr_field_position.inc"
#include "tlr_map_travel.inc"
#include "tlr_material_share.inc"

enum { TLR_ROUTES_VISIBLE = 5, TLR_CONDITIONS_VISIBLE = 4 };
static void tlr_rect(float x, float y, float width, float height,
                     float red, float green, float blue, float alpha) {
    if (tlr_native_frame.rect_count >= TLR_NATIVE_RECTS) return;
    TlrNativeRect *rect = &tlr_native_frame.rects[tlr_native_frame.rect_count++];
    *rect = (TlrNativeRect){x * 1.5f, y * 1.5f, width * 1.5f, height * 1.5f,
                           {red, green, blue, alpha}};
}

static float tlr_text_units(NSString *text) {
    float units = 0;
    for (NSUInteger i = 0; i < text.length; i++) {
        unichar c = [text characterAtIndex:i];
        units += c == ' ' ? .30f : c < 128 ? .56f : 1.f;
    }
    return MAX(units, 1);
}
#include "tlr_restock_notice.inc"
#include "tlr_battle_loot_notice.inc"
#include "tlr_battle_share.inc"
#include "tlr_item_acquisition.inc"
#include "tlr_wiki_tracking.inc"

static void tlr_fit_line(float x, float y, float width, float scale, TlrInk ink, NSString *text) {
    tlr_line(x, y, MIN(scale, width / (30.f * tlr_text_units(text))), ink, text);
}

static void tlr_native_format(void) {
    NSArray<NSDictionary *> *routes = tlr_native_routes;
    NSDictionary *selected = routes[tlr_native_selected];
    int tier = [selected[@"tier"] intValue];
    int minimum_tier = 7;
    for (NSDictionary *route in routes) minimum_tier = MIN(minimum_tier, [route[@"tier"] intValue]);
    int first_tier = MIN(5, MAX(minimum_tier, tier - 2));
    NSUInteger chosen_row = 0;
    for (NSUInteger i = 0; i < tlr_native_selected; i++)
        if ([routes[i][@"tier"] intValue] == tier) chosen_row++;
    tlr_native_frame.count = tlr_native_frame.rect_count = 0;
    NSString *caption = @"                      \u67e5\u770b\u8f6c\u804c\u8def\u7ebf\u548c\u6761\u4ef6";
    [caption getCharacters:tlr_native_frame.help_text range:NSMakeRange(0, caption.length)];
    tlr_native_frame.help_text[caption.length] = 0xe001;
    tlr_native_frame.help_text[caption.length + 1] = 0xe00b;

    // Match the original mod: a translucent right-side panel, three tier
    // columns, selection glow, rewards, then a four-column requirements table.
    for (int i = 0; i < 16; i++)
        tlr_rect(620 + i * 38.125f, 150, 38.125f, 377, .003f, .006f, .014f, .62f + .020f * i);
    for (int column = 0; column < 3; column++) {
        int shown_tier = first_tier + column;
        float x = 640 + column * 195;
        tlr_line(x, 165, .72f, TLR_GOLD,
                 [NSString stringWithFormat:@"\u7b2c %d \u9636", shown_tier]);
        NSUInteger row = 0;
        NSUInteger start = shown_tier == tier && chosen_row >= TLR_ROUTES_VISIBLE ?
                           chosen_row + 1 - TLR_ROUTES_VISIBLE : 0;
        for (NSUInteger i = 0; i < routes.count; i++) {
            NSDictionary *route = routes[i];
            if ([route[@"tier"] intValue] != shown_tier) continue;
            NSUInteger index = row++;
            if (index < start || index - start >= TLR_ROUTES_VISIBLE) continue;
            float y = 193 + 22 * (index - start);
            BOOL focused = i == tlr_native_selected;
            if (focused) {
                for (int j = 0; j < 20; j++) {
                    float alpha = .27f * (1.f - j / 20.f);
                    tlr_rect(x - 8 + j * 9.3f, y - 2, 9.3f, 22, .86f, .91f, .94f, alpha);
                }
                tlr_line(x - 17, y - 2, .66f, TLR_GOLD, @">");
            }
            int style = [route[@"style"] intValue];
            TlrInk ink = style == 5 ? TLR_PURPLE : style == 4 ? TLR_SALMON : TLR_AQUA;
            tlr_line(x, y, .62f, ink, route[@"name"]);
        }
        if (row > TLR_ROUTES_VISIBLE) {
            tlr_rect(x + 178, 192, 1, 106, .65f, .69f, .77f, .35f);
            tlr_rect(x + 178, 192 + 106.f * start / row, 1.5f,
                     106.f * TLR_ROUTES_VISIBLE / row, .88f, .76f, .31f, .95f);
        }
    }
    if (first_tier > 1) tlr_line(625, 235, .66f, TLR_WHITE, @"<");
    if (first_tier < 5) tlr_line(1206, 235, .66f, TLR_WHITE, @">");
    tlr_rect(638, 304, 570, 1.1f, .58f, .62f, .72f, .85f);
    tlr_rect(638 + 570.f * (first_tier - 1) / 7, 304, 570.f * 3 / 7, 1.4f, 1, .81f, .28f, 1);

    NSString *target = [selected[@"target"] length] ? selected[@"target"] : selected[@"name"];
    tlr_line(640, 322, .73f, TLR_AQUA, target);
    tlr_line(640, 351, .57f, TLR_GOLD, @"\u804c\u4e1a\u5956\u52b1:");
    NSArray *rewards = selected[@"rewards"];
    NSString *reward = rewards.count ? [rewards componentsJoinedByString:@" / "] : @"—";
    // Prefer the original mod's single bonus line; long descriptions wrap
    // at word boundaries and fit within the two reserved lines.
    NSMutableArray *bonus_lines = [NSMutableArray array];
    NSUInteger split = reward.length;
    if (tlr_text_units(reward) > 38) {
        float half = tlr_text_units(reward) / 2;
        for (NSUInteger i = 1; i < reward.length; i++) {
            if (tlr_text_units([reward substringToIndex:i]) >= half) { split = i; break; }
        }
        NSRange space = [reward rangeOfString:@" " options:NSBackwardsSearch range:NSMakeRange(0, split)];
        if (space.location != NSNotFound && space.location > split / 2) split = space.location;
    }
    [bonus_lines addObject:[reward substringToIndex:split]];
    if (split < reward.length) [bonus_lines addObject:[[reward substringFromIndex:split] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]];
    for (NSUInteger i = 0; i < bonus_lines.count; i++)
        tlr_fit_line(724, 352 + 16 * i, 480, .48f, TLR_WHITE, bonus_lines[i]);
    NSArray *checks = selected[@"rows"];
    NSUInteger pages = MAX(1, (checks.count + TLR_CONDITIONS_VISIBLE - 1) / TLR_CONDITIONS_VISIBLE);
    static const float columns[] = {640, 830, 1000, 1125};
    NSArray *headings = @[@"\u6761\u4ef6", @"\u8981\u6c42", @"\u5f53\u524d", @"\u72b6\u6001"];
    tlr_rect(635, 383, 575, 25, .018f, .026f, .045f, .92f);
    for (int i = 0; i < 4; i++) tlr_line(columns[i], 387, .58f, TLR_WHITE, headings[i]);
    for (int i = 0; i <= 4; i++) tlr_rect(635, 410 + i * 25, 575, .55f, .45f, .50f, .60f, .30f);
    for (int i = 1; i < 4; i++) tlr_rect(columns[i] - 8, 384, .5f, 126, .45f, .50f, .60f, .24f);
    NSUInteger first = tlr_native_page * TLR_CONDITIONS_VISIBLE;
    for (NSUInteger i = first; i < checks.count && i - first < TLR_CONDITIONS_VISIBLE; i++) {
        NSArray *check = checks[i];
        BOOL plan = check[3] == NSNull.null;
        BOOL met = !plan && [check[3] boolValue];
        NSString *status = plan ? @"\u53c2\u8003" : met ? @"\u6ee1\u8db3" : @"\u4e0d\u6ee1\u8db3";
        float y = 414 + 25 * (i - first);
        for (int j = 0; j < 3; j++) tlr_fit_line(columns[j], y, (j == 0 ? 180 : j == 1 ? 160 : 115), .55f, TLR_WHITE, check[j]);
        tlr_line(columns[3], y, .55f, plan ? TLR_GRAY : met ? TLR_AQUA : TLR_RED, status);
    }
    if (!checks.count) tlr_line(640, 414, .56f, TLR_GRAY, selected[@"summary"]);
    if (checks.count) tlr_fit_line(638, 515, 445, .42f, TLR_WHITE, selected[@"summary"]);
    tlr_line(1100, 515, .43f, TLR_WHITE,
             [NSString stringWithFormat:@"LB / RB   %lu / %lu", (unsigned long)tlr_native_page + 1, (unsigned long)pages]);
    tlr_native_frame.revision++;
}

static BOOL tlr_native_navigate(uint64_t pressed) {
    NSArray<NSDictionary *> *routes = tlr_native_routes;
    NSInteger next = (NSInteger)tlr_native_selected;
    int tier = [routes[tlr_native_selected][@"tier"] intValue];
    if (pressed & (DM_BTN_L | DM_BTN_R)) {
        NSUInteger pages = MAX(1, ([routes[tlr_native_selected][@"rows"] count] + TLR_CONDITIONS_VISIBLE - 1) / TLR_CONDITIONS_VISIBLE);
        if ((pressed & DM_BTN_R) && tlr_native_page + 1 < pages) tlr_native_page++;
        else if ((pressed & DM_BTN_L) && tlr_native_page) tlr_native_page--;
        else return NO;
        return YES;
    }
    if (pressed & (DM_BTN_UP | DM_BTN_DOWN)) {
        NSInteger step = (pressed & DM_BTN_DOWN) ? 1 : -1;
        for (NSInteger i = next + step; i >= 0 && i < (NSInteger)routes.count; i += step)
            if ([routes[(NSUInteger)i][@"tier"] intValue] == tier) { next = i; break; }
    } else if (pressed & (DM_BTN_LEFT | DM_BTN_RIGHT)) {
        int direction = (pressed & DM_BTN_RIGHT) ? 1 : -1, distance = 8;
        for (NSUInteger i = 0; i < routes.count; i++) {
            int delta = direction * ([routes[i][@"tier"] intValue] - tier);
            if (delta > 0 && delta < distance) { next = (NSInteger)i; distance = delta; }
        }
    }
    if (next == (NSInteger)tlr_native_selected) return NO;
    tlr_native_selected = (NSUInteger)next;
    tlr_native_page = 0;
    return YES;
}

static void tlr_native_close(void) {
    tlr_native_frame.show = 0;
    tlr_native_routes = nil;
    tlr_native_summary = nil;
    tlr_native_closing = NO;
    atomic_store(&tlr_native_open, NO);
    dm_input_hold(0);
    LOG("TLR Class Route: closed");
}

static _Atomic bool tlr_title_return_pending;
static _Atomic bool tlr_title_chord_held;

static bool tlr_title_return_available(void) {
    return !strcmp(dm_main_build(), "3a8d0f8ee79cf08a48e975dbcb8de5ff") &&
        (gate_obs_present(OBS_TLR_GAME_FRAME) || tlr_position_available());
}

static bool tlr_title_return_ready(uintptr_t base) {
    if (!base) return false;
    uintptr_t controller = tlr_field_controller(base);
    uintptr_t camera = controller ? tlr_rare_ptr(controller + 0x630) : 0;
    float fade;
    // Keep the request queued through the loading fade. Movement can be
    // disabled in dialogue, battle or a menu without blocking this request.
    return camera && tlr_rare_read(camera + 0x504, &fade, sizeof(fade)) && fade >= 0 && fade < .99f;
}

static enum { TLR_TITLE_SCENE_UNKNOWN, TLR_TITLE_SCENE_TITLE, TLR_TITLE_SCENE_GAME }
tlr_title_return_scene(uintptr_t base) {
    uintptr_t slot = base ? tlr_rare_ptr(base + 0x6b69100) : 0;
    uintptr_t state = slot ? tlr_rare_ptr(slot) : 0;
    uintptr_t scene = state ? tlr_rare_ptr(state + 0x170) : 0;
    uint16_t prefix[4];
    if (!scene || !tlr_rare_read(scene, prefix, sizeof(prefix)) || !prefix[0]) return TLR_TITLE_SCENE_UNKNOWN;
    if (prefix[0] == 'T' && prefix[1] == 'T' && prefix[2] == 'L' && prefix[3] == '_') return TLR_TITLE_SCENE_TITLE;
    return TLR_TITLE_SCENE_GAME;
}

#include "tlr_quick_load.inc"

static void tlr_route_panel(uint64_t *registers, int param) {
    if (param == 2) {
        tlr_dig_map_frame_tick(&tlr_dig_map_state);
        registers[11] = tlr_trade_tick();
        registers[10] = tlr_rare_notice_tick();
        uint64_t now = now_ns();
        tlr_battle_share_tick(now);
        static uint64_t next_tracking_poll;
        if (now >= next_tracking_poll) {
            next_tracking_poll = now + UINT64_C(1000000000);
            if (tlr_quick_load_stage == TLR_QUICK_LOAD_IDLE &&
                (tlr_field_hud_seen || atomic_load(&tlr_tracking_load_epoch)) &&
                tlr_title_return_scene(tlr_rare_frame.main_base) == TLR_TITLE_SCENE_GAME)
                tlr_wiki_tracking_poll();
        }
        uintptr_t battle_loot = tlr_battle_loot_tick(tlr_rare_frame.main_base, now);
        if (battle_loot) registers[10] = battle_loot;
        registers[12] = tlr_equip_tick();
        if (atomic_load(&tlr_native_open)) tlr_native_frame.show = 4;
        registers[15] = atomic_load(&tlr_native_open) || tlr_native_frame.allocated || tlr_native_frame.help_count ? (uintptr_t)&tlr_native_frame : 0;
        uintptr_t scale_menu = tlr_scale_menu_tick();
        if (scale_menu) registers[15] = scale_menu;
        uintptr_t sources = tlr_item_sources_tick();
        if (sources) registers[15] = sources;
        if ((tlr_field_hud_seen && !registers[15]) || tlr_material_menu || sources)
            tlr_material_share_tick(tlr_rare_mini_frame.main_base);
        if (!tlr_dig_map_state.panel && !registers[15] && !registers[11] && !registers[12])
            registers[15] = tlr_material_hud_tick(tlr_rare_frame.main_base, tlr_field_hud_scene);
        tlr_field_hud_seen = NO;
        tlr_field_hud_scene = nil;
        return;
    }
    if (param == 1) {
        // Keep the native foreground, portrait and unit statistics visible.
        return;
    }
    registers[14] = tlr_skill_retire();
    registers[15] = 0; // x15 is scratch at the start of the menu manager draw.
    if (tlr_scale_menu_open || tlr_tracking_menu_open || tlr_bestiary_open || tlr_quest_open) return;
    if (!atomic_load(&tlr_native_open) && !tlr_native_frame.allocated && !tlr_native_frame.help_count) return;
    if (!tlr_native_frame.show) return;
    uint64_t buttons; int32_t axes[4];
    dm_input_peek(&buttons, axes);
    // Match the original menu's left-stick and D-pad navigation. Shoulder
    // buttons come from the same Npad input path as the rest of the game.
    if (axes[0] < -16000) buttons |= DM_BTN_LEFT;
    if (axes[0] > 16000) buttons |= DM_BTN_RIGHT;
    if (axes[1] > 16000) buttons |= DM_BTN_UP;
    if (axes[1] < -16000) buttons |= DM_BTN_DOWN;
    uint64_t pressed = buttons & ~tlr_native_last_buttons;
    tlr_native_last_buttons = buttons;
    if (pressed & DM_BTN_B) tlr_native_closing = YES;
    if (tlr_native_closing) {
        if (!(buttons & DM_BTN_B)) tlr_native_close();
        return;
    }
    @autoreleasepool {
        if (tlr_native_navigate(pressed)) tlr_native_format();
    }
    if (atomic_load(&tlr_native_open)) {
        tlr_native_frame.show = 5;
        registers[15] = (uintptr_t)&tlr_native_frame;
    }
}

static void tlr_route_confirm(uint64_t *registers, int param) {
    (void)param;
    if ((uint32_t)registers[8] != 4 || atomic_load(&tlr_native_open)) return;
    const uint8_t *base = NULL;
    for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { base = (const uint8_t *)g_mod[i].base; break; }
    @autoreleasepool {
        TlrRoute route = {0};
        if (!base || !tlr_snapshot(base, (const uint8_t *)registers[19], &route)) {
            LOG("[RED] TLR Class Route: selected unit data was unavailable");
            return;
        }
        tlr_native_routes = tlr_routes(&route);
        if (!tlr_native_routes.count) return;
        const uint8_t *job = tlr_row(route.classes, route.job, 72);
        tlr_native_summary = [NSString stringWithFormat:@"当前职业 %@    力量 %d    智力 %d    觉醒 %d / 6",
                              tlr_class_name(&route, job), route.strength, route.intellect, route.awakening];
        tlr_native_selected = tlr_native_page = 0;
        for (NSUInteger i = 0; i < tlr_native_routes.count; i++)
            if ([tlr_native_routes[i][@"current"] boolValue]) { tlr_native_selected = i; break; }
        tlr_native_frame.main_base = (uintptr_t)base;
        tlr_native_frame.show = 4;
        int32_t axes[4];
        dm_input_peek(&tlr_native_last_buttons, axes);
        tlr_native_format();
        dm_input_hold(1);
        atomic_store(&tlr_native_open, YES);
        LOG("TLR Class Route: native page unit=%d class=%d STR=%d INT=%d routes=%lu lines=%u",
            route.unit, route.job, route.strength, route.intellect,
            (unsigned long)tlr_native_routes.count, tlr_native_frame.count);
    }
}

static void tlr_game_frame(uint64_t *registers, int param) {
    bool world_exit_hook = param >= 3;
    bool field_hud = tlr_field_hud_seen;
    tlr_route_panel(registers, world_exit_hook ? 2 : param);
    bool blocked = tlr_dig_map_state.panel || atomic_load(&tlr_native_open) || tlr_item_sources_open ||
        tlr_scale_menu_open || tlr_tracking_menu_open || tlr_bestiary_open || tlr_quest_open;
    uintptr_t world_exit = world_exit_hook ? tlr_field_exit_tick(tlr_rare_frame.main_base, field_hud, blocked) : 0;
    uint64_t buttons = dm_input_held_buttons();
    uintptr_t base = tlr_rare_frame.main_base;
    static bool quick_held, close_reward_first;
    bool want_quick = (buttons & tlr_quick_load_chord) == tlr_quick_load_chord;
    bool start_quick = want_quick && !quick_held && gate_obs_present(OBS_TLR_QUICK_LOAD);
    quick_held = want_quick;
    if (start_quick && tlr_title_return_scene(base) != TLR_TITLE_SCENE_UNKNOWN)
        tlr_quick_load_begin(base, tlr_title_return_scene(base) == TLR_TITLE_SCENE_TITLE);
    if (tlr_quick_load_stage != TLR_QUICK_LOAD_IDLE && now_ns() >= tlr_quick_load_deadline)
        tlr_quick_load_finish(base, false);

    bool held = (buttons & tlr_return_title_chord) == tlr_return_title_chord;
    bool was_held = atomic_exchange(&tlr_title_chord_held, held);
    if (held && !was_held && !start_quick && tlr_quick_load_stage == TLR_QUICK_LOAD_IDLE &&
        tlr_title_return_scene(base) == TLR_TITLE_SCENE_GAME) {
        LOG("TLR: L3+R3 requested return to title");
        atomic_store(&tlr_title_return_pending, true);
    }
    bool pending = atomic_load(&tlr_title_return_pending);
    bool position_shortcuts_enabled = !blocked && !world_exit && !pending &&
        tlr_quick_load_stage == TLR_QUICK_LOAD_IDLE && !tlr_position_pending;
    atomic_store(&tlr_position_shortcut_base, position_shortcuts_enabled ? base : 0);
    int position_shortcut = atomic_exchange(&tlr_position_shortcut, TLR_POSITION_SHORTCUT_NONE);
    if (!position_shortcuts_enabled) position_shortcut = TLR_POSITION_SHORTCUT_NONE;
    bool field_load = tlr_quick_load_stage == TLR_QUICK_LOAD_FIELD;
    bool leaving = pending || field_load;
    bool reward_open = leaving && base && tlr_material_reward_open(base);
    if (reward_open && !close_reward_first)
        tlr_position_message(base, @"\u786e\u8ba4\u62fe\u53d6\u63d0\u793a\u540e\u7ee7\u7eed", TLR_GOLD, "waiting for native reward confirmation");
    close_reward_first = leaving && (close_reward_first || reward_open);
    // The native reward dismissal owns the movement lock. Leaving while its
    // window is still up bypasses its cleanup and can lock the next session.
    bool reward_closed = !close_reward_first || (!reward_open && tlr_field_control_state(tlr_field_controller(base)) == 1);
    bool return_to_title = pending && reward_closed && tlr_title_return_ready(base) &&
        atomic_exchange(&tlr_title_return_pending, false);
    registers[13] = 0;
    bool open_field_load = field_load && reward_closed && !blocked && tlr_quick_load_map_ready(base, field_hud);
    if (tlr_quick_load_stage == TLR_QUICK_LOAD_TRAVEL) {
        registers[13] = tlr_quick_load_travel(base);
        if (!registers[13]) tlr_quick_load_finish(base, false);
    } else if (tlr_quick_load_stage == TLR_QUICK_LOAD_UNLOAD || tlr_quick_load_stage == TLR_QUICK_LOAD_DISPATCHED) {
        registers[13] = tlr_quick_load_after_travel(base);
    } else if (open_field_load || return_to_title) {
        // The title world is already active, so leave its native state alone.
        if (tlr_title_return_scene(tlr_rare_frame.main_base) == TLR_TITLE_SCENE_TITLE) return;
        if (atomic_load(&tlr_native_open)) tlr_native_close();
        if (tlr_item_sources_open) tlr_item_sources_close();
        tlr_scale_menu_open = tlr_tracking_menu_open = tlr_bestiary_open = tlr_quest_open = NO;
        tlr_material_menu = NO;
        tlr_battle_loot_end();
        tlr_position_cancel_pending(atomic_load(&tlr_tracking_load_epoch));
        tlr_travel_cancel();
        atomic_store(&tlr_position_request, 0);
        dm_input_hold(0);
        close_reward_first = false;
        if (open_field_load) {
            registers[13] = tlr_quick_load_open_list();
            return;
        }
        if (tlr_quick_load_stage == TLR_QUICK_LOAD_RETURN) {
            tlr_quick_load_stage = TLR_QUICK_LOAD_TITLE;
            tlr_quick_load_deadline = now_ns() + UINT64_C(30000000000);
            dm_input_hold(1);
        }
        LOG("TLR: delivering return-to-title request to the game");
        registers[13] = 1;
    } else if (tlr_position_available() &&
        (tlr_quick_load_stage == TLR_QUICK_LOAD_IDLE || tlr_quick_load_stage == TLR_QUICK_LOAD_RETURN)) {
        registers[13] = tlr_position_tick(tlr_rare_frame.main_base, param == 4, blocked, position_shortcut);
        if (world_exit || tlr_position_pending || registers[13]) tlr_travel_pending_monster = nil;
        if (!registers[13] && !world_exit && !tlr_position_pending && param == 4 &&
            tlr_quick_load_stage == TLR_QUICK_LOAD_IDLE && !pending)
            registers[13] = tlr_travel_tick(base, blocked);
        if (!registers[13]) registers[13] = world_exit;
    }
    if (now_ns() < tlr_position_notice_until) registers[10] = (uintptr_t)&tlr_position_notice;
}

static void tlr_class_route_init(void) {
    if (strcmp(dm_main_build(), "3a8d0f8ee79cf08a48e975dbcb8de5ff")) return;
    if (tlr_position_available()) dm_input_set_button_filter(tlr_position_filter_buttons);
    if (gate_obs_present(OBS_TLR_DIRECT_TOUCH)) gate_obs_set(OBS_TLR_DIRECT_TOUCH, tlr_touch_observe);
    if (gate_obs_present(OBS_TLR_RESTOCK)) gate_obs_set(OBS_TLR_RESTOCK, tlr_restock_observe);
    if (gate_obs_present(OBS_TLR_WEAPON_UPGRADE)) gate_obs_set(OBS_TLR_WEAPON_UPGRADE, tlr_weapon_upgrade_observe);
    if (gate_obs_present(OBS_TLR_QUICK_LOAD)) {
        tlr_tracking_did_load = tlr_quick_load_complete;
        gate_obs_set(OBS_TLR_QUICK_LOAD, tlr_quick_load_observe);
        if (gate_obs_present(OBS_TLR_FIELD_QUICK_LOAD))
            gate_obs_set(OBS_TLR_FIELD_QUICK_LOAD, tlr_quick_load_field_observe);
    }
    if (gate_obs_present(OBS_TLR_AWAKENING_TALK)) gate_obs_set(OBS_TLR_AWAKENING_TALK, tlr_awakening_talk);
    if (gate_obs_present(OBS_TLR_TRADE)) gate_obs_set(OBS_TLR_TRADE, tlr_trade_observe);
    if (gate_obs_present(OBS_TLR_TRADE_ITEM)) gate_obs_set(OBS_TLR_TRADE_ITEM, tlr_trade_item_observe);
    if (gate_obs_present(OBS_TLR_SCALE_HP)) gate_obs_set(OBS_TLR_SCALE_HP, tlr_scale_hp);
    if (gate_obs_present(OBS_TLR_SCALE_ACTION)) gate_obs_set(OBS_TLR_SCALE_ACTION, tlr_scale_action);
    if (gate_obs_present(OBS_TLR_MATERIAL_RECIPE)) gate_obs_set(OBS_TLR_MATERIAL_RECIPE,tlr_recipe_input);
    tlr_tracking_save_init();
    tlr_bestiary_battle_init();
    tlr_battle_share_tick(now_ns());
    tlr_acquisition_init();
    tlr_scale_settings_load();
    if (gate_obs_present(OBS_TLR_SKILL_GAIN)) gate_obs_set(OBS_TLR_SKILL_GAIN, tlr_skill_gain_observe);
    if (gate_obs_present(OBS_TLR_BATTLE_SKILL_XP)) gate_obs_set(OBS_TLR_BATTLE_SKILL_XP, tlr_battle_skill_xp);
    if (gate_obs_present(OBS_TLR_WEAPON_NAME)) gate_obs_set(OBS_TLR_WEAPON_NAME, tlr_weapon_name_observe);
    if (gate_obs_present(OBS_SCALE_MENU_CONFIRM)) gate_obs_set(OBS_SCALE_MENU_CONFIRM, tlr_scale_menu_confirm);
    if (gate_obs_present(OBS_SCALE_MENU_PANEL)) gate_obs_set(OBS_SCALE_MENU_PANEL, tlr_scale_menu_observe);
    if (gate_obs_present(OBS_TLR_CHEST_MAP)) tlr_chest_map_init();
    if (gate_obs_present(OBS_TLR_ENEMY_HP)) gate_obs_set(OBS_TLR_ENEMY_HP, tlr_enemy_hp);
    if (gate_obs_present(OBS_TLR_FIELD_ENEMY_HP)) gate_obs_set(OBS_TLR_FIELD_ENEMY_HP, tlr_field_enemy_hp_caption);
    if (gate_obs_present(OBS_TLR_RARE_MINIMAP)) gate_obs_set(OBS_TLR_RARE_MINIMAP, tlr_rare_minimap);
    if (gate_obs_present(OBS_TLR_ANCIENT_MINIMAP)) gate_obs_set(OBS_TLR_ANCIENT_MINIMAP, tlr_field_minimap_access);
    if (gate_obs_present(OBS_TLR_ANCIENT_AREA_MAP)) gate_obs_set(OBS_TLR_ANCIENT_AREA_MAP, tlr_field_area_map_access);
    if (gate_obs_present(OBS_TLR_EQUIP_XP)) gate_obs_set(OBS_TLR_EQUIP_XP, tlr_equip_observe);
    if (gate_obs_present(OBS_TLR_UNIT_FOCUS)) gate_obs_set(OBS_TLR_UNIT_FOCUS, tlr_unit_focus_observe);
    if (tlr_title_return_available()) gate_obs_set(OBS_TLR_GAME_FRAME, tlr_game_frame);
    if (tlr_position_available()) {
        gate_obs_set(OBS_TLR_POSITION_FRAME, tlr_game_frame);
        tlr_position_sync_request();
#if !TARGET_OS_IPHONE
        atexit(tlr_position_sync_flush);
#endif
    }
    if (!gate_obs_present(OBS_TLR_CLASS_ROUTE) || !gate_obs_present(OBS_TLR_CLASS_PANEL)) return;
    gate_obs_set(OBS_TLR_CLASS_ROUTE, tlr_route_confirm);
    gate_obs_set(OBS_TLR_CLASS_PANEL, tlr_route_panel);
    if (gate_obs_present(OBS_TLR_SKILL_XP)) gate_obs_set(OBS_TLR_SKILL_XP, tlr_skill_xp);
}
