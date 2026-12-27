typedef enum {
    TLR_QUICK_LOAD_IDLE, TLR_QUICK_LOAD_RETURN, TLR_QUICK_LOAD_TITLE,
    TLR_QUICK_LOAD_LIST, TLR_QUICK_LOAD_NATIVE, TLR_QUICK_LOAD_ACK,
    TLR_QUICK_LOAD_FIELD, TLR_QUICK_LOAD_TRAVEL, TLR_QUICK_LOAD_UNLOAD, TLR_QUICK_LOAD_DISPATCHED,
} TlrQuickLoadStage;

static TlrQuickLoadStage tlr_quick_load_stage;
static int tlr_quick_load_slot;
static uint64_t tlr_quick_load_deadline;
static uintptr_t tlr_quick_load_menu;
static bool tlr_quick_load_in_field;

static struct {
    uintptr_t map_manager, load_state;
    struct { const uint16_t *text; int32_t count, capacity; } scene;
    uint8_t status, from_navigation, transit;
    uint32_t travel_accepted;
    uint16_t destination[128];
} tlr_quick_load_call;
_Static_assert(offsetof(__typeof__(tlr_quick_load_call), scene) == 16, "load destination layout");
_Static_assert(offsetof(__typeof__(tlr_quick_load_call), status) == 32, "native load status layout");
_Static_assert(offsetof(__typeof__(tlr_quick_load_call), from_navigation) == 33, "native navigation cleanup layout");
_Static_assert(offsetof(__typeof__(tlr_quick_load_call), transit) == 34, "native field unload layout");
_Static_assert(offsetof(__typeof__(tlr_quick_load_call), travel_accepted) == 36, "native travel result layout");

static int tlr_quick_load_latest_slot(void) {
    const char *save = getenv("DM_SAVE");
    if (!save || !*save) return -1;
    NSFileManager *files = NSFileManager.defaultManager;
    NSString *directory = @(save);
    NSDate *latest = nil;
    int best = -1;
    for (NSString *name in [files contentsOfDirectoryAtPath:directory error:nil]) {
        NSNumber *slot = tlr_tracking_save_slot(name);
        if (!slot) continue;
        NSDictionary *attributes = [files attributesOfItemAtPath:[directory stringByAppendingPathComponent:name] error:nil];
        NSDate *date = attributes.fileModificationDate;
        if (![attributes.fileType isEqual:NSFileTypeRegular] || !date || !attributes.fileSize) continue;
        NSComparisonResult order = latest ? [date compare:latest] : NSOrderedDescending;
        if (order == NSOrderedDescending || (order == NSOrderedSame && slot.intValue > best)) {
            best = slot.intValue;
            latest = date;
        }
    }
    return best;
}

static void tlr_quick_load_finish(uintptr_t base, bool success) {
    if (tlr_quick_load_stage == TLR_QUICK_LOAD_IDLE) return;
    if (tlr_quick_load_stage == TLR_QUICK_LOAD_RETURN) atomic_store(&tlr_title_return_pending, false);
    else if (tlr_quick_load_stage != TLR_QUICK_LOAD_FIELD) dm_input_hold(0);
    tlr_quick_load_stage = TLR_QUICK_LOAD_IDLE;
    if (!success) tlr_position_message(base, @"\u672a\u80fd\u8bfb\u53d6\u6700\u65b0\u5b58\u6863", TLR_GOLD, "quick load did not complete");
}

static void tlr_quick_load_complete(int slot, bool success) {
    if (tlr_quick_load_stage != TLR_QUICK_LOAD_NATIVE || slot != tlr_quick_load_slot) return;
    if (success) tlr_quick_load_stage = TLR_QUICK_LOAD_ACK;
    else tlr_quick_load_finish(tlr_rare_frame.main_base, false);
}

static void tlr_quick_load_begin(uintptr_t base, bool on_title) {
    if (tlr_quick_load_stage != TLR_QUICK_LOAD_IDLE) return;
    @autoreleasepool {
        int slot = tlr_quick_load_latest_slot();
        if (slot < 0) {
            tlr_position_message(base, @"\u6ca1\u6709\u53ef\u8bfb\u53d6\u7684\u5b58\u6863", TLR_GOLD, "no save for quick load");
            return;
        }
        tlr_quick_load_slot = slot;
        tlr_quick_load_stage = on_title ? TLR_QUICK_LOAD_TITLE :
            gate_obs_present(OBS_TLR_FIELD_QUICK_LOAD) ? TLR_QUICK_LOAD_FIELD : TLR_QUICK_LOAD_RETURN;
        tlr_quick_load_in_field = tlr_quick_load_stage == TLR_QUICK_LOAD_FIELD;
        tlr_quick_load_deadline = now_ns() + UINT64_C(30000000000);
        atomic_store(&tlr_title_return_pending, tlr_quick_load_stage == TLR_QUICK_LOAD_RETURN);
        if (on_title) dm_input_hold(1);
        LOG("TLR quick load: selected newest saved slot %d", slot);
    }
}

static void tlr_quick_load_observe(uint64_t *registers, int param) {
    uintptr_t owner = registers[19];
    if (param == 2) {
        registers[9] = tlr_quick_load_stage == TLR_QUICK_LOAD_ACK &&
            owner == tlr_quick_load_menu && (uint32_t)registers[0] == 2;
        if (registers[9]) {
            if (!tlr_quick_load_in_field) tlr_quick_load_finish(tlr_rare_frame.main_base, true);
            LOG("TLR quick load: acknowledged successful native load");
        }
        return;
    }
    if (tlr_quick_load_stage != TLR_QUICK_LOAD_TITLE &&
        (param == 0 || tlr_quick_load_stage != TLR_QUICK_LOAD_LIST)) return;
    uint8_t state[3];
    if (!tlr_rare_read(owner + 0x2a8, state, sizeof state)) return;
    if (param == 0) {
        uint8_t can_load;
        if (state[0] != 4 || state[1] != 4 ||
            !tlr_rare_read(owner + 0x2c9, &can_load, 1) || !can_load) return;
        // Native title command 1 enters state 11 (Load Game).
        uint8_t next = 11;
        memcpy((void *)(owner + 0x2a9), &next, 1);
        tlr_quick_load_stage = TLR_QUICK_LOAD_LIST;
        return;
    }
    if (state[0] != 2 || state[1] != 2 || state[2] != 0) return;
    struct { uintptr_t data; int32_t count, capacity; } slots;
    if (!tlr_rare_read(owner + 0x308, &slots, sizeof slots) ||
        slots.count <= tlr_quick_load_slot || slots.count > slots.capacity || slots.count > 100) return;
    uint8_t entry[8];
    if (!tlr_rare_read(slots.data + 0x48 * tlr_quick_load_slot, entry, sizeof entry) ||
        !entry[0] || tlr_i32(entry + 4) < 0) {
        tlr_quick_load_finish(tlr_rare_frame.main_base, false);
        return;
    }
    // Native state 5 initializes the progress window and starts the normal
    // async load with the selected page and row, including native validation.
    int32_t selection[2] = {tlr_quick_load_slot % 5, tlr_quick_load_slot / 5};
    memcpy((void *)(owner + 0x2d0), selection, sizeof selection);
    uint8_t next = 5;
    memcpy((void *)(owner + 0x2a9), &next, 1);
    tlr_quick_load_stage = TLR_QUICK_LOAD_NATIVE;
    tlr_quick_load_menu = owner;
    tlr_quick_load_deadline = now_ns() + UINT64_C(45000000000);
    LOG("TLR quick load: native load state requested for slot %d", tlr_quick_load_slot);
}

static void tlr_quick_load_field_observe(uint64_t *registers, int param) {
    (void)param;
    if (tlr_quick_load_in_field && tlr_quick_load_stage == TLR_QUICK_LOAD_ACK &&
        registers[19] == tlr_quick_load_menu)
        tlr_quick_load_stage = TLR_QUICK_LOAD_TRAVEL;
}

static bool tlr_quick_load_is_navigation(NSString *scene) {
    return [scene isEqualToString:@"WLD_WRLD"] || (scene.length == 8 && [scene hasSuffix:@"_CITY"]);
}

static bool tlr_quick_load_map_ready(uintptr_t base, bool field_hud) {
    uintptr_t manager = tlr_rare_ptr(base + 0x74284a0);
    uint32_t transition;
    if (!manager || !tlr_rare_read(manager + 0x23c, &transition, sizeof transition) || transition)
        return false;
    @autoreleasepool {
        NSString *scene = tlr_field_map_scene(manager);
        if (!scene.length) return false;
        // Navigation maps lock the field pawn while their own UI is active.
        if (tlr_quick_load_is_navigation(scene)) return tlr_title_return_ready(base);
        uintptr_t controller = tlr_field_controller(base);
        return tlr_field_control_state(controller) == 1 &&
            (field_hud || tlr_field_hud_without_minimap(base, controller, scene));
    }
}

static uintptr_t tlr_quick_load_open_list(void) {
    tlr_quick_load_stage = TLR_QUICK_LOAD_LIST;
    tlr_quick_load_deadline = now_ns() + UINT64_C(30000000000);
    dm_input_hold(1);
    LOG("TLR quick load: opening native load window in field");
    return 4;
}

static uintptr_t tlr_quick_load_travel(uintptr_t base) {
    uintptr_t state = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b66db0));
    uintptr_t menu = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b69780));
    uintptr_t manager = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b69100));
    uint8_t flags;
    uint16_t *destination = tlr_quick_load_call.destination;
    // The title loader uses this saved scene label when dispatching native
    // map travel in load mode (main+0x2cb8314).
    if (!state || !manager || !menu ||
        !tlr_rare_read(menu + 0x370, &flags, 1) ||
        !tlr_rare_read(manager + 0x18e3c, destination, sizeof tlr_quick_load_call.destination))
        return 0;
    NSUInteger count = 0;
    while (count < sizeof tlr_quick_load_call.destination / sizeof(*destination) && destination[count]) count++;
    if (!count || count == sizeof tlr_quick_load_call.destination / sizeof(*destination)) return 0;
    tlr_quick_load_call.map_manager = manager;
    tlr_quick_load_call.load_state = state;
    tlr_quick_load_call.scene.text = destination;
    tlr_quick_load_call.status = (flags >> 2) & 1;
    tlr_quick_load_call.travel_accepted = 0;
    @autoreleasepool {
        NSString *scene = [NSString stringWithCharacters:destination length:count];
        NSString *source = tlr_field_map_scene(manager);
        if (!source.length) return 0;
        tlr_quick_load_call.from_navigation = tlr_quick_load_is_navigation(source);
        // Reusing the running field can clear its native action registry while
        // leaving actors with old action IDs. Leave it before restoring the slot.
        tlr_quick_load_call.transit = !tlr_quick_load_call.from_navigation && [scene.uppercaseString isEqual:source];
        if (tlr_quick_load_call.transit) {
            char label[sizeof tlr_field_exit_call.destination / sizeof(uint16_t)];
            const char *exit_label = tlr_field_exit_destination(source.UTF8String, label, sizeof label);
            if (!exit_label) exit_label = "WLD_WRLD";
            count = strlen(exit_label);
            for (size_t i = 0; i <= count; ++i) destination[i] = (uint8_t)exit_label[i];
            tlr_quick_load_stage = TLR_QUICK_LOAD_UNLOAD;
            LOG("TLR quick load: unloading %s via %s before restoring slot %d", source.UTF8String, exit_label, tlr_quick_load_slot);
        } else {
            tlr_quick_load_stage = TLR_QUICK_LOAD_DISPATCHED;
            LOG("TLR quick load: traveling to saved scene %s", scene.UTF8String);
        }
    }
    tlr_quick_load_call.scene.count = tlr_quick_load_call.scene.capacity = (int32_t)count + 1;
    tlr_quick_load_deadline = now_ns() + UINT64_C(30000000000);
    return (uintptr_t)&tlr_quick_load_call | 4;
}

static uintptr_t tlr_quick_load_after_travel(uintptr_t base) {
    if (!tlr_quick_load_call.travel_accepted) {
        tlr_quick_load_finish(base, false);
        return 0;
    }
    if (tlr_quick_load_stage == TLR_QUICK_LOAD_DISPATCHED) {
        tlr_quick_load_finish(base, true);
        return 0;
    }
    uintptr_t manager = tlr_quick_load_call.map_manager;
    uint32_t transition;
    if (manager != tlr_rare_ptr(base + 0x74284a0) ||
        !tlr_rare_read(manager + 0x23c, &transition, sizeof transition) || transition ||
        !tlr_title_return_ready(base)) return 0;
    @autoreleasepool {
        if (!tlr_quick_load_is_navigation(tlr_field_map_scene(manager))) return 0;
    }
    return tlr_quick_load_open_list();
}
