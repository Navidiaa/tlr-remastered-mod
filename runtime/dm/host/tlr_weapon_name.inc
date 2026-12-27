#include "tlr_native_text.h"
#include <stdbool.h>
#include "tlr_equipment_xp_names.h"

enum {
    TLR_WEAPON_SPEED_NAME = 1,
    TLR_WEAPON_POWER_NAME = 2,
    TLR_OTHER_EQUIPMENT_NAME = 4,
    TLR_EQUIPMENT_TYPE_MASK = 7,
    TLR_EQUIPMENT_XP_SHIFT = 3,
    TLR_EQUIPMENT_XP_CONFLICT = 31,
    TLR_ACCESSORY_RANK_SHIFT = 8,
    TLR_WEAPON_TEXT_ID_LIMIT = 200000,
    TLR_WEAPON_NAME_READY = 0x574e414d, // menu_test.S
};

// Reuse the same type test in the native name hook and the equipment preview.
static bool tlr_weapon_type(TlrTable categories, TlrTable types, const uint8_t *row) {
    const uint8_t *category = tlr_row(categories, tlr_s16(row + 0x24), 32);
    const uint8_t *type = category ? tlr_row(types, tlr_s16(category + 4), 8) : NULL;
    return type && type[3];
}

static uint16_t tlr_weapon_marker(uint16_t tag) {
    tag &= TLR_EQUIPMENT_TYPE_MASK;
    if (tag == TLR_WEAPON_SPEED_NAME) return 0x901f;
    if (tag == TLR_WEAPON_POWER_NAME) return 0x529b;
    return 0;
}

static const uint16_t *tlr_weapon_name_tags(const uint8_t *link, int text_count) {
    static _Thread_local struct {
        const uint8_t *manager, *texts, *equipment, *names;
        int text_count;
        uint16_t tags[TLR_WEAPON_TEXT_ID_LIMIT];
    } cache;

    const uint8_t *manager = tlr_pointer(link + 0x28);
    const uint8_t *texts = tlr_pointer(link + 0x38);
    if (!manager || !texts) return NULL;
    TlrTable equipment = tlr_table(manager, 0x7f);
    TlrTable names = tlr_table(manager, 0x25);
    if (!tlr_row(equipment, 0, 128) || equipment.count > 16384 ||
        !tlr_row(names, 0, 20)) return NULL;
    if (cache.manager == manager && cache.texts == texts && cache.text_count == text_count &&
        cache.equipment == equipment.data && cache.names == names.data) return cache.tags;

    TlrTable categories = tlr_table(manager, 0x7e);
    TlrTable types = tlr_table(manager, 0x83);
    if (!tlr_row(categories, 0, 32) || !tlr_row(types, 0, 8)) return NULL;

    memset(cache.tags, 0, (size_t)text_count * sizeof(cache.tags[0]));
    for (int i = 1; i < equipment.count; i++) {
        const uint8_t *row = tlr_row(equipment, i, 128);
        if (row[0x22]) continue; // Internal copies can share names with visible weapons.
        const uint8_t *name = tlr_row(names, tlr_s16(row), 20);
        if (!name) continue;
        // The native variant award subtracts km_exp_technique from km_exp_power.
        int bias = row[0x4c] - row[0x4b];
        uint8_t tag = TLR_OTHER_EQUIPMENT_NAME;
        if (bias && tlr_weapon_type(categories, types, row))
            tag = bias > 0 ? TLR_WEAPON_POWER_NAME : TLR_WEAPON_SPEED_NAME;
        const uint8_t *category = tlr_row(categories, tlr_s16(row + 0x24), 32);
        unsigned rank = category && category[13] ? row[0x6d] : 0;
        unsigned xp = (size_t)i < sizeof(tlr_equipment_xp_rows) ? tlr_equipment_xp_rows[i] : 0;
        for (int form = 0; form < 4; form++) {
            int id = tlr_i32(name + form * 4);
            if (id < 0 || id >= text_count) continue;
            uint16_t previous = cache.tags[id];
            // Shared translations only receive values common to every row.
            unsigned suffix = previous &&
                ((previous >> TLR_EQUIPMENT_XP_SHIFT) & TLR_EQUIPMENT_XP_CONFLICT) != xp
                ? TLR_EQUIPMENT_XP_CONFLICT : xp;
            unsigned shared_rank = !previous || (previous >> TLR_ACCESSORY_RANK_SHIFT) == rank
                ? rank : 0;
            cache.tags[id] = ((previous | tag) & TLR_EQUIPMENT_TYPE_MASK) |
                             (suffix << TLR_EQUIPMENT_XP_SHIFT) |
                             (shared_rank << TLR_ACCESSORY_RANK_SHIFT);
        }
    }

    cache.manager = manager;
    cache.texts = texts;
    cache.equipment = equipment.data;
    cache.names = names.data;
    cache.text_count = text_count;
    return cache.tags;
}

static void tlr_weapon_name_observe(uint64_t *registers, int param) {
    (void)param;
    registers[11] = 0;
    const uint8_t *link = (const uint8_t *)registers[22];
    const uint8_t *result = (const uint8_t *)registers[19];
    uint32_t id = (uint32_t)registers[20];
    if (!link || !result) return;
    uint32_t text_count = (uint32_t)tlr_i32(link + 0x40);
    if (id >= text_count || text_count > TLR_WEAPON_TEXT_ID_LIMIT) return;
    const uint16_t *tags = tlr_weapon_name_tags(link, (int)text_count);
    if (!tags) return;

    uint16_t marker = tlr_weapon_marker(tags[id]);
    unsigned xp = (tags[id] >> TLR_EQUIPMENT_XP_SHIFT) & TLR_EQUIPMENT_XP_CONFLICT;
    unsigned rank = tags[id] >> TLR_ACCESSORY_RANK_SHIFT;
    const uint16_t *bonus = xp < sizeof(tlr_equipment_xp_suffixes) / sizeof(tlr_equipment_xp_suffixes[0])
        ? tlr_equipment_xp_suffixes[xp] : NULL;
    if (!marker && !rank && !bonus) return;

    static _Thread_local uint16_t buffer[TLR_NATIVE_TEXT_CAPACITY];
    uint16_t suffix[TLR_NATIVE_TEXT_CAPACITY];
    size_t length = 0;
    if (marker) {
        suffix[length++] = ' ';
        suffix[length++] = marker;
    }
    if (rank) {
        static const uint16_t prefix[] = {0xe01b, 0x99c7, 0xffff, ' ', 0x00b7, ' '};
        memcpy(suffix + length, prefix, sizeof(prefix));
        length += sizeof(prefix) / sizeof(prefix[0]);
        if (rank >= 100) suffix[length++] = '0' + rank / 100;
        if (rank >= 10) suffix[length++] = '0' + rank / 10 % 10;
        suffix[length++] = '0' + rank % 10;
        suffix[length++] = 0xe01c;
    }
    while (bonus && *bonus && length < TLR_NATIVE_TEXT_CAPACITY) suffix[length++] = *bonus++;
    const uint8_t *text = tlr_pointer(result);
    uint32_t bytes = (uint32_t)tlr_i32(result + 8);
    uint32_t capacity = (uint32_t)tlr_i32(result + 12);
    if (!bytes || bytes > capacity || capacity > INT32_MAX) return;
    size_t replacement = tlr_native_text_append(text, bytes, suffix, length, buffer);
    if (replacement <= 2 * length + 4) return;

    // The guest stub copies these bytes into its own name array synchronously.
    registers[1] = (uintptr_t)buffer;
    registers[2] = replacement;
    registers[11] = TLR_WEAPON_NAME_READY;
}
