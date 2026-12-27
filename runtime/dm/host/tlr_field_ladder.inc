// Paired Aoy action triggers in the authored GIM_HASI ladder sequences.
// Single-ended ladders have their own script state and are not paired here.
static const struct {
    const char *scene;
    int pairs[7][2];
} tlr_field_ladders[] = {
    {"GST_0301", {{10, 11}}},
    {"GST_0302", {{10, 11}}},
    {"GST_0303", {{10, 11}}},
    {"NWD_0102", {{10, 11}, {20, 21}, {22, 23}, {24, 25}, {26, 27}, {28, 29}, {30, 31}}},
    {"NWD_0103", {{10, 11}, {20, 21}, {22, 23}, {24, 25}, {26, 27}, {28, 29}, {30, 31}}},
    {"NWD_0104", {{10, 11}, {20, 21}}},
    {"UMD_0102", {{10, 11}, {15, 16}}},
    {"UMD_0103", {{10, 11}, {15, 16}}},
};

typedef struct {
    int state;
    bool near;
} TlrLadderEnd;

static bool tlr_field_ladder_near(uintptr_t actor, const float landing[3]) {
    // The action-zone volume is assigned by AoySeqAct_ChangeActionZone.
    uintptr_t volume = tlr_rare_ptr(actor + 0x868);
    uintptr_t brush = volume ? tlr_rare_ptr(volume + 0x158) : 0;
    float bounds[6];
    int32_t reach;
    if (!brush || !tlr_rare_read(brush + 0x140, bounds, sizeof bounds) ||
        !tlr_rare_read(actor + 0x850, &reach, sizeof reach) || reach < 1 || reach > 500)
        return false;
    // Include arrivals on the same level that can walk up to the zone.
    return fabsf(landing[0] - bounds[0]) <= bounds[3] + reach &&
           fabsf(landing[1] - bounds[1]) <= bounds[4] + reach &&
           fabsf(landing[2] - bounds[2]) <= bounds[5];
}

static void tlr_field_ladder_arrived(uintptr_t base, uintptr_t owner, uintptr_t pawn, NSString *scene) {
    const __typeof__(*tlr_field_ladders) *ladders = NULL;
    NSString *map = scene.uppercaseString;
    const char *label = map.UTF8String;
    if (!label) return;
    for (size_t i = 0; i < sizeof tlr_field_ladders / sizeof *tlr_field_ladders; ++i) {
        if (!strcmp(label, tlr_field_ladders[i].scene)) {
            ladders = &tlr_field_ladders[i];
            break;
        }
    }
    if (!ladders) return;

    uintptr_t root = tlr_rare_ptr(pawn + 0x158), level = tlr_rare_ptr(pawn + 0x20);
    float landing[3];
    struct { uintptr_t data; int32_t count, capacity; } actors;
    if (!root || !level || !tlr_rare_read(root + 0x190, landing, sizeof landing) ||
        !tlr_rare_read(level + 0xa0, &actors, sizeof actors) ||
        !actors.data || actors.count < 1 || actors.count > 20000 || actors.count > actors.capacity)
        return;

    NSMutableData *actor_list = [NSMutableData dataWithLength:actors.count * sizeof(uintptr_t)];
    if (!tlr_rare_read(actors.data, actor_list.mutableBytes, actor_list.length)) return;
    const uintptr_t *pointers = actor_list.bytes;
    NSString *resource = [map stringByAppendingString:@"_MP2"];
    TlrLadderEnd ends[32] = {0};
    for (int i = 0; i < actors.count; ++i) {
        uintptr_t actor = pointers[i];
        if (!actor || tlr_rare_ptr(actor) != base + 0x680cd58) continue;
        uint8_t fields[0x24];
        if (!tlr_rare_read(actor + 0x798, fields, sizeof fields) || tlr_i32(fields) != 4) continue;
        int dummy = tlr_i32(fields + 4), state = tlr_i32(fields + 0x20);
        if (dummy < 0 || dummy >= 32 || state < 0 || state >= 0x926c / 4 ||
            ![tlr_rare_fstring(actor + 0x7a8).lastPathComponent.uppercaseString isEqualToString:resource]) continue;
        ends[dummy] = (TlrLadderEnd){state + 1, tlr_field_ladder_near(actor, landing)};
    }

    for (size_t i = 0; i < sizeof ladders->pairs / sizeof *ladders->pairs && ladders->pairs[i][0]; ++i) {
        TlrLadderEnd a = ends[ladders->pairs[i][0]], b = ends[ladders->pairs[i][1]];
        if (!a.state || !b.state || abs(a.state - b.state) != 1 || a.near == b.near) continue;
        int first = MIN(a.state, b.state);
        uintptr_t address = owner + 0x5b80 + (first - 1) * sizeof(uint32_t);
        uint32_t flags[2];
        if (!tlr_rare_read(address, flags, sizeof flags)) continue;
        unsigned arrival = (a.near ? a.state : b.state) != first;
        unsigned opposite = 1 - arrival;
        // Match the state pair produced by the native ladder's ToggleActor
        // actions, preserving the unrelated bits in both object records.
        if ((flags[arrival] & 0x1d) != 0x01 || (flags[opposite] & 0x1d) != 0x0d) continue;
        flags[arrival] |= 0x0c;
        flags[opposite] &= ~UINT32_C(0x0c);
        if (vm_write(mach_task_self(), address, (vm_offset_t)flags, sizeof flags) == KERN_SUCCESS)
            LOG("TLR field position: restored ladder interaction scene=%s dummy=%d", label,
                ladders->pairs[i][a.near ? 0 : 1]);
    }
}
