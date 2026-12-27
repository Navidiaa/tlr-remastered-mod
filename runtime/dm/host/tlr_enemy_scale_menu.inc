static BOOL tlr_quest_open;
static void tlr_quest_opened(void);
static void tlr_quest_show(TlrNativeFrame *frame);
static BOOL tlr_tracking_menu_open, tlr_material_menu;
static BOOL tlr_item_sources_open;
static void tlr_item_sources_begin(uint32_t key, uint64_t buttons);
static void tlr_tracking_menu_opened(void);
static void tlr_tracking_menu_show(TlrNativeFrame *frame);
static BOOL tlr_bestiary_open;
static void tlr_bestiary_opened(void);
static void tlr_bestiary_show(TlrNativeFrame *frame);
// Added command uses the existing main-menu arrays and cursor. All drawing is
// performed by the game's immediate text and canvas painter.
static TlrNativeFrame tlr_scale_menu_frame;
static uintptr_t tlr_scale_menu_panel, tlr_scale_menu_controller;
static float tlr_scale_menu_label_y[5];
static uint64_t tlr_scale_menu_seen, tlr_scale_menu_buttons;
static BOOL tlr_scale_menu_open, tlr_scale_menu_closing;
enum {
    TLR_SCALE_SKILL_ROW = 3,
    TLR_SCALE_MONEY_ROW,
    TLR_SCALE_GUILD_ROW,
    TLR_SCALE_ROW_COUNT,
};
static unsigned tlr_scale_menu_row;
static NSString *tlr_scale_money_result;
static uint64_t tlr_scale_menu_repeat_buttons, tlr_scale_menu_repeat_at;

static NSUserDefaults *tlr_scale_preferences(void) {
    static NSUserDefaults *preferences;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ preferences = [[NSUserDefaults alloc] initWithSuiteName:@"nxnative.TLR.ModSettings"]; });
    return preferences;
}

static void tlr_scale_settings_load(void) {
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSUserDefaults *p = tlr_scale_preferences();
        [p registerDefaults:@{@"enemyHpPercent": @100, @"enemyDamagePercent": @100,
                              @"enemyHealPercent": @100, @"skillExperienceMultiplier": @1,
                              @"guildTaskTrackingVisible": @YES}];
        tlr_scale_hp_percent = MAX(10, MIN(1000, (int)[p integerForKey:@"enemyHpPercent"]));
        tlr_scale_damage_percent = MAX(10, MIN(1000, (int)[p integerForKey:@"enemyDamagePercent"]));
        tlr_scale_heal_percent = MAX(100, MIN(10000, (int)[p integerForKey:@"enemyHealPercent"]));
        tlr_scale_skill_multiplier = [p integerForKey:@"skillExperienceMultiplier"] == 2 ? 2 : 1;
        tlr_guild_tracking_enabled = [p boolForKey:@"guildTaskTrackingVisible"];
    });
}

static void tlr_scale_settings_save(void) {
    NSUserDefaults *p = tlr_scale_preferences();
    [p setInteger:tlr_scale_hp_percent forKey:@"enemyHpPercent"];
    [p setInteger:tlr_scale_damage_percent forKey:@"enemyDamagePercent"];
    [p setInteger:tlr_scale_heal_percent forKey:@"enemyHealPercent"];
    [p setInteger:tlr_scale_skill_multiplier forKey:@"skillExperienceMultiplier"];
    [p setBool:tlr_guild_tracking_enabled forKey:@"guildTaskTrackingVisible"];
    [p synchronize];
}

static void tlr_scale_menu_observe(uint64_t *r, int param) {
    tlr_scale_menu_panel = r[19];
    tlr_scale_menu_controller = r[21];
    tlr_scale_menu_seen = now_ns();
    if (!param) {
        // Keep the matching layout for guest bundles built before row capture.
        const float legacy[] = {592, 682, 622, 652, 712};
        memcpy(tlr_scale_menu_label_y, legacy, sizeof(legacy));
        return;
    }
    memset(tlr_scale_menu_label_y, 0, sizeof(tlr_scale_menu_label_y));
    // Native draw frame at main+0x2c0029c: command and Y arrays include separators.
    int count;
    uintptr_t commands, rows;
    int ids[24];
    float y[24];
    if (!tlr_rare_read(r[29] - 0x98, &count, sizeof(count)) || count < 1 || count > (int)(sizeof(ids) / sizeof(*ids)) ||
        !tlr_rare_read(r[29] - 0xa0, &commands, sizeof(commands)) ||
        !tlr_rare_read(r[29] - 0xc0, &rows, sizeof(rows)) ||
        !tlr_rare_read(commands, ids, count * sizeof(*ids)) ||
        !tlr_rare_read(rows, y, count * sizeof(*y))) return;
    for (int i = 0; i < count; i++)
        if (ids[i] >= 10 && ids[i] <= 14)
            tlr_scale_menu_label_y[ids[i] - 10] = 254 + y[i];   // origin of the native 1920×1080 main-menu column
    static BOOL reported;
    if (!reported && tlr_scale_menu_label_y[0]) {
        reported = YES;
        LOG("TLR: custom menu row positions %.1f %.1f %.1f %.1f %.1f",
            tlr_scale_menu_label_y[0], tlr_scale_menu_label_y[2], tlr_scale_menu_label_y[3],
            tlr_scale_menu_label_y[1], tlr_scale_menu_label_y[4]);
    }
}

static void tlr_scale_menu_confirm(uint64_t *r, int param) {
    (void)param;
    if ((uint32_t)r[8]==13) {if (!tlr_quest_open) tlr_quest_opened();return;}
    if ((uint32_t)r[8]==12) {if (!tlr_bestiary_open) tlr_bestiary_opened();return;}
    if ((uint32_t)r[8]==11 || (uint32_t)r[8]==14) {
        if (!tlr_tracking_menu_open) {
            tlr_material_menu = (uint32_t)r[8]==14;
            tlr_tracking_menu_opened();
        }
        return;
    }
    if ((uint32_t)r[8] != 10 || tlr_scale_menu_open) return;
    tlr_scale_settings_load();
    tlr_scale_menu_open = YES;
    tlr_scale_menu_closing = NO;
    tlr_scale_menu_row = 0;
    tlr_scale_money_result = nil;
    tlr_scale_menu_repeat_buttons = tlr_scale_menu_repeat_at = 0;
    int32_t axes[4];
    dm_input_peek(&tlr_scale_menu_buttons, axes);
    dm_input_hold(1);
    LOG("TLR Enemy Scale: opened native settings hp=%d damage=%d heal=%d",
        tlr_scale_hp_percent, tlr_scale_damage_percent, tlr_scale_heal_percent);
}

static void tlr_scale_menu_rect(float x, float y, float w, float h,
                                float red, float green, float blue, float alpha) {
    TlrNativeFrame *f = &tlr_scale_menu_frame;
    if (f->rect_count < TLR_NATIVE_RECTS)
        f->rects[f->rect_count++] = (TlrNativeRect){x,y,w,h,{red,green,blue,alpha}};
}

// Read the live remainder and the game's configured per-rank threshold.
// Keep the menu read-only and tolerate table teardown during transitions.
static void tlr_menu_brank_experience(TlrNativeFrame *frame) {
    uintptr_t root = tlr_rare_ptr(frame->main_base + 0x6b66db0);
    root = root ? tlr_rare_ptr(root) : 0;
    root = root ? tlr_rare_ptr(root + 0x28) : 0;
    uintptr_t manager = root ? tlr_rare_ptr(root + 0x28) : 0;
    TlrTable system, parameters;
    uint8_t state[12], config[8];
    if (!manager || !tlr_rare_table(manager, 0xea, 668, &system) ||
        !tlr_rare_table(manager, 0x12e, 8, &parameters) ||
        !tlr_rare_read((uintptr_t)system.data, state, sizeof(state)) ||
        !tlr_rare_read((uintptr_t)parameters.data, config, sizeof(config))) return;
    int experience = tlr_i32(state + 8), threshold = tlr_i32(config + 4);
    if (experience < 0 || threshold <= 0) return;
    tlr_frame_line(frame, 1450, 250, .72f, TLR_WHITE,
                   [NSString stringWithFormat:@"%d/%d", experience, threshold]);
    if (getenv("DM_TLR_BR_PROBE")) {
        static uint64_t previous = UINT64_MAX;
        uint64_t value = ((uint64_t)(uint32_t)experience << 32) | (uint32_t)threshold;
        if (value != previous) {
            previous = value;
            LOG("TLR BR experience: rank=%d progress=%d/%d", tlr_s16(state + 6), experience, threshold);
        }
    }
}

// PLAN t_party_common (E6), row 0, km_money at +0; native maximum 99,999,999.
// Resolve live work data for each action, rather than retaining a save pointer.
static BOOL tlr_scale_grant_money(uintptr_t base, int32_t *balance) {
    uintptr_t root = tlr_rare_ptr(base + 0x6b66db0);
    root = root ? tlr_rare_ptr(root) : 0;
    root = root ? tlr_rare_ptr(root + 0x28) : 0;
    uintptr_t manager = root ? tlr_rare_ptr(root + 0x28) : 0;
    TlrTable party;
    int32_t current;
    if (!manager || !tlr_rare_table(manager, 0xe6, 16, &party) || party.count != 1 ||
        !tlr_rare_read((uintptr_t)party.data, &current, sizeof(current)) ||
        current < 0 || current > 99999999) return NO;
    int32_t next = (int32_t)MIN((int64_t)99999999, (int64_t)current + 1000000);
    if (vm_write(mach_task_self(), (vm_address_t)party.data,
                 (vm_offset_t)&next, sizeof(next)) != KERN_SUCCESS) return NO;
    *balance = next;
    LOG("TLR money action: %d -> %d", current, next);
    return YES;
}

static uintptr_t tlr_scale_menu_tick(void) {
    TlrNativeFrame *f = &tlr_scale_menu_frame;
    f->show = f->count = f->rect_count = f->map_rect_count = 0;
    f->help_text[0]=0;
    if (!tlr_scale_menu_open && !tlr_tracking_menu_open && !tlr_bestiary_open && !tlr_quest_open && (!tlr_scale_menu_panel ||
        now_ns() - tlr_scale_menu_seen > UINT64_C(100000000))) return f->help_count ? (uintptr_t)f : 0;
    if (!f->main_base) for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main")) { f->main_base=(uintptr_t)g_mod[i].base; break; }
    if (!f->main_base) return 0;
    if (!tlr_scale_menu_open && !tlr_tracking_menu_open && !tlr_bestiary_open && !tlr_quest_open) tlr_menu_brank_experience(f);
    // This label fills the added native row; the original renderer has no
    // localized resource for command 10 and safely skips its text handle.
    NSString *labels[] = {@"\u96be\u5ea6\u8bbe\u7f6e", @"\u602a\u7269\u8ffd\u8e2a",
                          @"\u602a\u7269\u624b\u518c", @"\u4efb\u52a1\u624b\u518c", @"\u7d20\u6750\u8ffd\u8e2a"};
    for (int i = 0; i < 5; i++)
        if (tlr_scale_menu_label_y[i]) tlr_frame_line(f, 220, tlr_scale_menu_label_y[i], .85f, TLR_WHITE, labels[i]);
    int selected=-1; uint64_t commands=0; uint8_t command=0;
    if (tlr_rare_read(tlr_scale_menu_controller+0x2e8,&selected,4) && selected>=0 && selected<17 &&
        tlr_rare_read(tlr_scale_menu_controller+0x2b0,&commands,8) &&
        tlr_rare_read(commands+selected,&command,1) && (command==10 || command==11 || command==12 || command==13 || command==14)) {
        NSString *help=command==14 ? @"查看素材库存、累计需求与取得方式。" : command==13 ? @"\u6309\u5e8f\u53f7\u67e5\u770b\u652f\u7ebf\u4efb\u52a1\uff0cX\u6807\u8bb0\u5b8c\u6210\u3002" : command==12 ? @"\u67e5\u770b\u5168\u90e8\u7a00\u6709\u602a\u7269\u7684\u53c2\u6570\u3001\u6389\u843d\u548c\u5237\u65b0\u5730\u70b9\u3002" :
            command==11 ? @"\u67e5\u770b\u548c\u53d6\u6d88\u5df2\u8ffd\u8e2a\u7684\u602a\u7269\u3002" :
            @"\u8c03\u6574\u654c\u65b9\u8840\u91cf\u3001\u4f24\u5bb3\u3001\u6062\u590d\u91cf\u548c\u6280\u80fd\u7ecf\u9a8c\u3002";
        help=[@"                      " stringByAppendingString:help];
        NSUInteger length=MIN(help.length,61);
        [help getCharacters:f->help_text range:NSMakeRange(0,length)];
        f->help_text[length]=0xe001;f->help_text[length+1]=0xe00b;f->help_text[length+2]=0;
    }
    if (tlr_tracking_menu_open && !tlr_item_sources_open) tlr_tracking_menu_show(f);
    if (tlr_bestiary_open) tlr_bestiary_show(f);
    if (tlr_quest_open) tlr_quest_show(f);
    if (tlr_scale_menu_open) {
        uint64_t buttons; int32_t axes[4];
        dm_input_peek(&buttons, axes);
        if (axes[0] < -16000) buttons |= DM_BTN_LEFT;
        if (axes[0] > 16000) buttons |= DM_BTN_RIGHT;
        if (axes[1] > 16000) buttons |= DM_BTN_UP;
        if (axes[1] < -16000) buttons |= DM_BTN_DOWN;
        uint64_t pressed = buttons & ~tlr_scale_menu_buttons;
        tlr_scale_menu_buttons = buttons;
        // Repeat only directional controls; confirm/cancel remain edge-triggered.
        uint64_t direction = buttons & (DM_BTN_UP | DM_BTN_DOWN | DM_BTN_LEFT | DM_BTN_RIGHT | DM_BTN_L | DM_BTN_R);
        uint64_t stamp = now_ns();
        if (direction != tlr_scale_menu_repeat_buttons) {
            tlr_scale_menu_repeat_buttons = direction;
            tlr_scale_menu_repeat_at = stamp + UINT64_C(350000000);
        } else if (direction && stamp >= tlr_scale_menu_repeat_at) {
            pressed |= direction;
            tlr_scale_menu_repeat_at = stamp + UINT64_C(85000000);
        }
        if ((pressed & DM_BTN_B) || ((pressed & DM_BTN_A) &&
            tlr_scale_menu_row != TLR_SCALE_MONEY_ROW && tlr_scale_menu_row != TLR_SCALE_GUILD_ROW))
            tlr_scale_menu_closing = YES;
        if (tlr_scale_menu_closing) {
            if (!(buttons & (DM_BTN_B | DM_BTN_A))) {
                tlr_scale_settings_save();
                tlr_scale_menu_open = tlr_scale_menu_closing = NO;
                dm_input_hold(0);
            }
        } else {
            if ((pressed & DM_BTN_UP) && tlr_scale_menu_row) tlr_scale_menu_row--;
            if ((pressed & DM_BTN_DOWN) && tlr_scale_menu_row + 1 < TLR_SCALE_ROW_COUNT) tlr_scale_menu_row++;
            if (tlr_scale_menu_row == TLR_SCALE_MONEY_ROW) {
                if (pressed & DM_BTN_A) {
                    int32_t balance;
                    tlr_scale_money_result = tlr_scale_grant_money(f->main_base, &balance) ?
                        [NSString stringWithFormat:@"\u5f53\u524d\u91d1\u94b1\uff1a%d", balance] :
                        @"\u672a\u80fd\u83b7\u53d6\u91d1\u94b1\uff0c\u8bf7\u8bfb\u6863\u8fdb\u5165\u6e38\u620f\u540e\u91cd\u8bd5";
                }
            } else if (tlr_scale_menu_row == TLR_SCALE_GUILD_ROW) {
                BOOL next = tlr_guild_tracking_enabled;
                if (pressed & DM_BTN_LEFT) next = NO;
                else if (pressed & DM_BTN_RIGHT) next = YES;
                else if (pressed & DM_BTN_A) next = !next;
                if (next != tlr_guild_tracking_enabled) {
                    tlr_guild_tracking_enabled = next;
                    tlr_rare_next_scan = 0;
                    tlr_scale_settings_save();
                }
            } else if (tlr_scale_menu_row == TLR_SCALE_SKILL_ROW) {
                int next = tlr_scale_skill_multiplier;
                if (pressed & (DM_BTN_LEFT | DM_BTN_L | DM_BTN_X)) next = 1;
                else if (pressed & (DM_BTN_RIGHT | DM_BTN_R)) next = 2;
                if (next != tlr_scale_skill_multiplier) {
                    tlr_scale_skill_multiplier = next; tlr_scale_settings_save();
                }
            } else {
                int *value = tlr_scale_menu_row == 0 ? &tlr_scale_hp_percent :
                             tlr_scale_menu_row == 1 ? &tlr_scale_damage_percent : &tlr_scale_heal_percent;
                int step = tlr_scale_menu_row == 2 ? 100 : 10;
                int delta = (pressed & DM_BTN_RIGHT ? step : 0) - (pressed & DM_BTN_LEFT ? step : 0);
                delta += (pressed & DM_BTN_R ? step*10 : 0) - (pressed & DM_BTN_L ? step*10 : 0);
                int next = (pressed & DM_BTN_X) ? 100 : *value + delta;
                next = MAX(tlr_scale_menu_row == 2 ? 100 : 10,
                           MIN(tlr_scale_menu_row == 2 ? 10000 : 1000, next));
                if (next != *value) { *value=next; tlr_scale_settings_save(); }
            }
        }
        if (tlr_scale_menu_open) {
            tlr_scale_menu_rect(810,225,990,600,.035f,.055f,.10f,.96f);
            tlr_scale_menu_rect(810,225,990,3,.68f,.72f,.82f,1);
            tlr_scale_menu_rect(810,822,990,3,.68f,.72f,.82f,1);
            tlr_frame_line(f,850,250,1.15f,TLR_GOLD,@"\u96be\u5ea6\u8bbe\u7f6e");
            static NSString *const titles[TLR_SCALE_ROW_COUNT] = {
                @"敌方血量", @"敌方伤害", @"敌方恢复量", @"技能经验倍率",
                @"获得金钱 1000000", @"公会任务追踪",
            };
            NSString *values[TLR_SCALE_ROW_COUNT] = {
                [NSString stringWithFormat:@"%.1f 倍", tlr_scale_hp_percent / 100.f],
                [NSString stringWithFormat:@"%.1f 倍", tlr_scale_damage_percent / 100.f],
                [NSString stringWithFormat:@"%.1f 倍", tlr_scale_heal_percent / 100.f],
                [NSString stringWithFormat:@"%d 倍", tlr_scale_skill_multiplier],
                @"A 获得", tlr_guild_tracking_enabled ? @"显示" : @"隐藏",
            };
            for (unsigned i = 0; i < TLR_SCALE_ROW_COUNT; i++) {
                if (i==tlr_scale_menu_row) {
                    tlr_scale_menu_rect(835,326+58*i,930,52,.08f,.24f,.30f,.85f);
                }
                tlr_frame_line(f,895,338+58*i,1,TLR_WHITE,titles[i]);
                tlr_frame_line(f,1500,338+58*i,1,TLR_AQUA,values[i]);
            }
            BOOL guild_selected = tlr_scale_menu_row == TLR_SCALE_GUILD_ROW;
            tlr_frame_line(f,850,680,.72f,TLR_GRAY,guild_selected ? @"控制野外公会任务面板和稀有怪的公会任务标记。" :
                (tlr_scale_money_result ?: @"血量、伤害 0.1～10.0 倍    恢复量 1～100 倍"));
            tlr_frame_line(f,850,714,.72f,TLR_WHITE,guild_selected ? @"十字键 / 左摇杆 上下选择，左右切换    A 切换" :
                @"十字键 / 左摇杆 上下选择，左右调整    LB / RB 大幅调整");
            tlr_frame_line(f,850,748,.72f,TLR_GRAY,guild_selected ? @"B 返回并保存" :
                @"B 返回并保存    X 恢复1倍    血量倍率在下次进入战斗时生效");
            if (!guild_selected)
                tlr_frame_line(f,850,782,.66f,TLR_GRAY,@"技能经验倍率为 1 倍或 2 倍，作用于之后获得的经验。");
        }
    }
    f->show = tlr_bestiary_open ? 6 : 4;
    f->revision++;
    return (uintptr_t)f;
}
