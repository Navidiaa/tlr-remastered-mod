// Switch 1.0.1 field encounter preview. The battle initializer rolls levels
// (0x26df3b0) and compounds the HP curve (0x277db90) for each member.
static int tlr_field_enemy_level(const uint8_t row[48], int stage, int rank) {
    int low = row[stage + 2], high = row[stage + 3];
    if (high < low) high = low;
    int level = (low + high) / 2;
    int cap = row[0x2b];
    if (cap && rank <= cap) {
        int min_add = (int8_t)row[0x2c], max_add = (int8_t)row[0x2d];
        int add = max_add > min_add ? (min_add + max_add - 1) / 2 : min_add;
        cap = cap < rank + add ? cap : rank + add;
    }
    return MIN(255, MAX(MAX(1, cap), level));
}

static int tlr_field_enemy_group_hp(uintptr_t base, int encounter, int percent, int *first_level) {
    uintptr_t manager = (uintptr_t)tlr_skill_manager((const uint8_t *)base);
    TlrTable encounters, monsters, growth, party;
    uint8_t rows[5][48], system[668];
    if (!manager || !tlr_rare_table(manager, 0x7b, sizeof(rows[0]), &encounters) ||
        !tlr_rare_table(manager, 0x103, 208, &monsters) ||
        !tlr_rare_table(manager, 0x10c, 800, &growth) ||
        !tlr_rare_table(manager, 0xea, sizeof(system), &party) ||
        !tlr_rare_row(party, 0, system) || encounter < 0 || encounter > encounters.count - 5 ||
        !tlr_rare_read((uintptr_t)encounters.data + (size_t)encounter * sizeof(rows[0]), rows, sizeof(rows)))
        return 0;
    int count = rows[0][2], rank = tlr_s16(system + 6);
    if ((count != 5 && count != 10 && count != 15) || rank < 0 || rank > 300) return 0;
    // Each five rows describe the slots of one union, including empty slots.
    int total = 0;
    for (int slot = 0; slot < 5; ++slot) {
        const uint8_t *row = rows[slot];
        int stage = 0x1a;
        if (row[0x25] && rank >= row[0x25]) {
            if (tlr_s16(row + 0x26) >= 0) stage = 0x26;
            else if (tlr_s16(row + 0x20) >= 0) stage = 0x20;
        } else if (row[0x1f] && rank >= row[0x1f] && tlr_s16(row + 0x20) >= 0) {
            stage = 0x20;
        }
        int config = tlr_s16(row + stage);
        if (config == -1) continue;
        uint8_t monster[208];
        if (!tlr_rare_row(monsters, config, monster)) return 0;
        int level = tlr_field_enemy_level(row, stage, rank);
        if (!*first_level) *first_level = level;
        int base_hp = tlr_i32(monster + 0xc);
        if (base_hp <= 0) return 0;
        int64_t hp = (int64_t)base_hp * 100;
        for (int band = 0, remaining = level; remaining > 0; ++band, remaining -= 100) {
            uint8_t curve[800];
            if (!tlr_rare_row(growth, tlr_s16(monster + 0x1e + 2 * band), curve)) return 0;
            for (int i = 0; i < MIN(100, remaining); ++i) {
                uint16_t gain;
                memcpy(&gain, curve + 8 * i + 4, sizeof(gain));
                hp += hp * gain / 1000;
                // The battle HUD caps HP. Positive growth can only increase it.
                if (hp >= INT64_C(100000000000)) {
                    hp = INT64_C(100000000000);
                    break;
                }
            }
        }
        int64_t raw_hp = hp / 100 * MIN(100, row[stage + 4]) / 100;
        int start_hp = raw_hp > 0 ? MAX(1, tlr_scale_round(raw_hp, percent, 9999999)) : 0;
        total = MIN(9999999, total + start_hp);
    }
    return total;
}

static void tlr_field_enemy_hp_caption(uint64_t *registers, int after_status) {
    static uintptr_t base;
    if (!base) {
        for (int i = 0; i < g_nmod; ++i) {
            if (strcmp(g_mod[i].name, "main")) continue;
            base = (uintptr_t)g_mod[i].base;
            break;
        }
    }
    if (!base) return;
    // The controller builds the name first and appends the optional native
    // action prompt. In the append path x19 already holds the info manager.
    uintptr_t enemy = after_status ? tlr_rare_ptr(tlr_field_controller(base) + 0xa80) : registers[19];
    if (tlr_rare_ptr(enemy) != base + 0x680d850) return;
    uint32_t flags = 0;
    int encounter = -1;
    if (!tlr_rare_read(enemy + 0x7a0, &flags, sizeof(flags)) || !(flags & 0x10000000) ||
        (flags & 0x00400000) || !tlr_rare_read(enemy + 0x850, &encounter, sizeof(encounter))) return;

    typedef struct { const uint16_t *data; int32_t bytes, capacity; } TlrFieldCaption;
    static _Thread_local uint16_t text[256];
    static _Thread_local TlrFieldCaption replacement;
    TlrFieldCaption original;
    if (!tlr_rare_read(registers[1], &original, sizeof(original)) ||
        original.bytes < 4 || original.bytes % 2 || original.bytes > (int)sizeof(text) ||
        original.bytes > original.capacity ||
        !tlr_rare_read((uintptr_t)original.data, text, original.bytes)) return;
    int count = original.bytes / 2;
    if (text[count - 1] != 0xe00b) return;
    // The pre-battle roll is still pending. Use the same estimated level that
    // was used for the first occupied slot in the displayed union's HP.
    int level = 0;
    int hp = tlr_field_enemy_group_hp(base, encounter, tlr_scale_hp_percent, &level);
    if (hp <= 0) return;
    char suffix[32];
    int length = snprintf(suffix, sizeof(suffix), "    HP ~%d  BR ~%d", hp, level);
    if (length <= 0 || length >= (int)sizeof(suffix) || count + length > (int)(sizeof(text) / sizeof(text[0]))) return;
    int end = count - 1;
    // Keep any native closing controls at the end of the completed string.
    while (end > 0 && (text[end - 1] == 0xe001 || text[end - 1] == 0xe00b)) --end;
    memmove(text + end + length, text + end, (size_t)(count - end) * sizeof(text[0]));
    for (int i = 0; i < length; ++i) text[end + i] = (uint8_t)suffix[i];
    // The native setter copies this temporary text record synchronously.
    int bytes = original.bytes + 2 * length;
    replacement = (TlrFieldCaption){text, bytes, bytes};
    registers[1] = (uintptr_t)&replacement;
}
