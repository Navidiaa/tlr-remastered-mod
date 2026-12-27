// Native field exits in the retail map assets use wm_loca_label_<area>.
// Keep only areas with an unambiguous matching world-map destination.
static const char *const tlr_field_exit_areas[] = {
    "BND", "BTE", "CKD", "CRK", "DKF", "DLD", "DLP", "ETB", "ETV",
    "FRN", "GAS", "GSD", "GSS", "GST", "GTN", "NUD", "RBC", "SBC",
    "SBF", "SBM", "SBN", "SBR", "SBV", "STB", "STR", "VKL", "YFD",
};

// Use the native exit for each connected group of submaps. Blackdale's two
// entrances are different world-map destinations even though they share BDL.
static const struct {
    const char *label;
    const char *scenes[4];
} tlr_field_exit_routes[] = {
    {"wm_loca_label_BDL",     {"BDL_0101", "BDL_0201", "BDL_0301", "BDL_0401"}},
    {"wm_loca_label_BD2",     {"BDL_0501", "BDL_0601"}},
    {"wm_loca_label_SBN",     {"ESG_0101", "ESA_0101", "ESB_0101"}},
    {"cm_zone_label_VAL__BHK", {"BHK_0101", "BHK_0102", "BHK_0103", "BHK_0104"}},
    {"cm_zone_label_NGP__NWD", {"NWD_0101", "NWD_0102", "NWD_0103", "NWD_0104"}},
    {"cm_zone_label_NGP__NWD", {"DRC_0101"}},
    {"cm_zone_label_ERC__UMD", {"UMD_0101", "UMD_0102", "UMD_0103", "UMD_0104"}},
};

static struct {
    uintptr_t manager, pawn;
    struct { const uint16_t *text; int32_t count, capacity; } label;
    int32_t position_id;
    uint16_t destination[sizeof "cm_zone_label_VAL__BHK"];
} tlr_field_exit_call;
_Static_assert(offsetof(__typeof__(tlr_field_exit_call), label) == 16, "world exit trampoline layout");
_Static_assert(offsetof(__typeof__(tlr_field_exit_call), position_id) == 32, "map entry position layout");

static uintptr_t tlr_field_map_jump(uintptr_t manager, uintptr_t pawn, const char *label, int32_t position_id) {
    if (!label) return 0;
    size_t count = strlen(label) + 1;
    if (count > sizeof tlr_field_exit_call.destination / sizeof(uint16_t)) return 0;
    for (size_t i = 0; i < count; ++i) tlr_field_exit_call.destination[i] = (uint8_t)label[i];
    tlr_field_exit_call.label.text = tlr_field_exit_call.destination;
    tlr_field_exit_call.label.count = tlr_field_exit_call.label.capacity = (int32_t)count;
    tlr_field_exit_call.manager = manager;
    tlr_field_exit_call.pawn = pawn;
    tlr_field_exit_call.position_id = position_id;
    return (uintptr_t)&tlr_field_exit_call | 2;
}

static const char *tlr_field_exit_destination(const char *scene, char *label, size_t capacity) {
    if (!scene || strlen(scene) != 8 || scene[3] != '_' ||
        strspn(scene + 4, "0123456789") != 4 || strcmp(scene + 4, "0000") == 0)
        return NULL;
    for (size_t i = 0; i < sizeof tlr_field_exit_routes / sizeof *tlr_field_exit_routes; ++i) {
        const __typeof__(*tlr_field_exit_routes) *route = &tlr_field_exit_routes[i];
        for (size_t j = 0; j < sizeof route->scenes / sizeof *route->scenes && route->scenes[j]; ++j)
            if (strcmp(scene, route->scenes[j]) == 0) return route->label;
    }
    for (size_t i = 0; i < sizeof tlr_field_exit_areas / sizeof *tlr_field_exit_areas; ++i) {
        if (strncmp(scene, tlr_field_exit_areas[i], 3) == 0) {
            snprintf(label, capacity, "wm_loca_label_%s", tlr_field_exit_areas[i]);
            return label;
        }
    }
    return NULL;
}

static uintptr_t tlr_field_exit_tick(uintptr_t base, bool field_hud, bool blocked) {
    static bool was_down;
    bool down = (dm_input_held_buttons() & DM_BTN_MINUS) != 0;
    bool pressed = down && !was_down;
    was_down = down;
    if (pressed && getenv("DM_TLR_EXIT_TRACE"))
        LOG("TLR field exit trace: base=%#lx hud=%d blocked=%d", (unsigned long)base, field_hud, blocked);
    if (!pressed || !base || blocked) return 0;

    @autoreleasepool {
        uintptr_t slot = tlr_rare_ptr(base + 0x6b69100);
        uintptr_t manager = slot ? tlr_rare_ptr(slot) : 0;
        if (!manager || manager != tlr_rare_ptr(base + 0x74284a0)) return 0;
        uint32_t transition;
        if (!tlr_rare_read(manager + 0x23c, &transition, sizeof transition) || transition)
            return 0;

        NSString *current = tlr_field_map_scene(manager);
        const char *scene = current.UTF8String;
        // Story and battle variants use separate map labels. A city district
        // keeps its own original Minus behavior.
        char label[sizeof tlr_field_exit_call.destination / sizeof(uint16_t)];
        const char *destination = tlr_field_exit_destination(scene, label, sizeof label);
        if (!destination) return 0;
        // These exploration scenes can hide the native minimap. In that case
        // use the committed scene, field pawn and movement checks to exit.
        if (!field_hud && (!tlr_field_map_without_item(scene) || tlr_field_open_windows(base))) return 0;

        uintptr_t controller = tlr_field_controller(base);
        uintptr_t pawn = controller ? tlr_rare_ptr(controller + 0x618) : 0;
        if (tlr_rare_ptr(pawn) != base + 0x6815ee8 || tlr_field_control_state(controller) != 1)
            return 0;
        LOG("TLR field exit: %s -> %s", scene, destination);
        return tlr_field_map_jump(manager, pawn, destination, -1);
    }
}
