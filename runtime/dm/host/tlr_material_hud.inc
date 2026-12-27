// The native field navigation draw arms this overlay on maps with a minimap.
static int tlr_material_hud_order(NSNumber *missing, TlrMaterialSourceRank source) {
    if (missing && !missing.longLongValue) return 3;
    if (source == TLR_MATERIAL_SOURCE_LOCAL_DROP) return 0;
    if (source == TLR_MATERIAL_SOURCE_LOCAL_GATHER) return 1;
    return 2;
}

enum {
    TLR_FIELD_REWARD_WINDOW = 1 << 0,
    TLR_FIELD_DIALOGUE_WINDOW = 1 << 1,
};

static unsigned tlr_field_open_windows(uintptr_t base) {
    // A scripted map jump can leave inactive dialogue windows registered.
    uintptr_t manager = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b69680));
    struct { uintptr_t data; int32_t count, capacity; } windows;
    uintptr_t entries[256];
    if (!manager || !tlr_rare_read(manager + 0x38, &windows, sizeof(windows)) ||
        windows.count <= 0 || windows.count > windows.capacity || windows.count > 256 ||
        !tlr_rare_read(windows.data, entries, windows.count * sizeof(entries[0]))) return 0;
    unsigned open = 0;
    for (int i = 0; i < windows.count; ++i) {
        uintptr_t window = entries[i];
        if (!window) continue;
        uintptr_t type = tlr_rare_ptr(window) - base;
        if (type == 0x6842fd8) { // UJyoRewardWindow owns dismissal and movement unlock.
            open |= TLR_FIELD_REWARD_WINDOW;
            continue;
        }
        if (type != 0x684d968 && type != 0x6848548 && type != 0x684d470) continue;
        uint8_t state;
        if (!tlr_rare_read(window + 0x58, &state, 1) ||
            (state < 8 && !(0x6e & (1U << state)))) continue; // native draw gate at main+0x2ae8020
        switch (type) {
            case 0x684d968: { // UJyoTalkWindow also skips drawing while suppressed.
                uint8_t suppressed;
                if (state != 2 || !tlr_rare_read(window + 0x238, &suppressed, 1) || suppressed) continue;
                break;
            }
            case 0x684d470: { // UJyoSubtitleWindow also checks subtitle visibility and its text handle.
                uintptr_t menu = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b69780));
                uint8_t subtitles;
                int32_t text;
                if (!menu || !tlr_rare_read(menu + 0x34c, &subtitles, 1) || !(subtitles & 1) ||
                    !tlr_rare_read(window + 0x228, &text, sizeof text) || text == -1) continue;
                break;
            }
        }
        open |= TLR_FIELD_DIALOGUE_WINDOW;
    }
    return open;
}

static BOOL tlr_material_reward_open(uintptr_t base) {
    return (tlr_field_open_windows(base) & TLR_FIELD_REWARD_WINDOW) != 0;
}

static BOOL tlr_field_hud_without_minimap(uintptr_t base, uintptr_t controller, NSString *scene) {
    uintptr_t pawn = controller ? tlr_rare_ptr(controller + 0x618) : 0;
    if (tlr_rare_ptr(pawn) != base + 0x6815ee8) return NO; // native field player pawn
    uintptr_t owner = tlr_rare_ptr(base + 0x74284a0);
    uint32_t transition = 0;
    return owner && tlr_rare_read(owner + 0x23c, &transition, sizeof(transition)) && !transition &&
        [scene isEqualToString:tlr_field_map_scene(owner)];
}

typedef struct { uint32_t lines, rects; } TlrFieldHudCounts;

static uintptr_t tlr_material_hud_present(TlrNativeFrame *frame, TlrFieldHudCounts counts) {
    frame->count = counts.lines;
    frame->rect_count = counts.rects;
    frame->show = counts.lines ? 6 : 0;
    return counts.lines ? (uintptr_t)frame : 0;
}

static uintptr_t tlr_material_hud_tick(uintptr_t base, NSString *minimap_scene) {
    static TlrNativeFrame frame;
    static TlrFieldHudCounts tracking, full;
    static NSDictionary *previous;
    static NSDictionary *order_availability, *live_availability;
    static NSString *previous_scene;
    static uint64_t next_refresh, epoch, scene_revision;
    static BOOL movement_locked, used_minimap;
    if (!base) return 0;
    NSDictionary *snapshot = tlr_rare_map_snapshot();
    uint64_t loaded = atomic_load(&tlr_tracking_load_epoch);
    BOOL has_minimap = minimap_scene.length > 0;
    NSString *scene = has_minimap ? minimap_scene : snapshot[@"scene"];
    BOOL confirmed = scene.length && [scene isEqualToString:snapshot[@"scene"]] &&
        [snapshot[@"field_ready"] boolValue] && [snapshot[@"markers_ready"] boolValue] &&
        [snapshot[@"hudEpoch"] unsignedLongLongValue] == loaded;
    // Ancient Ruins has no native minimap draw. The game canvas still draws
    // after the native menus, so use the active, controllable field there.
    if (!scene.length || (!has_minimap && !confirmed)) return 0;
    NSDictionary *needs = tlr_material_snapshot();
    uint64_t now = now_ns();
    if (used_minimap != has_minimap) {
        used_minimap = has_minimap;
        next_refresh = 0;
    }
    if (previous != needs || epoch != loaded || scene_revision != tlr_rare_scene_revision ||
        frame.main_base != base || ![previous_scene isEqualToString:scene]) {
        previous = needs;
        previous_scene = scene;
        epoch = loaded;
        scene_revision = tlr_rare_scene_revision;
        tracking = full = (TlrFieldHudCounts){0};
        frame.main_base = base;
        next_refresh = 0;
        order_availability = live_availability = nil;
    }
    BOOL refresh = now >= next_refresh;
    if (refresh) {
        uintptr_t controller = tlr_field_controller(base);
        int control = tlr_field_control_state(controller);
        if (control < 0) return 0;
        movement_locked = !control || (!has_minimap && !tlr_field_hud_without_minimap(base, controller, scene));
        next_refresh = now + UINT64_C(100000000);
    }
    // Gathering temporarily locks movement while the native field HUD is active.
    unsigned windows = tlr_field_open_windows(base);
    BOOL reward_open = (windows & TLR_FIELD_REWARD_WINDOW) != 0;
    BOOL hide_field_lists = windows != 0;
    if (movement_locked && (!has_minimap || reward_open)) return 0;
    // Check each draw, including frames that reuse the cached tracking rows.
    if (movement_locked || !refresh)
        return tlr_material_hud_present(&frame, hide_field_lists ? tracking : full);
    if (confirmed && snapshot[@"materialNeeds"] == needs) {
        live_availability = snapshot[@"materialAvailability"];
        // Keep source priority stable until the next confirmed map entry.
        if (!order_availability) order_availability = live_availability;
    }
    NSDictionary *progress = order_availability ? tlr_material_live_progress(base, needs) : nil;
    NSArray *keys = [(order_availability ? needs.allKeys : @[]) sortedArrayUsingComparator:^NSComparisonResult(NSString *a, NSString *b) {
        int left = tlr_material_hud_order(progress[a][@"missing"], [order_availability[a] intValue]);
        int right = tlr_material_hud_order(progress[b][@"missing"], [order_availability[b] intValue]);
        if (left == right) return [a compare:b];
        return left < right ? NSOrderedAscending : NSOrderedDescending;
    }];
    frame.count = frame.rect_count = 0;
    NSUInteger visible = MIN(10, keys.count);
    if (visible) tlr_frame_line(&frame,56,172,.66f,TLR_GOLD,@"素材追踪");
    for (NSUInteger i = 0; i < visible; ++i) {
        NSString *key = keys[i];
        NSDictionary *row = progress[key];
        NSNumber *missing = row[@"missing"];
        BOOL complete = missing && !missing.longLongValue;
        float y = 207+32*i;
        NSString *name = tlr_item_catalog()[@"items"][key][@"name"];
        NSString *quantity = tlr_material_progress_text(row);
        NSUInteger glyphWidth = !missing ? 2 : missing.longLongValue ? quantity.length+1 : quantity.length*2;
        float quantityX = 364-glyphWidth*10;
        float nameScale = MIN(.63f,(quantityX-68)/(32.f*MAX(1,name.length)));
        TlrMaterialSourceRank source = [live_availability[key] intValue];
        TlrInk ink = complete ? TLR_GRAY : source >= TLR_MATERIAL_SOURCE_LOCAL_GATHER ? TLR_GREEN :
            source == TLR_MATERIAL_SOURCE_OTHER_MAP ? TLR_GOLD : TLR_WHITE;
        tlr_frame_line(&frame,56,y,nameScale,ink,name);
        tlr_frame_line(&frame,quantityX,y,.63f,ink,quantity);
        if (complete) frame.rects[frame.rect_count++] =
            (TlrNativeRect){56,y+12,308,1.6f,{.77f,.79f,.81f,.92f}};
    }
    if (keys.count>visible) tlr_frame_line(&frame,56,207+32*visible,.55f,TLR_GRAY,
        [NSString stringWithFormat:@"另有 %lu 种",(unsigned long)(keys.count-visible)]);
    tracking = (TlrFieldHudCounts){frame.count, frame.rect_count};
    if (confirmed && !reward_open) tlr_field_hud_draw(&frame, snapshot);
    full = (TlrFieldHudCounts){frame.count, frame.rect_count};
    return tlr_material_hud_present(&frame, hide_field_lists ? tracking : full);
}
