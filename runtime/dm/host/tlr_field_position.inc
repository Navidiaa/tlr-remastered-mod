// The request is submitted by the front end and consumed on the game thread.
enum { TLR_POSITION_SAVE = 1, TLR_POSITION_LIST, TLR_POSITION_FIRST_ID,
       TLR_POSITION_LIMIT = 10, TLR_POSITION_FAVORITE_LIMIT = 40 };
enum { TLR_POSITION_SHORTCUT_NONE, TLR_POSITION_SHORTCUT_SAVE, TLR_POSITION_SHORTCUT_RECENT_1,
       TLR_POSITION_SHORTCUT_RECENT_2, TLR_POSITION_SHORTCUT_RECENT_3, TLR_POSITION_SHORTCUT_RECENT_4 };
static _Atomic uint64_t tlr_position_request;
static _Atomic int tlr_position_shortcut;
static _Atomic uintptr_t tlr_position_shortcut_base;
static bool tlr_position_shortcut_ready(uintptr_t base, bool returning);

static uint64_t tlr_position_filter_buttons(uint64_t buttons, uint64_t held, int applet_holds_input) {
    static _Atomic uint64_t last_partner, suppressed_buttons;
    uint64_t modifier = held & (DM_BTN_LS | DM_BTN_RS);
    uint64_t partner = 0;
    // Give the existing quick-load and return-to-title chords priority.
    if (modifier == DM_BTN_LS && !(buttons & DM_BTN_L)) partner = buttons & tlr_position_face_buttons;
    if (modifier == DM_BTN_RS) partner = buttons & DM_BTN_L;
    uint64_t pressed = partner & ~atomic_exchange(&last_partner, partner & held);
    uint64_t suppressed = atomic_fetch_and(&suppressed_buttons, held);
    if (pressed && !applet_holds_input &&
        tlr_position_shortcut_ready(atomic_load(&tlr_position_shortcut_base), modifier == DM_BTN_LS)) {
        int shortcut = TLR_POSITION_SHORTCUT_SAVE;
        if (pressed & DM_BTN_X) shortcut = TLR_POSITION_SHORTCUT_RECENT_1;
        else if (pressed & DM_BTN_Y) shortcut = TLR_POSITION_SHORTCUT_RECENT_2;
        else if (pressed & DM_BTN_A) shortcut = TLR_POSITION_SHORTCUT_RECENT_3;
        else if (pressed & DM_BTN_B) shortcut = TLR_POSITION_SHORTCUT_RECENT_4;
        int empty = TLR_POSITION_SHORTCUT_NONE;
        atomic_compare_exchange_strong(&tlr_position_shortcut, &empty, shortcut);
        // Keep the native actions suppressed until their physical buttons are released.
        suppressed |= modifier | partner;
        atomic_fetch_or(&suppressed_buttons, (modifier | partner) & held);
    }
    return buttons & ~suppressed;
}
// All records are owned by the game thread. Only immutable display snapshots
// are handed to the platform UI, which submits a stable record ID.
static NSMutableArray<NSDictionary *> *tlr_position_records;
static NSMutableArray<NSDictionary *> *tlr_position_favorites;
static pthread_mutex_t tlr_position_edit_lock = PTHREAD_MUTEX_INITIALIZER;
static NSDictionary *tlr_position_edit;
static NSDictionary *tlr_position_candidate;
static uint64_t tlr_position_epoch;
static uint64_t tlr_position_next_id = TLR_POSITION_FIRST_ID;
static NSDictionary *tlr_position_pending;
static uint64_t tlr_position_deadline;
static void front_position_list(NSArray<NSDictionary *> *rows, NSArray<NSDictionary *> *favorites,
                                bool refresh_only);

static void tlr_position_edit_favorite(NSNumber *record, NSString *name) {
    pthread_mutex_lock(&tlr_position_edit_lock);
    tlr_position_edit = @{@"id":record, @"name":[name copy] ?: NSNull.null};
    pthread_mutex_unlock(&tlr_position_edit_lock);
    atomic_store(&tlr_position_request, TLR_POSITION_LIST);
}

// Shared with the build-specific guest trampoline in menu_test.S.
static struct {
    uintptr_t pawn;
    float target[3];
    uint32_t result; // 0 while queued, 1 blocked, 2 moved, 3 paused, 4 saved
    uint32_t action;
} tlr_position_call;
static bool tlr_position_from_travel;
_Static_assert(offsetof(__typeof__(tlr_position_call), result) == 20, "position trampoline layout");
_Static_assert(offsetof(__typeof__(tlr_position_call), action) == 24, "position action layout");

static TlrNativeFrame tlr_position_notice;
static uint64_t tlr_position_notice_until;

static bool tlr_position_available(void) {
    return gate_obs_present(OBS_TLR_POSITION_FRAME);
}

static void tlr_position_message(uintptr_t base, NSString *text, TlrInk ink, const char *status) {
    TlrNativeFrame *frame = &tlr_position_notice;
    frame->main_base = base;
    frame->show = 6;
    frame->count = 0;
    frame->rect_count = 1;
    frame->rects[0] = (TlrNativeRect){640, 835, 640, 58, {.012f, .023f, .05f, .88f}};
    tlr_frame_line(frame, 670, 850, 1.0f, ink, text);
    tlr_position_notice_until = now_ns() + UINT64_C(2300000000);
    LOG("TLR field position: %s", status);
}

static void tlr_position_cancel_pending(uint64_t epoch) {
    tlr_position_epoch = epoch;
    tlr_position_candidate = nil;
    tlr_position_pending = nil;
    tlr_position_deadline = 0;
    tlr_position_call.result = 0;
    tlr_position_from_travel = false;
    tlr_position_notice_until = 0;
}

static bool tlr_position_valid_coordinates(const float xyz[3]) {
    return fabsf(xyz[0]) < 1e7f && fabsf(xyz[1]) < 1e7f && fabsf(xyz[2]) < 1e7f;
}

static uintptr_t tlr_position_move(uintptr_t pawn, const float xyz[3], bool from_travel) {
    if (!tlr_position_valid_coordinates(xyz)) return 0;
    memcpy(tlr_position_call.target, xyz, sizeof tlr_position_call.target);
    tlr_position_call.pawn = pawn;
    tlr_position_call.action = 0;
    tlr_position_from_travel = from_travel;
    return (uintptr_t)&tlr_position_call;
}

static bool tlr_position_same_label(NSString *a, NSString *b) {
    return [a.uppercaseString isEqualToString:b.uppercaseString];
}

static bool tlr_position_scene_in_area(NSString *scene, NSString *area) {
    return area.length && [scene.uppercaseString hasPrefix:[area.uppercaseString stringByAppendingString:@"_"]];
}

#include "tlr_position_sync.inc"

static NSMutableArray *tlr_position_display_points(NSArray *points, NSArray *previous) {
    NSMutableDictionary *ids = [NSMutableDictionary dictionaryWithCapacity:previous.count];
    for (NSDictionary *point in previous) ids[point[@"key"]] = point[@"id"];
    NSMutableArray *display = [NSMutableArray arrayWithCapacity:points.count];
    for (NSDictionary *point in points) {
        NSMutableDictionary *row = [point mutableCopy];
        row[@"id"] = ids[point[@"key"]] ?: @(tlr_position_next_id++);
        [display addObject:row];
    }
    return display;
}

static void tlr_position_load_records(void) {
    pthread_mutex_lock(&tlr_position_sync_lock);
    tlr_position_sync_load_locked();
    NSDictionary *state = tlr_position_state;
    pthread_mutex_unlock(&tlr_position_sync_lock);
    NSDictionary *changes = state[@"favorites"];
    NSArray *keys = [changes.allKeys sortedArrayUsingComparator:^NSComparisonResult(NSString *a, NSString *b) {
        NSDate *first = changes[a][@"added"] ?: NSDate.distantPast;
        NSDate *second = changes[b][@"added"] ?: NSDate.distantPast;
        NSComparisonResult order = [second compare:first];
        return order == NSOrderedSame ? [a compare:b] : order;
    }];
    NSMutableArray *favorites = [NSMutableArray array];
    for (NSString *key in keys) {
        NSDictionary *point = changes[key][@"point"];
        if (point) [favorites addObject:point];
        if (favorites.count == TLR_POSITION_FAVORITE_LIMIT) break;
    }
    tlr_position_records = tlr_position_display_points(state[@"records"], tlr_position_records);
    tlr_position_favorites = tlr_position_display_points(favorites, tlr_position_favorites);
}

static NSDictionary *tlr_position_find(NSArray *list, NSNumber *record) {
    for (NSDictionary *point in list)
        if ([point[@"id"] isEqual:record]) return point;
    return nil;
}

static bool tlr_position_apply_edit(NSDictionary *edit) {
    NSDictionary *favorite = tlr_position_find(tlr_position_favorites, edit[@"id"]);
    id name = edit[@"name"];
    if (name == NSNull.null)
        return favorite && tlr_position_sync_edit(favorite, true, true);
    name = [name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (![name length] || [name length] > 60) return false;

    NSDictionary *point = favorite ?: tlr_position_find(tlr_position_records, edit[@"id"]);
    if (!point) return false;
    if (!favorite) {
        if (tlr_position_favorites.count >= TLR_POSITION_FAVORITE_LIMIT) return false;
        for (NSDictionary *existing in tlr_position_favorites)
            if ([existing[@"key"] isEqual:point[@"key"]]) return false;
    }
    NSMutableDictionary *edited = [point mutableCopy];
    edited[@"name"] = name;
    return tlr_position_sync_edit(edited, true, false);
}

static NSString *tlr_position_area(uintptr_t manager, NSString *scene) {
    NSString *area = manager ? tlr_rare_fstring(manager + 0x228) : nil;
    if (!tlr_position_scene_in_area(scene, area) ||
        tlr_position_same_label(area, @"WLD") || tlr_position_same_label(area, @"TTL"))
        return nil;
    return area;
}

static bool tlr_position_city_overview(NSString *scene) {
    return scene.length == 8 && [scene.uppercaseString hasSuffix:@"_CITY"];
}

static bool tlr_position_navigation_ready(uintptr_t controller) {
    // The overview ignores pawn movement but can accept a native map jump.
    uintptr_t camera = controller ? tlr_rare_ptr(controller + 0x630) : 0;
    float fade;
    return camera && tlr_rare_read(camera + 0x504, &fade, sizeof fade) && fade >= 0 && fade < .01f;
}

static bool tlr_position_shortcut_ready(uintptr_t base, bool returning) {
    if (!base) return false;
    uintptr_t controller = tlr_field_controller(base);
    uintptr_t pawn = controller ? tlr_rare_ptr(controller + 0x618) : 0;
    if (!pawn || tlr_rare_ptr(pawn) != base + 0x6815ee8 || tlr_field_open_windows(base)) return false;
    uintptr_t manager = tlr_rare_ptr(base + 0x74284a0);
    uint32_t transition;
    if (!manager || !tlr_rare_read(manager + 0x23c, &transition, sizeof transition) || transition) return false;
    @autoreleasepool {
        NSString *scene = tlr_field_map_scene(manager);
        if (!tlr_position_area(manager, scene)) return false;
        if (tlr_position_city_overview(scene)) return returning && tlr_position_navigation_ready(controller);
        return tlr_field_control_state(controller) == 1;
    }
}

// Scripted entrances can report lowercase labels. Pass the enabled table row's
// original label to the native transition even when the saved spelling differs.
static NSString *tlr_position_active_destination(uintptr_t manager, NSString *scene) {
    TlrRareRawTable maps;
    if (!tlr_rare_raw_table(manager + 0xa78, 0x18, 0x60, &maps)) return nil;
    const unsigned char *row = maps.rows.bytes;
    for (int i = 0; i < maps.count; ++i, row += maps.stride) {
        if (row[8] != 1) continue;
        NSString *label = tlr_rare_raw_string(maps, (uint32_t)tlr_i32(row + 4));
        if (!tlr_position_same_label(scene, label)) continue;
        BOOL valid = YES;
        if (tlr_rare_condition(maps, (uint32_t)tlr_i32(row + 0xc), manager, &valid) && valid)
            return label;
    }
    return nil;
}

static NSString *tlr_position_row_title(NSDictionary *row) {
    static NSDateFormatter *clock;
    if (!clock) {
        clock = [NSDateFormatter new];
        clock.dateStyle = NSDateFormatterShortStyle;
        clock.timeStyle = NSDateFormatterMediumStyle;
    }
    NSString *scene = row[@"scene"];
    NSString *map = tlr_tracking_map_name(scene.uppercaseString);
    return [NSString stringWithFormat:@"%@   %@", map.length ? map : scene, [clock stringFromDate:row[@"time"]]];
}

static NSArray *tlr_position_rows(NSArray *points, uintptr_t manager, NSString *scene,
                                  NSString *area, bool cross_map_available) {
    NSMutableArray *rows = [NSMutableArray arrayWithCapacity:points.count];
    for (NSDictionary *point in points) {
        bool enabled = tlr_position_same_label(area, point[@"area"]) &&
            (tlr_position_same_label(scene, point[@"scene"]) ||
             (cross_map_available && tlr_position_active_destination(manager, point[@"scene"])));
        NSMutableDictionary *row = [@{@"id":point[@"id"], @"title":tlr_position_row_title(point),
                                      @"enabled":@(enabled)} mutableCopy];
        if (point[@"name"]) row[@"name"] = point[@"name"];
        for (NSDictionary *favorite in tlr_position_favorites) {
            if (![point[@"key"] isEqual:favorite[@"key"]]) continue;
            row[@"favoriteID"] = favorite[@"id"];
            break;
        }
        [rows addObject:[row copy]];
    }
    return [rows copy];
}

#include "tlr_field_ladder.inc"

static uintptr_t tlr_position_tick(uintptr_t base, bool cross_map_available, bool blocked, int shortcut) {
    static uint64_t next_sync;
    uint64_t now = now_ns();
    if (now >= next_sync) {
        next_sync = now + UINT64_C(15000000000);
        tlr_position_sync_request();
    }
    uint64_t epoch = atomic_load(&tlr_tracking_load_epoch);
    if (tlr_position_epoch != epoch) {
        tlr_position_cancel_pending(epoch);
        atomic_exchange(&tlr_position_request, 0);
        shortcut = TLR_POSITION_SHORTCUT_NONE;
    }
    uint64_t request = atomic_exchange(&tlr_position_request, 0);
    if (request) shortcut = TLR_POSITION_SHORTCUT_NONE;
    if (shortcut == TLR_POSITION_SHORTCUT_SAVE) request = TLR_POSITION_SAVE;
    bool refreshed = atomic_exchange(&tlr_position_synced, false);
    if (!request && !shortcut && !refreshed && !tlr_position_pending && !tlr_position_call.result) return 0;

    @autoreleasepool {
        if (!tlr_position_records || refreshed) tlr_position_load_records();
        bool returned = tlr_position_call.result == 2;
        switch (tlr_position_call.result) {
            case 1:
                tlr_position_message(base, tlr_position_from_travel ? @"\u5730\u56fe\u843d\u70b9\u53d7\u963b" :
                                     @"落点受阻，无法返回", TLR_GOLD, "destination blocked");
                break;
            case 2:
                tlr_position_message(base, tlr_position_from_travel ? @"\u5df2\u5230\u8fbe\u5730\u56fe\u843d\u70b9" :
                                     @"已返回记录位置", TLR_AQUA, "returned");
                break;
            case 3:
                tlr_position_message(base, @"游戏暂停中", TLR_GOLD, "paused");
                break;
            case 4:
                if (tlr_position_candidate && tlr_position_sync_edit(tlr_position_candidate, false, false)) {
                    tlr_position_load_records();
                    LOG("TLR field position: saved id=%llu scene=%s package=%s count=%lu",
                        (unsigned long long)[tlr_position_candidate[@"id"] unsignedLongLongValue],
                        [tlr_position_candidate[@"scene"] UTF8String], [tlr_position_candidate[@"package"] UTF8String],
                        (unsigned long)tlr_position_records.count);
                    tlr_position_message(base, @"位置已保存", TLR_AQUA, "saved");
                } else if (tlr_position_candidate) {
                    tlr_position_message(base, @"位置保存失败", TLR_GOLD, "save failed");
                }
                break;
        }
        tlr_position_call.result = 0;
        tlr_position_from_travel = false;
        tlr_position_candidate = nil;

        uintptr_t manager = base ? tlr_rare_ptr(base + 0x74284a0) : 0;
        uint32_t transition = UINT32_MAX;
        if (manager) tlr_rare_read(manager + 0x23c, &transition, sizeof transition);
        NSString *scene = manager ? tlr_rare_fstring(manager + 0x170) : nil;
        NSString *area = tlr_position_area(manager, scene);
        bool stable = transition == 0 && area &&
            tlr_position_same_label(scene, tlr_rare_fstring(manager + 0x218));
        bool overview = tlr_position_city_overview(scene);

        if (request == TLR_POSITION_LIST || refreshed) {
            if (request == TLR_POSITION_LIST) {
                pthread_mutex_lock(&tlr_position_edit_lock);
                NSDictionary *edit = tlr_position_edit;
                tlr_position_edit = nil;
                pthread_mutex_unlock(&tlr_position_edit_lock);
                if (edit) {
                    if (tlr_position_apply_edit(edit)) tlr_position_load_records();
                    else tlr_position_message(base, @"未能更新收藏", TLR_GOLD, "favorite edit rejected");
                } else {
                    tlr_position_sync_request();
                }
            }
            NSString *available_area = stable ? area : nil;
            NSArray *rows = tlr_position_rows(tlr_position_records, manager, scene, available_area, cross_map_available);
            NSArray *favorites = tlr_position_rows(tlr_position_favorites, manager, scene, available_area, cross_map_available);
            front_position_list(rows, favorites, request != TLR_POSITION_LIST);
        }

        uintptr_t controller = stable && !blocked && !tlr_field_open_windows(base) ? tlr_field_controller(base) : 0;
        uintptr_t pawn = controller ? tlr_rare_ptr(controller + 0x618) : 0;
        bool pawn_ready = pawn && tlr_rare_ptr(pawn) == base + 0x6815ee8;
        bool ready = pawn_ready && !overview && tlr_field_control_state(controller) == 1;
        bool overview_return = overview && pawn_ready && cross_map_available &&
            request != TLR_POSITION_SAVE && tlr_position_navigation_ready(controller);
        if (returned && ready && pawn == tlr_position_call.pawn)
            tlr_field_ladder_arrived(base, manager, pawn, scene);
        uintptr_t level = ready ? tlr_rare_ptr(pawn + 0x20) : 0;
        NSString *package = level ? tlr_map_package((const uint8_t *)base, (const uint8_t *)level) : nil;

        if (tlr_position_pending) {
            if (now_ns() >= tlr_position_deadline ||
                (stable && !tlr_position_same_label(area, tlr_position_pending[@"area"]))) {
                tlr_position_pending = nil;
                tlr_position_message(base, @"未能加载记录的子地图", TLR_GOLD, "submap load cancelled");
                return 0;
            }
            if (!ready || !tlr_position_same_label(scene, tlr_position_pending[@"scene"])) return 0;
            if (!tlr_position_same_label(package, tlr_position_pending[@"package"])) return 0;
            NSDictionary *point = tlr_position_pending;
            tlr_position_pending = nil;
            float xyz[3];
            [point[@"position"] getBytes:xyz length:sizeof xyz];
            // The native entrance may already be the saved position. The
            // pawn can still be a few centimeters below its settled height.
            uintptr_t root = tlr_rare_ptr(pawn + 0x158);
            float current[3];
            if (root && tlr_rare_read(root + 0x190, current, sizeof current)) {
                float dx = current[0] - xyz[0], dy = current[1] - xyz[1], dz = current[2] - xyz[2];
                if (dx * dx + dy * dy + dz * dz <= 25.0f) {
                    tlr_position_message(base, @"已返回记录位置", TLR_AQUA, "returned at native entrance");
                    return 0;
                }
            }
            return tlr_position_move(pawn, xyz, false);
        }

        if ((!request && !shortcut) || request == TLR_POSITION_LIST) return 0;
        if ((!ready || !package.length) && !overview_return) {
            tlr_position_message(base, @"只能在自由探索时使用", TLR_GOLD, "field unavailable");
            return 0;
        }
        if (request == TLR_POSITION_SAVE) {
            uintptr_t root = tlr_rare_ptr(pawn + 0x158);
            float xyz[3];
            if (!root || !tlr_rare_read(root + 0x190, xyz, sizeof xyz) ||
                !tlr_position_valid_coordinates(xyz)) {
                tlr_position_message(base, @"无法读取当前位置", TLR_GOLD, "position unavailable");
                return 0;
            }
            tlr_position_candidate = @{
                @"id":@(tlr_position_next_id++), @"key":NSUUID.UUID.UUIDString,
                @"area":area, @"scene":scene, @"package":package,
                @"time":[NSDate date], @"position":[NSData dataWithBytes:xyz length:sizeof xyz],
            };
            tlr_position_call.pawn = pawn;
            tlr_position_call.action = TLR_POSITION_SAVE;
            return (uintptr_t)&tlr_position_call;
        }

        NSDictionary *point;
        if (shortcut >= TLR_POSITION_SHORTCUT_RECENT_1) {
            NSUInteger index = (NSUInteger)(shortcut - TLR_POSITION_SHORTCUT_RECENT_1);
            if (index >= tlr_position_records.count) {
                tlr_position_message(base, @"\u8be5\u4f4d\u7f6e\u5c1a\u672a\u4fdd\u5b58", TLR_GOLD, "recent position unavailable");
                return 0;
            }
            point = tlr_position_records[index];
        } else {
            point = tlr_position_find(tlr_position_records, @(request)) ?:
                    tlr_position_find(tlr_position_favorites, @(request));
        }
        if (tlr_position_same_label(area, point[@"area"])) {
            if (ready && tlr_position_same_label(scene, point[@"scene"]) &&
                tlr_position_same_label(package, point[@"package"])) {
                float xyz[3];
                [point[@"position"] getBytes:xyz length:sizeof xyz];
                return tlr_position_move(pawn, xyz, false);
            }
            // Enter at the native map entrance before checking the saved
            // landing point against the newly loaded collision geometry.
            NSString *destination = cross_map_available ? tlr_position_active_destination(manager, point[@"scene"]) : nil;
            if (destination) {
                uintptr_t jump = tlr_field_map_jump(manager, pawn, destination.UTF8String, 0);
                if (jump) {
                    tlr_position_pending = point;
                    tlr_position_deadline = now_ns() + UINT64_C(20000000000);
                    LOG("TLR field position: loading %s from %s", destination.UTF8String, scene.UTF8String);
                    return jump;
                }
            }
        }
        tlr_position_message(base, @"当前位置无法返回该记录", TLR_GOLD, "record unavailable from current area");
        return 0;
    }
}
