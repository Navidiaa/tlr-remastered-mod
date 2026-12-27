// Switch 1.0.1 AwakeningTalk. The guest wrapper restores operand B after return.
static int tlr_awakening_match(uintptr_t base, uintptr_t object) {
    uint8_t condition[0xe8], links[0xa0], property[0x48];
    uint8_t variable[0xa0], literal[0x98];
    uintptr_t node_a, node_b;
    if (!tlr_rare_read(object, condition, sizeof(condition)) ||
        (uintptr_t)tlr_pointer(condition) != base + 0x68919d8 ||
        tlr_i32(condition + 0xb8) != 2 || tlr_i32(condition + 0xbc) < 2 ||
        !tlr_rare_read((uintptr_t)tlr_pointer(condition + 0xb0), links, sizeof(links))) return -1;
    for (unsigned i = 0; i < 2; i++) {
        const uint8_t *link = links + i * 0x50;
        if (tlr_i32(link + 0x10) != 1 || tlr_i32(link + 0x14) < 1 ||
            !tlr_rare_read((uintptr_t)tlr_pointer(link + 0x48), property, sizeof(property)) ||
            tlr_i32(property + 0x44) != (i ? 0xe0 : 0xdc)) return -1;
        uintptr_t *node = i ? &node_b : &node_a;
        if (!tlr_rare_read((uintptr_t)tlr_pointer(link + 8), node, sizeof(*node)) || !*node) return -1;
    }
    if (!tlr_rare_read(node_a, variable, sizeof(variable)) ||
        !tlr_rare_read(node_b, literal, sizeof(literal)) ||
        (uintptr_t)tlr_pointer(literal) != base + 0x6894c30) return -1;
    uintptr_t kind = (uintptr_t)tlr_pointer(variable);
    int type, index;
    if (kind == base + 0x67f1a50 || kind == base + 0x67f2750) {
        // MainEvent_Int01 and Quest_Int01 override base getters with byte
        // enums. Real awakening waits (including Sibal) use Quest_Int01.
        type = variable[0x9c]; index = variable[0x9d];
    } else if (kind == base + 0x67ece98) {
        type = tlr_i32(variable + 0x94); index = tlr_i32(variable + 0x98);
    } else return -1;
    if (type != 3) return -1;
    int wait = tlr_i32(literal + 0x90);
    if (index < 201 || index > 227 || (wait != 2 && wait != 3 && wait != 5) ||
        tlr_i32(condition + 0xe0) != wait) return -1;
    return index;
}

static void tlr_awakening_talk(uint64_t *registers, int param) {
    (void)param;
    uintptr_t base = 0, object = registers[0];
    for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main")) { base = (uintptr_t)g_mod[i].base; break; }
    if (!base) return;
    static atomic_flag seen_evaluator = ATOMIC_FLAG_INIT;
    if (!atomic_flag_test_and_set(&seen_evaluator))
        LOG("TLR AwakeningTalk: native integer condition evaluator active");
    int index = tlr_awakening_match(base, object);
    if (index < 0) return;
    const int32_t one = 1;
    memcpy((void *)(object + 0xe0), &one, sizeof(one));
    registers[9] = 1; // w9 contains operand B at the observed CMP.
    static _Atomic uint32_t reported;
    uint32_t bit = 1u << (index - 201);
    if (!(atomic_fetch_or(&reported, bit) & bit))
        LOG("TLR AwakeningTalk: character wait %d, threshold %u -> 1 (temporary)",
            index, (unsigned)registers[20]);
}
