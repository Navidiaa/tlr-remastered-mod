// Selected item lookup and a modal drawn by the game's FCanvas painter.

static TlrNativeFrame tlr_item_sources_frame;
static uintptr_t tlr_item_sources_owner;
static uint64_t tlr_item_sources_seen, tlr_item_sources_buttons;
static uint32_t tlr_item_sources_key;
static BOOL tlr_item_sources_closing;
static NSUInteger tlr_item_sources_page, tlr_item_sources_selected;
static NSDictionary *tlr_item_sources_maps;
static TlrNativeRect tlr_item_sources_map_tiles[4096];
static NSDictionary *tlr_item_sources_entry;
static NSArray *tlr_item_sources_rows;

static NSString *tlr_material_receipt;
static uint64_t tlr_material_receipt_until;
static void tlr_material_add_with_receipt(NSDictionary *updates) {
    if (!updates.count) return;
    tlr_material_update(updates,nil);
    NSMutableArray *parts = [NSMutableArray array];
    for (NSString *key in [updates.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        NSString *name = tlr_item_catalog()[@"items"][key][@"name"];
        if (!name) continue;
        NSDictionary *goals = updates[key];
        for (NSString *source in goals) {
            NSString *format = [source hasPrefix:tlr_material_member_prefix] ? @"%@ \u9700 %@" : @"%@ +%@";
            [parts addObject:[NSString stringWithFormat:format,name,goals[source]]];
        }
    }
    if (!parts.count) return;
    tlr_material_receipt = [parts componentsJoinedByString:@"、"];
    tlr_material_receipt_until = now_ns() + UINT64_C(2600000000);
}
static void tlr_material_draw_receipt(TlrNativeFrame *f) {
    if (!tlr_material_receipt || now_ns() >= tlr_material_receipt_until) return;
    tlr_item_sources_frame.rects[f->rect_count++] = (TlrNativeRect){640,875,1170,75,{.035f,.055f,.10f,.96f}};
    tlr_frame_line(f,665,881,.68f,TLR_GOLD,@"已添加到素材追踪");
    tlr_frame_line(f,665,914,.61f,TLR_WHITE,tlr_material_receipt);
}
static BOOL tlr_item_sources_context(void) {
    if (!tlr_equip_panel || now_ns() - tlr_equip_seen > UINT64_C(200000000)) return NO;
    unsigned char panel[0x320];
    if (!tlr_rare_read(tlr_equip_panel, panel, sizeof(panel))) return NO;
    return panel[0x2a8] == 4 && panel[0x2a9] == 4;
}

// Unit Info has its own eight-byte {item key, amount} rows, not the
// shop's generic 64-byte item rows. +0x324 is the native live cursor.
static BOOL tlr_item_sources_capture(void) {
    unsigned char panel[0x418]; uint32_t key;
    if (!tlr_item_sources_context() ||
        !tlr_rare_read(tlr_equip_panel,panel,sizeof(panel))) return NO;
    int row=tlr_i32(panel+0x324), count=tlr_i32(panel+0x3d8);
    uintptr_t array=(uintptr_t)tlr_pointer(panel+0x3d0);
    if (!array || row<0 || row>=count || count>8 ||
        !tlr_rare_read(array+(size_t)row*8,&key,4) || key!=(uint32_t)tlr_i32(panel+0x3f4)) return NO;
    uint32_t table=key>>16;
    if (table!=0x7f && table!=0x88 && table!=0x89 && table!=0x8a && table!=0x8b) return NO;
    if (tlr_item_sources_owner!=tlr_equip_panel || tlr_item_sources_key!=key)
        LOG("TLR ItemSources: cursor owner=%p row=%d key=%08x",(void *)tlr_equip_panel,row,key);
    tlr_item_sources_owner=tlr_equip_panel;
    tlr_item_sources_key=key;
    tlr_item_sources_seen=now_ns();
    return YES;
}

static void tlr_item_sources_close(void) {
    tlr_item_sources_open = tlr_item_sources_closing = NO;
    tlr_item_sources_rows = nil;
    tlr_item_sources_entry = nil;
    dm_input_hold(tlr_material_menu);
    LOG("TLR ItemSources: closed");
}

static void tlr_item_sources_begin(uint32_t key, uint64_t buttons) {
    tlr_item_sources_key = key;
    tlr_item_sources_buttons = buttons;
    @autoreleasepool {
        NSDictionary *index=tlr_item_catalog()[@"items"];
        tlr_item_sources_maps=tlr_item_catalog()[@"maps"];
        tlr_item_sources_entry = index[[@(tlr_item_sources_key) stringValue]];
        tlr_item_sources_rows = tlr_item_sources_entry[@"rows"] ?: @[];
        tlr_item_sources_page = tlr_item_sources_selected = 0;
        tlr_item_sources_open = YES;
        tlr_item_sources_closing = NO;
        dm_input_hold(1);
        LOG("TLR ItemSources: opened key=%08x name=%s rows=%lu", tlr_item_sources_key,
            [tlr_item_sources_entry[@"name"] UTF8String] ?: "unknown", (unsigned long)tlr_item_sources_rows.count);
    }
}

static NSString *tlr_item_sources_short(NSString *s, NSUInteger limit) {
    return s.length > limit ? [[s substringToIndex:limit-1] stringByAppendingString:@"\u2026"] : s;
}

static void tlr_item_sources_rect(float x, float y, float w, float h, float alpha) {
    TlrNativeFrame *f = &tlr_item_sources_frame;
    if (f->rect_count < TLR_NATIVE_RECTS)
        f->rects[f->rect_count++] = (TlrNativeRect){x,y,w,h,{.035f,.055f,.10f,alpha}};
}

// Native 26786E0/2678AB0 allocate held items between the two upgrade
// requests. Their signed quantities are deficits, including surplus negatives.
// Therefore held + both matching deficits reconstructs the live target total.
static int tlr_item_need_total(const uint8_t *unit, uint32_t key, int held) {
    if (held<0 || held>100) return -1;
    int remaining;
    if (!tlr_material_member_remaining(unit, key, &remaining)) return -1;
    int total = held + remaining;
    return total>0 && total<=510 ? total : -1;
}

static BOOL tlr_item_need_preview(void) {
    unsigned char panel[0x320];uint8_t command;
    if (!tlr_equip_panel || now_ns()-tlr_equip_seen>UINT64_C(200000000) ||
        !tlr_rare_read(tlr_equip_panel,panel,sizeof(panel)) || panel[0x2a8] || panel[0x2a9]) return NO;
    int row=tlr_i32(panel+0x2f4),count=tlr_i32(panel+0x2b8);
    uintptr_t commands=(uintptr_t)tlr_pointer(panel+0x2b0);
    return row>=0 && row<count && count<=8 && commands &&
        tlr_rare_read(commands+row,&command,1) && command==3;
}

static void tlr_item_need_lines(TlrNativeFrame *f, uint64_t add) {
    unsigned char panel[0x418];
    if (!tlr_rare_read(tlr_equip_panel,panel,sizeof(panel))) return;
    int slot=-1,id=-1,units=tlr_i32(panel+0x300),count=tlr_i32(panel+0x3d8);
    uintptr_t indices=(uintptr_t)tlr_pointer(panel+0x2f8),items=(uintptr_t)tlr_pointer(panel+0x3d0);
    if (!indices || !items || count<1 || count>8 || units<1 || units>404 ||
        !tlr_rare_read(f->main_base+0x742befc,&slot,4) || slot<0 || slot>=units ||
        !tlr_rare_read(indices+4*slot,&id,4)) return;
    const uint8_t *manager=tlr_skill_manager((const uint8_t *)f->main_base);
    const uint8_t *unit=manager ? tlr_row(tlr_table(manager,0xf5),id,0x210) : NULL;
    if (!unit) return;
    unsigned char rows[64];
    if (!tlr_rare_read(items,rows,count*8)) return;
    NSMutableDictionary *updates = add ? [NSMutableDictionary dictionary] : nil;
    NSString *member = add ? [tlr_material_member_prefix stringByAppendingFormat:@"%d",id] : nil;
    for (int i=0;i<count;i++) {
        uint32_t key=(uint32_t)tlr_i32(rows+i*8);int held=tlr_i32(rows+i*8+4);
        if (add) held=tlr_material_member_held(unit,key);
        int total=tlr_item_need_total(unit,key,held);
        if (add) {
            if (add == DM_BTN_ZL || i == tlr_i32(panel+0x324)) {
                NSString *item = [@(key) stringValue];
                if (total > 0) {
                    updates[item] = @{member:@(total)};
                } else {
                    int previous = [updates[item][tlr_material_public_source] intValue];
                    updates[item] = @{tlr_material_public_source:@(previous+1)};
                }
            }
            continue;
        }
        if (total<0) continue; // Retained leftovers have no current request.
        tlr_frame_line(f,1710,267+48.4f*i,.85f,TLR_GOLD,[NSString stringWithFormat:@"/ %d",total]);
    }
    if (updates.count) tlr_material_add_with_receipt(updates);
}

static void tlr_item_sources_input(uint64_t *r) {
    if (tlr_item_sources_open || !tlr_item_sources_capture()) return;
    uint64_t buttons;
    int32_t axes[4];
    dm_input_peek(&buttons,axes);
    uint64_t pressed = buttons & ~tlr_item_sources_buttons;
    tlr_item_sources_buttons = buttons;
    if (pressed & DM_BTN_Y) tlr_item_sources_begin(tlr_item_sources_key,buttons);
    else if (pressed & (DM_BTN_ZL|DM_BTN_ZR)) {
        if (tlr_item_sources_frame.main_base)
            tlr_item_need_lines(&tlr_item_sources_frame, pressed & DM_BTN_ZL ? DM_BTN_ZL : DM_BTN_ZR);
    }
}
// Both smith list controllers store their live sorted 64-byte rows at +2b8.
// +18 identifies the D6 work row and +1c holds its result item key.
static uint64_t tlr_recipe_buttons, tlr_recipe_seen;
static void tlr_recipe_input(uint64_t *registers, int param) {
    uintptr_t panel = registers[19];
    int row, count;
    uint64_t buttons;
    int32_t axes[4];
    dm_input_peek(&buttons,axes);
    uint64_t pressed = buttons & ~tlr_recipe_buttons;
    tlr_recipe_buttons = buttons;
    tlr_recipe_seen = now_ns();
    if (!(pressed & DM_BTN_ZR)) return;
    uintptr_t list = tlr_rare_ptr(panel+0x2b8);
    uint8_t selected[64], recipe[52];
    if (!list || !tlr_rare_read(panel+0x22c,&row,4) || !tlr_rare_read(panel+0x2c0,&count,4) ||
        row<0 || row>=count || count>256 || !tlr_rare_read(list+64*row,selected,sizeof(selected))) return;
    if (!tlr_item_sources_frame.main_base) return;
    const uint8_t *manager = tlr_skill_manager((const uint8_t *)tlr_item_sources_frame.main_base);
    TlrTable recipes;
    if (!manager || !tlr_rare_table((uintptr_t)manager,0xd6,52,&recipes) ||
        !tlr_rare_row(recipes,tlr_i32(selected+0x18),recipe) || tlr_i32(recipe)!=tlr_i32(selected+0x1c)) return;
    NSString *source = [tlr_material_recipe_prefix stringByAppendingFormat:@"%d",tlr_i32(selected+0x18)];
    NSMutableDictionary *updates = [NSMutableDictionary dictionary];
    for (int i=0;i<4;i++) {
        int key = tlr_i32(recipe+16+8*i), qty = recipe[20+8*i];
        if (key<=0 || !qty) continue;
        NSString *item = [@(key) stringValue];
        int previous = [updates[item][source] intValue];
        updates[item] = @{source:@(previous+qty)};
    }
    tlr_material_add_with_receipt(updates);
    LOG("TLR Materials: recipe row=%d result=%08x requirements=%s",row,tlr_i32(recipe),updates.description.UTF8String);
}
static uintptr_t tlr_item_sources_tick(void) {
    TlrNativeFrame *f = &tlr_item_sources_frame;
    f->show = f->count = f->rect_count = f->map_rect_count = 0;
    if (tlr_recipe_seen && now_ns()-tlr_recipe_seen < UINT64_C(120000000)) {
        if (!f->main_base) for (int i=0;i<g_nmod;i++)
            if (!strcmp(g_mod[i].name,"main")) { f->main_base=(uintptr_t)g_mod[i].base; break; }
        tlr_frame_line(f,1240,650,.65f,TLR_GOLD,@"ZR 追踪配方素材");
        tlr_material_draw_receipt(f);
        f->show=6;
        return (uintptr_t)f;
    }
    tlr_recipe_buttons = 0;
    BOOL context = tlr_item_sources_context();
    BOOL preview = !tlr_item_sources_open && tlr_item_need_preview();
    if (!context && !preview && !(tlr_material_menu && tlr_item_sources_open)) {
        if (tlr_item_sources_open) tlr_item_sources_close();
        tlr_item_sources_buttons = 0;
        return 0;
    }
    if (!f->main_base) for (int i=0; i<g_nmod; i++)
        if (!strcmp(g_mod[i].name,"main")) { f->main_base=(uintptr_t)g_mod[i].base; break; }
    if (!f->main_base) return 0;
    if (!tlr_item_sources_open) {
        tlr_item_need_lines(f,0);
        if (context && now_ns() - tlr_item_sources_seen <= UINT64_C(200000000)) tlr_frame_line(f,1000,170,.62f,TLR_GOLD,@"Y 查询来源   ZR 追踪当前   ZL 追踪全部");
        tlr_material_draw_receipt(f);
        f->show = f->rect_count ? 6 : 4;
        return (uintptr_t)f;
    }
    uint64_t buttons; int32_t axes[4];
    dm_input_peek(&buttons,axes);
    if (axes[0] < -16000) buttons |= DM_BTN_LEFT;
    if (axes[0] > 16000) buttons |= DM_BTN_RIGHT;
    if (axes[1] > 16000) buttons |= DM_BTN_UP;
    if (axes[1] < -16000) buttons |= DM_BTN_DOWN;
    uint64_t pressed = buttons & ~tlr_item_sources_buttons;
    tlr_item_sources_buttons = buttons;
    if (pressed & DM_BTN_B) tlr_item_sources_closing = YES;
    if (tlr_item_sources_closing && !(buttons & DM_BTN_B)) {
        tlr_item_sources_close(); return 0;
    }
    NSUInteger count=tlr_item_sources_rows.count;
    NSUInteger pages=MAX(1,(count+4)/5), old_page=tlr_item_sources_page;
    if ((pressed & DM_BTN_DOWN) && tlr_item_sources_selected+1<count) tlr_item_sources_selected++;
    if ((pressed & DM_BTN_UP) && tlr_item_sources_selected) tlr_item_sources_selected--;
    if ((pressed & (DM_BTN_RIGHT|DM_BTN_R)) && tlr_item_sources_selected+5<count) tlr_item_sources_selected+=5;
    else if ((pressed & (DM_BTN_RIGHT|DM_BTN_R)) && tlr_item_sources_selected/5+1<pages) tlr_item_sources_selected=count-1;
    if ((pressed & (DM_BTN_LEFT|DM_BTN_L)) && tlr_item_sources_selected>=5) tlr_item_sources_selected-=5;
    if ((pressed & DM_BTN_X) && !tlr_item_sources_closing && count) {
        NSArray *row=tlr_item_sources_rows[tlr_item_sources_selected];
        if (row.count>6 && [row[6] length]) tlr_tracking_add(row[6]);
    }
    tlr_item_sources_page=tlr_item_sources_selected/5;
    if (old_page!=tlr_item_sources_page) LOG("TLR ItemSources: page=%lu/%lu",(unsigned long)tlr_item_sources_page+1,(unsigned long)pages);
    tlr_item_sources_rect(640,210,1210,720,.97f);
    tlr_item_sources_rect(640,210,1210,3,1);
    tlr_frame_line(f,680,235,.92f,TLR_GOLD,@"\u9053\u5177\u6765\u6e90");
    NSString *name=tlr_item_sources_entry[@"name"] ?: @"\u5f53\u524d\u9053\u5177";
    tlr_frame_line(f,680,280,.95f,TLR_AQUA,name);
    if (!count) tlr_frame_line(f,680,365,.8f,TLR_WHITE,@"\u6682\u65e0\u5df2\u89e3\u6790\u6765\u6e90");
    for (NSUInteger i=0;i<5;i++) {
        NSUInteger index=tlr_item_sources_page*5+i;
        if (index>=count) break;
        NSArray *row=tlr_item_sources_rows[index];float y=345+96*i;
        BOOL selected=index==tlr_item_sources_selected;
        tlr_frame_line(f,660,y,.62f,TLR_GOLD,selected ? @">" : @"");
        tlr_frame_line(f,680,y,.63f,selected ? TLR_GOLD : TLR_GRAY,row[0]);
        TlrInk name_ink = row.count > 7 && [row[7] boolValue] ? TLR_PURPLE : TLR_AQUA;
        tlr_frame_line(f,810,y,.68f,name_ink,tlr_item_sources_short(row[1],21));
        tlr_frame_line(f,680,y+29,.62f,TLR_WHITE,tlr_item_sources_short(row[2],26));
        if ([row[3] length]) tlr_frame_line(f,680,y+53,.55f,TLR_GRAY,tlr_item_sources_short(row[3],29));
    }
    f->map_rect_count=0;f->map_rects=(uintptr_t)tlr_item_sources_map_tiles;
    if (count) {
        NSArray *row=tlr_item_sources_rows[tlr_item_sources_selected];
        NSDictionary *map=tlr_item_sources_maps[row[4]];
        if (map) {
            float w=[map[@"w"] floatValue],h=[map[@"h"] floatValue];
            float scale=fminf(540/w,470/h), x=1250+(540-w*scale)/2,y=365+(470-h*scale)/2;
            tlr_frame_line(f,1250,328,.62f,TLR_GOLD,tlr_item_sources_short(map[@"name"],28));
            for (NSArray *run in map[@"runs"]) {
                if (f->map_rect_count>=3800) break;
                float k=[run[4] floatValue]/4;
                tlr_item_sources_map_tiles[f->map_rect_count++]=(TlrNativeRect){x+[run[0] floatValue]*scale,y+[run[1] floatValue]*scale,[run[2] floatValue]*scale,[run[3] floatValue]*scale,{.04f*k,.55f*k,.64f*k,1}};
            }
            BOOL dig=[row[0] isEqualToString:@"\u6316\u6398\u91c7\u96c6"];
            for (NSArray *point in row[5]) {
                if (f->map_rect_count+2>=4096) break;
                float px=x+[point[0] floatValue]*w*scale,py=y+[point[1] floatValue]*h*scale;
                tlr_item_sources_map_tiles[f->map_rect_count++]=(TlrNativeRect){px-6,py-6,12,12,{0,0,0,1}};
                tlr_item_sources_map_tiles[f->map_rect_count++]=(TlrNativeRect){px-4,py-4,8,8,{1,dig?.78f:.20f,dig?.15f:.25f,1}};
            }
            tlr_frame_line(f,1250,850,.57f,TLR_WHITE,[NSString stringWithFormat:@"%@\uff1a%lu\u5904",dig ? @"\u9ec4\u8272 / \u6316\u6398\u70b9" : @"\u7ea2\u8272 / \u602a\u7269\u5237\u65b0\u70b9",(unsigned long)[row[5] count]]);
            tlr_frame_line(f,1250,875,.52f,TLR_GRAY,@"\u914d\u7f6e\u4f4d\u7f6e\uff1b\u4e0d\u4ee3\u8868\u672c\u6b21\u5df2\u5237\u65b0");
        } else tlr_frame_line(f,1280,500,.7f,TLR_GRAY,@"\u6b64\u6765\u6e90\u5c1a\u65e0\u53ef\u9760\u5730\u56fe\u70b9\u4f4d");
    }
    if (count) {
        NSArray *row=tlr_item_sources_rows[tlr_item_sources_selected];
        if (row.count>6 && [row[6] length]) tlr_frame_line(f,680,850,.6f,TLR_AQUA,
            tlr_tracking_contains(row[6]) ? @"\u5df2\u8ffd\u8e2a" : @"X \u8ffd\u8e2a\u602a\u7269");
    }
    tlr_frame_line(f,680,880,.59f,TLR_WHITE,@"\u4e0a\u4e0b\u9009\u62e9\u6765\u6e90   L / R \u7ffb\u9875   B \u5173\u95ed");
    tlr_frame_line(f,1120,880,.59f,TLR_GOLD,[NSString stringWithFormat:@"%lu/%lu",(unsigned long)tlr_item_sources_page+1,(unsigned long)pages]);
    f->show=6;f->revision++;
    return (uintptr_t)f;
}
