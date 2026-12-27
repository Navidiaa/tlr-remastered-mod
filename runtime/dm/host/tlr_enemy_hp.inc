// The guest painter runs immediately after the native battle HP bars.
#include "tlr_enemy_hp_game.h"
static TlrEnemyHpFrame tlr_enemy_hp_frame;
static void tlr_enemy_hp(uint64_t *registers, int param) {
    if (!tlr_enemy_hp_frame.main_base) {
        for (int i = 0; i < g_nmod; i++)
            if (!strcmp(g_mod[i].name, "main")) {
                tlr_enemy_hp_frame.main_base = (uintptr_t)g_mod[i].base;
                break;
            }
    }
    registers[11] = (uintptr_t)&tlr_enemy_hp_frame;
    // Log one snapshot per union and draw site to verify the native model.
    static int ids[2][16], seen[2][16], next[2];
    const uint8_t *window = (const uint8_t *)(uintptr_t)registers[param ? 20 : 19];
    const uint8_t *record = param ? tlr_pointer(window + 0x240) :
        tlr_pointer(window + 0x2a8) + registers[20] * 0x2b8;
    if (!record) return;
    int id = tlr_i32(record), site = !!param;
    if (id >= 8 && id < 16) tlr_battle_loot_hud_ready();
    for (int i = 0; i < 16; i++) if (seen[site][i] && ids[site][i] == id) return;
    int slot = next[site]++ % 16; ids[site][slot] = id; seen[site][slot] = 1;
    LOG("TLR Enemy HP: %s union=%d type=%d display=%d current=%d max=%.1f model=%p",
        param ? "detail" : "card", id, tlr_i32(record + 8), tlr_i32(record + 0x38),
        tlr_i32(record + 0x3c), (double)tlr_chest_float(record + 0x48), record);
}
