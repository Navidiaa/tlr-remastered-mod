// Native list shares the main menu painter and Npad input modal.
static NSUInteger tlr_tracking_menu_row;
static NSUInteger tlr_material_detail_page;
static BOOL tlr_material_detail_open;
static uint64_t tlr_tracking_menu_buttons,tlr_tracking_menu_repeat,tlr_tracking_menu_repeat_at;
static BOOL tlr_tracking_menu_closing;
static BOOL tlr_tracking_menu_clear_armed;
static void tlr_tracking_menu_opened(void) {
    tlr_tracking_menu_open=YES;tlr_tracking_menu_closing=NO;tlr_tracking_menu_row=0;
    tlr_material_detail_open=NO;
    tlr_tracking_menu_clear_armed = NO;
    tlr_tracking_menu_repeat=tlr_tracking_menu_repeat_at=0;
    int32_t axes[4];dm_input_peek(&tlr_tracking_menu_buttons,axes);dm_input_hold(1);
    LOG("TLR Tracking: opened list targets=%lu",(unsigned long)tlr_tracking_targets().count);
}
static NSString *tlr_material_member_name(uintptr_t base, int id) {
    uintptr_t root = tlr_rare_ptr(tlr_rare_ptr(base + 0x6b66db0));
    uintptr_t link = tlr_rare_ptr(root + 0x28);
    uintptr_t manager = tlr_rare_ptr(link + 0x28);
    TlrTable units, characters, names;
    uint8_t unit[0x210], character[128], name[20];
    int textCount;
    if (manager && tlr_rare_table(manager, 0xf5, sizeof(unit), &units) &&
        tlr_rare_row(units, id, unit) &&
        tlr_rare_table(manager, 0x106, sizeof(character), &characters) &&
        tlr_rare_row(characters, tlr_s16(unit+4), character) &&
        tlr_rare_table(manager, 0x24, sizeof(name), &names) &&
        tlr_rare_row(names, tlr_s16(character), name) &&
        tlr_rare_read(link+0x40, &textCount, sizeof(textCount))) {
        NSString *label = tlr_rare_text(tlr_rare_ptr(link+0x38), textCount, tlr_i32(name));
        if (label.length) return label;
    }
    return [NSString stringWithFormat:@"\u961f\u5458 %d",id];
}

static NSString *tlr_material_ratio(NSNumber *held, NSNumber *goal) {
    return [NSString stringWithFormat:@"%@ / %@",held ?: @"\u2014",goal];
}

static void tlr_material_detail_show(TlrNativeFrame *f, NSString *item, NSDictionary *goals,
                                     NSDictionary *progress, uint64_t pressed) {
    tlr_scale_menu_rect(700,210,1110,700,.035f,.055f,.10f,.98f);
    tlr_scale_menu_rect(700,210,1110,3,.68f,.72f,.82f,1);
    NSDictionary *items = tlr_item_catalog()[@"items"];
    tlr_frame_line(f,750,235,.83f,TLR_GOLD,items[item][@"name"]);
    tlr_frame_line(f,750,295,.63f,TLR_WHITE,@"\u7528\u9014");
    tlr_frame_line(f,1460,295,.63f,TLR_WHITE,@"\u5df2\u6709 / \u9700\u6c42");
    if (progress[@"publicGoal"]) {
        tlr_frame_line(f,760,343,.66f,TLR_AQUA,@"\u516c\u5171\u5e93\u5b58\u5408\u8ba1");
        tlr_frame_line(f,1460,343,.66f,TLR_WHITE,tlr_material_ratio(progress[@"publicHeld"],progress[@"publicGoal"]));
    }

    NSArray *sources = [goals.allKeys sortedArrayUsingSelector:@selector(compare:)];
    if (sources.count == 1 && goals[tlr_material_public_source]) sources = @[];
    const NSUInteger pageSize = 10;
    NSUInteger pages = MAX(1,(sources.count+pageSize-1)/pageSize);
    tlr_material_detail_page = MIN(tlr_material_detail_page,pages-1);
    if ((pressed & (DM_BTN_RIGHT|DM_BTN_R)) && tlr_material_detail_page+1<pages) tlr_material_detail_page++;
    if ((pressed & (DM_BTN_LEFT|DM_BTN_L)) && tlr_material_detail_page) tlr_material_detail_page--;
    NSUInteger first = tlr_material_detail_page*pageSize;
    const uint8_t *manager = tlr_skill_manager((const uint8_t *)f->main_base);
    TlrTable recipes;
    BOOL haveRecipes = manager && tlr_rare_table((uintptr_t)manager, 0xd6, 52, &recipes);
    for (NSUInteger i=first; i<MIN(first+pageSize,sources.count); i++) {
        NSString *source = sources[i], *label, *quantity;
        int member = tlr_material_source_index(source, tlr_material_member_prefix, TLR_MATERIAL_UNIT_COUNT);
        if (member >= 0) {
            label = tlr_material_member_name(f->main_base, member);
            NSNumber *held = progress[@"members"][source];
            NSNumber *goal = progress[@"memberGoals"][source];
            quantity = goal ? tlr_material_ratio(held, goal) : held ? @"\u9700\u6c42\u5df2\u7ed3\u675f" : @"\u2014";
        } else {
            label = @"\u901a\u7528\u76ee\u6807";
            if ([source isEqualToString:tlr_material_wiki_source]) label = @"\u56fe\u9274\u76ee\u6807";
            int recipe = tlr_material_source_index(source, tlr_material_recipe_prefix, TLR_MATERIAL_RECIPE_LIMIT);
            if (recipe >= 0) {
                uint8_t row[52];
                NSString *result = haveRecipes && tlr_rare_row(recipes, recipe, row)
                    ? items[[@(tlr_i32(row)) stringValue]][@"name"] : nil;
                label = [NSString stringWithFormat:@"\u914d\u65b9  %@",result ?: [@(recipe) stringValue]];
            }
            // Recipe quantities are contributions to the shared demand above.
            quantity = [NSString stringWithFormat:@"\u9700 %@",goals[source]];
        }
        float y=392+44*(i-first);
        tlr_frame_line(f,760,y,.63f,TLR_WHITE,label);
        tlr_frame_line(f,1460,y,.63f,TLR_WHITE,quantity);
    }
    tlr_frame_line(f,750,850,.56f,TLR_WHITE,@"L/R \u7ffb\u9875  A \u67e5\u8be2\u6765\u6e90  B \u8fd4\u56de");
    tlr_frame_line(f,1650,850,.56f,TLR_GOLD,[NSString stringWithFormat:@"%lu/%lu",
        (unsigned long)(tlr_material_detail_page+1),(unsigned long)pages]);
}
static void tlr_tracking_menu_show(TlrNativeFrame *f) {
    uint64_t buttons;int32_t axes[4];dm_input_peek(&buttons,axes);
    if (axes[0]<-16000) buttons|=DM_BTN_LEFT;if (axes[0]>16000) buttons|=DM_BTN_RIGHT;
    if (axes[1]>16000) buttons|=DM_BTN_UP;if (axes[1]<-16000) buttons|=DM_BTN_DOWN;
    uint64_t pressed=buttons & ~tlr_tracking_menu_buttons;tlr_tracking_menu_buttons=buttons;
    uint64_t direction=buttons & (DM_BTN_UP|DM_BTN_DOWN|DM_BTN_LEFT|DM_BTN_RIGHT|DM_BTN_L|DM_BTN_R),now=now_ns();
    if (direction!=tlr_tracking_menu_repeat) {tlr_tracking_menu_repeat=direction;tlr_tracking_menu_repeat_at=now+UINT64_C(350000000);}
    else if (direction && now>=tlr_tracking_menu_repeat_at) {pressed|=direction;tlr_tracking_menu_repeat_at=now+UINT64_C(100000000);}
    if (pressed & DM_BTN_B) {
        if (tlr_material_detail_open) { tlr_material_detail_open=NO; pressed=0; }
        else tlr_tracking_menu_closing=YES;
    }
    if (tlr_tracking_menu_closing && !(buttons & DM_BTN_B)) {
        tlr_material_menu=tlr_tracking_menu_closing=tlr_tracking_menu_open=NO;dm_input_hold(0);LOG("TLR Tracking: closed list");return;
    }
    if (tlr_tracking_menu_closing) pressed=0;
    // Clear on release, unless L3 was used with a global chord or right-shoulder paging.
    const uint64_t clear_blockers = (tlr_quick_load_chord | tlr_return_title_chord | DM_BTN_R | tlr_position_face_buttons) &
        ~((uint64_t)DM_BTN_LS);
    if (pressed & DM_BTN_LS) tlr_tracking_menu_clear_armed = YES;
    if (tlr_tracking_menu_closing || tlr_material_detail_open ||
        (buttons & clear_blockers) || (pressed & DM_BTN_B))
        tlr_tracking_menu_clear_armed = NO;
    if (tlr_tracking_menu_clear_armed && !(buttons & DM_BTN_LS)) {
        tlr_tracking_menu_clear_armed = NO;
        tlr_tracking_clear(tlr_material_menu);
        tlr_tracking_menu_row = 0;
        pressed = 0;
    }
    NSDictionary *needs = tlr_material_menu ? tlr_material_snapshot() : nil;
    NSArray *targets = needs ? [needs.allKeys sortedArrayUsingSelector:@selector(compare:)] : tlr_tracking_targets();NSUInteger count=targets.count;
    if (count) tlr_tracking_menu_row=MIN(tlr_tracking_menu_row,count-1);else tlr_tracking_menu_row=0;
    if (needs && tlr_material_detail_open && count) {
        NSString *item = targets[tlr_tracking_menu_row];
        if (pressed & DM_BTN_A) tlr_item_sources_begin(item.intValue, buttons);
        else tlr_material_detail_show(f,item,needs[item],tlr_material_live_progress(f->main_base,needs)[item],pressed);
        return;
    }
    NSUInteger pageSize = needs ? 10 : 5;
    if ((pressed & DM_BTN_UP) && tlr_tracking_menu_row) tlr_tracking_menu_row--;
    if ((pressed & DM_BTN_DOWN) && tlr_tracking_menu_row+1<count) tlr_tracking_menu_row++;
    if ((pressed & (DM_BTN_RIGHT|DM_BTN_R)) && tlr_tracking_menu_row+pageSize<count) tlr_tracking_menu_row+=pageSize;
    else if ((pressed & (DM_BTN_RIGHT|DM_BTN_R)) && tlr_tracking_menu_row/pageSize+1<(count+pageSize-1)/pageSize) tlr_tracking_menu_row=count-1;
    if ((pressed & (DM_BTN_LEFT|DM_BTN_L)) && tlr_tracking_menu_row>=pageSize) tlr_tracking_menu_row-=pageSize;
    if (needs && count && (pressed & DM_BTN_Y)) {
        tlr_material_detail_open=YES;
        tlr_material_detail_page=0;
        NSString *item = targets[tlr_tracking_menu_row];
        tlr_material_detail_show(f,item,needs[item],tlr_material_live_progress(f->main_base,needs)[item],0);
        return;
    }
    if ((pressed & DM_BTN_X) && count) {
        if (needs) {
            tlr_material_update(@{},targets[tlr_tracking_menu_row]);
            needs = tlr_material_snapshot();
            targets = [needs.allKeys sortedArrayUsingSelector:@selector(compare:)];
        } else {
            tlr_tracking_remove(targets[tlr_tracking_menu_row][@"key"]);
            targets=tlr_tracking_targets();
        }
        count=targets.count;
        tlr_tracking_menu_row=count ? MIN(tlr_tracking_menu_row,count-1) : 0;
    }
    tlr_scale_menu_rect(700,210,1110,700,.035f,.055f,.10f,.98f);
    tlr_scale_menu_rect(700,210,1110,3,.68f,.72f,.82f,1);
    if (needs) {
        if (count && (pressed & DM_BTN_A)) {
            tlr_item_sources_begin([targets[tlr_tracking_menu_row] intValue], buttons);
            return;
        }
        tlr_frame_line(f,750,235,.83f,TLR_GOLD,@"素材追踪");
        tlr_frame_line(f,1460,290,.58f,TLR_GRAY,@"\u6536\u96c6\u8fdb\u5ea6");
        NSUInteger first = tlr_tracking_menu_row/pageSize*pageSize;
        NSDictionary *progress = tlr_material_live_progress(f->main_base, needs);
        if (!count) tlr_frame_line(f,760,410,.85f,TLR_GRAY,@"暂无追踪素材");
        for (NSUInteger i=first;i<MIN(first+pageSize,count);i++) {
            NSString *key = targets[i];
            float y=335+49*(i-first);
            if (i==tlr_tracking_menu_row) tlr_scale_menu_rect(735,y-5,1040,42,.08f,.24f,.30f,.8f);
            tlr_frame_line(f,760,y,.63f,TLR_AQUA,tlr_item_catalog()[@"items"][key][@"name"]);
            tlr_frame_line(f,1460,y,.63f,TLR_WHITE,tlr_material_progress_text(progress[key]));
        }
        tlr_frame_line(f,750,850,.56f,TLR_WHITE,@"\u4e0a\u4e0b\u9009\u62e9  L/R \u7ffb\u9875  A \u67e5\u8be2\u6765\u6e90  Y \u7528\u9014\u660e\u7ec6  X \u79fb\u9664  B \u8fd4\u56de");
        tlr_frame_line(f,1420,850,.56f,TLR_WHITE,@"L3 清除全部");
        tlr_frame_line(f,1650,850,.56f,TLR_GOLD,[NSString stringWithFormat:@"%lu/%lu",
            (unsigned long)(first/pageSize+1),(unsigned long)MAX(1,(count+pageSize-1)/pageSize)]);
        return;
    }
    tlr_frame_line(f,750,235,1.1f,TLR_GOLD,@"\u602a\u7269\u8ffd\u8e2a");
    tlr_frame_line(f,750,285,.65f,TLR_GRAY,@"\u8ffd\u8e2a\u53d8\u66f4\u968f\u6e38\u620f\u5b58\u6863\u4fdd\u5b58\uff1bX\u53d6\u6d88\u5f53\u524d\u76ee\u6807");
    NSUInteger page=tlr_tracking_menu_row/5;
    NSDictionary *snapshot=tlr_tracking_snapshot();
    if (!count) {
        tlr_frame_line(f,750,400,.9f,TLR_WHITE,@"\u6682\u65e0\u8ffd\u8e2a\u602a\u7269");
        tlr_frame_line(f,750,450,.7f,TLR_GRAY,@"\u5728\u602a\u7269\u624b\u518c\u6216\u9053\u5177\u6765\u6e90\u9009\u4e2d\u602a\u7269\uff0c\u6309 X \u6dfb\u52a0\u8ffd\u8e2a");
    }
    for (NSUInteger i=0;i<5 && page*5+i<count;i++) {
        NSUInteger row=page*5+i;NSDictionary *target=targets[row];float y=340+94*i;
        if (row==tlr_tracking_menu_row) tlr_scale_menu_rect(735,y-5,1040,86,.08f,.24f,.30f,.8f);
        NSString *name = target[@"name"];
        if (tlr_rare_once_target(target[@"configs"])) name = [@"! " stringByAppendingString:name];
        tlr_frame_line(f,760,y,.83f,TLR_AQUA,name);
        NSString *item = target[@"itemName"];
        tlr_frame_line(f,760,y+29,.65f,TLR_WHITE,item ? [NSString stringWithFormat:@"\u7d20\u6750\uff1a%@",item] :
            @"\u602a\u7269\u624b\u518c");
        NSMutableArray *places=[NSMutableArray array];
        for (NSDictionary *result in snapshot[@"tracking"]) if ([result[@"target"] isEqual:target[@"key"]])
            [places addObject:[NSString stringWithFormat:@"%@%@ x%@",[result[@"oneTime"] boolValue] ? @"! " : @"",
                tlr_tracking_map_name(result[@"map"]),result[@"count"]]];
        NSString *status=places.count ? [places componentsJoinedByString:@"\uff1b"] : [snapshot[@"tracking_scope_complete"] boolValue] ? @"\u672c\u5730\u70b9\u672a\u53d1\u73b0\u5df2\u5237\u65b0\u76ee\u6807" : @"\u5237\u65b0\u72b6\u6001\u5c1a\u672a\u786e\u8ba4";
        if (status.length>48) status=[[status substringToIndex:47] stringByAppendingString:@"\u2026"];
        tlr_frame_line(f,760,y+56,.57f,TLR_GRAY,status);
    }
    tlr_frame_line(f,750,850,.66f,TLR_WHITE,@"\u4e0a\u4e0b\u9009\u62e9  L/R\u7ffb\u9875  X\u53d6\u6d88\u8ffd\u8e2a  B\u8fd4\u56de");
    tlr_frame_line(f,1420,850,.66f,TLR_WHITE,@"L3 清除全部");
    tlr_frame_line(f,1650,850,.66f,TLR_GOLD,[NSString stringWithFormat:@"%lu/%lu",(unsigned long)page+1,(unsigned long)MAX(1,(count+4)/5)]);
}
