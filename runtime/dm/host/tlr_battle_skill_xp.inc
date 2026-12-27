/* Native battle labels. Callbacks run on the same guest UI thread as the
 * following byte-vector copy; the game copies our scratch text immediately. */
#include "tlr_battle_skill_xp_data.inc"

typedef struct {
    uintptr_t row;
    int actor, art;
} TlrBattleArtBinding;

static uintptr_t tlr_battle_xp_base;
static _Thread_local TlrBattleArtBinding tlr_battle_art_bindings[64];
static _Thread_local unsigned tlr_battle_art_cursor;
static _Thread_local uint16_t tlr_battle_xp_text_buffer[256];

static const uint8_t *tlr_battle_xp_manager(void) {
    if (!tlr_battle_xp_base) {
        for (int i = 0; i < g_nmod; i++)
            if (!strcmp(g_mod[i].name, "main")) {
                tlr_battle_xp_base = (uintptr_t)g_mod[i].base;
                break;
            }
    }
    return tlr_battle_xp_base ? tlr_skill_manager((const uint8_t *)tlr_battle_xp_base) : NULL;
}

static BOOL tlr_battle_art_label_matches(const uint8_t *manager, int art,
                                         const uint8_t *text, int bytes) {
    const uint8_t *def = tlr_row(tlr_table(manager, 0x48), art, 164);
    const uint8_t *word = def ? tlr_row(tlr_table(manager, 0x1d), tlr_s16(def), 20) : NULL;
    const uint8_t *slot = tlr_pointer((const uint8_t *)tlr_battle_xp_base + 0x6b66db0);
    const uint8_t *root = slot ? tlr_pointer(slot) : NULL;
    const uint8_t *link = root ? tlr_pointer(root + 0x28) : NULL;
    if (!word || !link || !text || bytes < 4 || bytes > 512 || (bytes & 1)) return NO;
    TlrRoute names = {.texts = tlr_pointer(link + 0x38), .text_count = tlr_i32(link + 0x40)};
    if (names.text_count < 1 || names.text_count > 200000) return NO;
    struct { const uint8_t *data; int bytes, capacity; } source = {text, bytes, bytes};
    TlrRoute native = {.texts = (const uint8_t *)&source, .text_count = 1};
    NSString *expected = tlr_text(&names, tlr_i32(word));
    return expected.length && [expected isEqualToString:tlr_text(&native, 0)];
}

static void tlr_battle_skill_xp(uint64_t *registers, int param) {
    const uint8_t *manager = tlr_battle_xp_manager();
    if (!manager) return;
    if (param == 0) {
        /* Each of the native command-preview branches resolves the exact art
         * definition before assigning its label to controller.rows[index].
         * Record that identity, rather than guessing from a translated name. */
        const uint8_t *owner = (const uint8_t *)(uintptr_t)registers[23];
        const uint8_t *controller = owner ? tlr_pointer(owner) : NULL;
        unsigned index = (uint32_t)registers[26];
        int count = controller ? tlr_i32(controller + 0x1a0) : 0;
        const uint8_t *rows = controller ? tlr_pointer(controller + 0x198) : NULL;
        TlrTable arts = tlr_table(manager, 0x48);
        uintptr_t def = (uintptr_t)registers[0], first = (uintptr_t)arts.data;
        if (!rows || count < 1 || count > 5 || index >= (unsigned)count ||
            !first || arts.stride != 164 || def < first ||
            (def - first) % 164 || (def - first) / 164 >= (unsigned)arts.count) return;
        const uint8_t *row = rows + 0xe0 * index;
        unsigned i;
        for (i = 0; i < 64; i++) if (tlr_battle_art_bindings[i].row == (uintptr_t)row) break;
        if (i == 64) i = tlr_battle_art_cursor++ % 64;
        tlr_battle_art_bindings[i] = (TlrBattleArtBinding){(uintptr_t)row,
            tlr_i32(row), (int)((def - first) / 164)};
        return;
    }

    int actor = -1, art = -1;
    if (param == 1) {
        const uint8_t *window = (const uint8_t *)(uintptr_t)registers[20];
        const uint8_t *controller = window ? tlr_pointer(window + 0x228) : NULL;
        int count = controller ? tlr_i32(controller + 0x1a0) : 0;
        unsigned index = (uint32_t)registers[22];
        const uint8_t *rows = controller ? tlr_pointer(controller + 0x198) : NULL;
        if (!rows || count < 1 || count > 5 || index >= (unsigned)count) return;
        const uint8_t *row = rows + 0xe0 * index;
        actor = tlr_i32(row);
        for (unsigned i = 0; i < 64; i++) {
            TlrBattleArtBinding binding = tlr_battle_art_bindings[i];
            if (binding.row == (uintptr_t)row && binding.actor == actor) {
                art = binding.art;
                break;
            }
        }
    } else if (param == 2) {
        const uint8_t *window = (const uint8_t *)(uintptr_t)registers[20];
        int count = window ? tlr_i32(window + 0x2d0) : 0;
        unsigned index = (uint32_t)registers[22];
        const uint8_t *rows = window ? tlr_pointer(window + 0x2c8) : NULL;
        if (!rows || count < 1 || count > 32 || index >= (unsigned)count) return;
        const uint8_t *row = rows + 0x3f8 * index;
        actor = tlr_i32(row + 0x26c);
        art = tlr_i32(row + 0x3d4);
    } else return;

    /* EE is a battle-unit index. Its +0xa is the persistent F5 unit index;
     * enemy rows have no F5 character and receive no suffix. */
    const uint8_t *battle_unit = tlr_row(tlr_table(manager, 0xee), actor, 724);
    int unit = battle_unit ? tlr_s16(battle_unit + 0xa) : -1;
    if (unit < 0 || art < 0) return;
    @autoreleasepool {
        const uint8_t *text = (const uint8_t *)(uintptr_t)registers[1];
        int bytes = (int32_t)registers[2];
        /* Also guards reused command rows and stale bindings after a scene or
         * candidate change. Never display XP for a differently named action. */
        if (!tlr_battle_art_label_matches(manager, art, text, bytes)) return;
        char suffix[128];
        TlrBattleSkillXp xp = {0};
        const uint8_t *def = tlr_row(tlr_table(manager, 0x48), art, 164);
        bool basic_attack = tlr_battle_is_basic_attack(def);
        if (basic_attack) {
            if (!tlr_battle_wield_xp_text(manager, battle_unit, unit, suffix, sizeof(suffix))) return;
        } else {
            xp = tlr_battle_skill_xp_read(manager, unit, art);
            if (!tlr_battle_xp_text(suffix, sizeof(suffix), xp)) return;
        }
        size_t size = tlr_battle_xp_append_utf16(text, (unsigned)bytes, suffix,
                                               tlr_battle_xp_text_buffer);
        if (!size && xp.variants.valid) {
            xp.variants.valid = false;
            if (tlr_battle_xp_text(suffix, sizeof(suffix), xp))
                size = tlr_battle_xp_append_utf16(text, (unsigned)bytes, suffix,
                                                 tlr_battle_xp_text_buffer);
        }
        if (!size) return;
        registers[1] = (uintptr_t)tlr_battle_xp_text_buffer;
        registers[2] = size;
        static unsigned logged;
        unsigned bit = 1u << (param + (basic_attack ? 2 : 0));
        if (!(logged & bit)) {
            logged |= bit;
            LOG("TLR battle skill XP: stage=%s actor=%d unit=%d art=%d suffix=%s",
                param == 1 ? "command" : "execution", actor, unit, art, suffix);
        }
    }
}
