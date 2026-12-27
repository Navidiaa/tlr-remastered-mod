// Native battle events for main BuildID 3a8d0f8ee79cf08a48e975dbcb8de5ff.
// OBS 44 runs before, then replays, the guarded displaced instruction.
// No HP polling and no inference from the shared E5 monster count table.
static void tlr_bestiary_battle_observe(uint64_t *r, int param) {
    switch (param) {
        case 0: // 26AFEAC: once in native battle initialization.
            tlr_bestiary_kills_begin();
            tlr_battle_loot_begin();
            LOG("TLR Bestiary battle: begin");
            break;
        case 1: { // 273F078: native death registration, x8=EE row, w19=config.
            const uint8_t *manager = tlr_scale_manager();
            if (!manager) break;
            TlrTable units = tlr_table(manager, 0xee);
            uintptr_t base = (uintptr_t)units.data, address = (uintptr_t)r[8];
            if (!base || units.stride != 724 || units.count <= 40 || address < base) break;
            uintptr_t delta = address - base;
            if (delta % (uintptr_t)units.stride) break;
            uintptr_t index = delta / (uintptr_t)units.stride;
            // 26DA2A0 defines enemy as unit ID >39. The sole direct caller of
            // 273F040 additionally uses that predicate before this death path.
            if (index < 40 || index >= (uintptr_t)units.count) break;
            const uint8_t *unit = tlr_scale_row(units, (int)index, 16);
            int config = (int32_t)r[19];
            if (!unit || tlr_s16(unit + 12) != config) break;
            TlrTable configs = tlr_table(manager, 0x103);
            const uint8_t *monster = tlr_scale_row(configs, config, 6);
            if (!monster || monster[4] != 1) break;
            tlr_bestiary_kills_defeat(config, YES);
            LOG("TLR Bestiary battle: native defeat unit=%d config=%d", (int)index, config);
            break;
        }
        case 2: // 26B139C: victorious reward transfer done, result UI not opened.
            tlr_bestiary_kills_finish(YES);
            tlr_battle_loot_end();
            LOG("TLR Bestiary battle: victory settlement");
            break;
        case 5: { // 26B1344: win-only branch that bypasses reward/result UI.
            const uint8_t *manager = tlr_scale_manager();
            if (!manager) break;
            TlrTable conditions = tlr_table(manager, 0x77);
            uintptr_t base = (uintptr_t)conditions.data, address = (uintptr_t)r[8];
            if (!base || conditions.stride != 24 || conditions.count <= 0 || address < base) break;
            uintptr_t delta = address - base;
            if (delta % 24 || delta / 24 >= (uintptr_t)conditions.count) break;
            const uint8_t *condition = tlr_scale_row(conditions, (int)(delta / 24), 24);
            // ctrl_win==0 continues to the regular reward observation. The
            // ctrl_lose path jumps directly to26B134C and never visits this site.
            if (!condition || !condition[0x16]) break;
            tlr_bestiary_kills_finish(YES);
            tlr_battle_loot_end();
            LOG("TLR Bestiary battle: victory scripted settlement");
            break;
        }
        case 3: { // 26B050C (script transition) or 26B0F18 (loss).
            const uint8_t *manager = tlr_scale_manager();
            const uint8_t *battle = manager ? tlr_scale_row(tlr_table(manager, 0xb6), 0, 8) : NULL;
            // 26B050C clears main_step after a cinematic, including openings.
            // The battle step at B6+4 reaches the outcome states at 29.
            if (battle && r[20] == (uintptr_t)battle && (uint32_t)tlr_i32(battle + 4) < 29)
                break;
            tlr_bestiary_kills_cancel();
            tlr_battle_loot_end();
            LOG("TLR Bestiary battle: cancel pending");
            break;
        }
        case 4: // 26EE2B4: native new-game reset, after clearing E5 counters.
            tlr_bestiary_kills_new_game();
            tlr_battle_loot_end();
            tlr_quest_import(nil);
            LOG("TLR Bestiary battle: new game reset");
            break;
    }
}

static void tlr_bestiary_battle_init(void) {
    if (strcmp(dm_main_build(), "3a8d0f8ee79cf08a48e975dbcb8de5ff") || !gate_obs_present(44)) return;
    gate_obs_set(44, tlr_bestiary_battle_observe);
    LOG("TLR Bestiary battle: native observers registered");
}
