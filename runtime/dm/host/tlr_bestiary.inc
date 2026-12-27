// Rare-monster handbook. Identity is retained independently of order.
static NSArray *tlr_bestiary_entries;
static NSUInteger tlr_bestiary_row, tlr_bestiary_config, tlr_bestiary_tab, tlr_bestiary_scroll, tlr_bestiary_location, tlr_bestiary_condition_page;
static BOOL tlr_bestiary_by_area, tlr_bestiary_detail, tlr_bestiary_back, tlr_bestiary_current_map;
static NSString *tlr_bestiary_scene;
static uint64_t tlr_bestiary_buttons, tlr_bestiary_repeat, tlr_bestiary_repeat_at;
static TlrNativeRect tlr_bestiary_tiles[4096];

// Two short rasterized line segments use the native tile painter, avoiding a
// font dependency for the completion glyph. These remain in the regular tile
// buffer; map tiles and the shared frame ABI are unchanged.
static void tlr_bestiary_check(float x, float y) {
    for (unsigned i=0;i<7;i++)
        tlr_scale_menu_rect(x+i,y+i,3,3,.37f,.94f,.78f,1);
    for (unsigned i=0;i<16;i++)
        tlr_scale_menu_rect(x+6+i,y+6-i,3,3,.37f,.94f,.78f,1);
}

static NSArray *tlr_bestiary_catalog(void) {
    return tlr_bestiary_data()[@"entries"] ?: @[];
}

static NSString *tlr_bestiary_short(NSString *s, NSUInteger limit) {
    return s.length>limit ? [[s substringToIndex:limit-1] stringByAppendingString:@"\u2026"] : s;
}

// Fixed-width lines keep native clipping predictable, while every line remains
// reachable through the detail scrollbar / condition pages.
static NSArray *tlr_bestiary_wrap(NSArray *texts, NSUInteger width) {
    NSMutableArray *lines=[NSMutableArray array];
    for (NSString *text in texts) for (NSString *paragraph in [text componentsSeparatedByString:@"\n"]) {
        if (!paragraph.length) {[lines addObject:@""];continue;}
        for (NSUInteger offset=0;offset<paragraph.length;offset+=width)
            [lines addObject:[paragraph substringWithRange:NSMakeRange(offset,MIN(width,paragraph.length-offset))]];
    }
    return lines;
}

static NSSet *tlr_bestiary_scene_maps(NSString *scene) {
    if (!scene.length) return [NSSet set];
    NSString *owner=[scene componentsSeparatedByString:@"_"].firstObject;
    NSArray *maps=tlr_bestiary_data()[@"mapScopes"][owner];
    // Use the game's owner-level map list, including conditional submaps.
    // A shared city resource must use its own owner rather than the world map.
    return [maps containsObject:scene] ? [NSSet setWithArray:maps] : [NSSet setWithObject:scene];
}

static void tlr_bestiary_sort(void) {
    NSString *key=tlr_bestiary_row<tlr_bestiary_entries.count ? tlr_bestiary_entries[tlr_bestiary_row][@"key"] : nil;
    NSMutableArray *entries=[NSMutableArray array];
    NSSet *maps=tlr_bestiary_scene_maps(tlr_bestiary_scene);
    for (NSDictionary *entry in tlr_bestiary_catalog()) {
        BOOL matches=!tlr_bestiary_current_map;
        if (tlr_bestiary_scene.length) for (NSDictionary *config in entry[@"configs"])
            for (NSDictionary *location in config[@"locations"])
                if ([maps containsObject:location[@"logicalMap"]]) matches=YES;
        if (matches) [entries addObject:entry];
    }
    tlr_bestiary_entries=[entries sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b) {
        if (tlr_bestiary_by_area) {
            NSComparisonResult order=[a[@"areaOrder"] compare:b[@"areaOrder"]];
            if (order!=NSOrderedSame) return order;
        }
        NSComparisonResult order=[a[@"sortLevel"] compare:b[@"sortLevel"]];
        if (order!=NSOrderedSame) return order;
        return [a[@"key"] compare:b[@"key"]];
    }];
    tlr_bestiary_row=0;
    if (key) for (NSUInteger i=0;i<tlr_bestiary_entries.count;i++)
        if ([tlr_bestiary_entries[i][@"key"] isEqual:key]) {tlr_bestiary_row=i;break;}
}

static void tlr_bestiary_opened(void) {
    tlr_bestiary_open=YES;tlr_bestiary_detail=tlr_bestiary_back=tlr_bestiary_by_area=NO;
    tlr_bestiary_current_map=NO;
    // Opening the native main menu makes field_ready false. Retain the scene
    // confirmed on field entry, as the map markers already do while paused.
    tlr_bestiary_scene=[tlr_rare_scene copy];
    tlr_bestiary_entries=nil;tlr_bestiary_row=tlr_bestiary_repeat=tlr_bestiary_repeat_at=0;
    tlr_bestiary_sort();
    int32_t axes[4];dm_input_peek(&tlr_bestiary_buttons,axes);dm_input_hold(1);
    LOG("TLR Bestiary: opened count=%lu",(unsigned long)tlr_bestiary_entries.count);
}

static void tlr_bestiary_map(TlrNativeFrame *f, NSDictionary *location) {
    NSDictionary *map=tlr_item_catalog()[@"maps"][location[@"mapId"] ?: @""];
    NSArray *points=location[@"points"];
    if (!map || !points.count) {
        tlr_frame_line(f,1270,510,.75f,TLR_GRAY,@"\u5c1a\u65e0\u53ef\u9760\u5730\u56fe\u70b9\u4f4d");return;
    }
    float w=[map[@"w"] floatValue],h=[map[@"h"] floatValue];
    if (w<=0 || h<=0) return;
    float scale=fminf(540/w,420/h),x=1240+(540-w*scale)/2,y=410+(420-h*scale)/2;
    f->map_rects=(uintptr_t)tlr_bestiary_tiles;
    for (NSArray *run in map[@"runs"]) {
        if (f->map_rect_count>=3800) break;
        float k=[run[4] floatValue]/4;
        tlr_bestiary_tiles[f->map_rect_count++]=(TlrNativeRect){x+[run[0] floatValue]*scale,y+[run[1] floatValue]*scale,
            [run[2] floatValue]*scale,[run[3] floatValue]*scale,{.04f*k,.55f*k,.64f*k,1}};
    }
    for (NSArray *point in points) {
        if (f->map_rect_count+2>=4096) break;
        float px=x+[point[0] floatValue]*w*scale,py=y+[point[1] floatValue]*h*scale;
        tlr_bestiary_tiles[f->map_rect_count++]=(TlrNativeRect){px-6,py-6,12,12,{0,0,0,1}};
        tlr_bestiary_tiles[f->map_rect_count++]=(TlrNativeRect){px-4,py-4,8,8,{1,.2f,.25f,1}};
    }
    tlr_frame_line(f,1240,840,.6f,TLR_WHITE,[NSString stringWithFormat:@"\u7ea2\u8272\u5237\u65b0\u70b9\uff1a%lu\u5904",(unsigned long)points.count]);
}

static void tlr_bestiary_show(TlrNativeFrame *f) {
    uint64_t buttons;int32_t axes[4];dm_input_peek(&buttons,axes);
    if (axes[0]<-16000) buttons|=DM_BTN_LEFT;if (axes[0]>16000) buttons|=DM_BTN_RIGHT;
    if (axes[1]>16000) buttons|=DM_BTN_UP;if (axes[1]<-16000) buttons|=DM_BTN_DOWN;
    uint64_t pressed=buttons & ~tlr_bestiary_buttons;tlr_bestiary_buttons=buttons;
    uint64_t direction=buttons & (DM_BTN_UP|DM_BTN_DOWN|DM_BTN_LEFT|DM_BTN_RIGHT|DM_BTN_L|DM_BTN_R),now=now_ns();
    if (direction!=tlr_bestiary_repeat) {tlr_bestiary_repeat=direction;tlr_bestiary_repeat_at=now+UINT64_C(350000000);}
    else if (direction && now>=tlr_bestiary_repeat_at) {pressed|=direction;tlr_bestiary_repeat_at=now+UINT64_C(100000000);}
    if (pressed & DM_BTN_B) tlr_bestiary_back=YES;
    if (tlr_bestiary_back) {
        if (!(buttons & DM_BTN_B)) {
            tlr_bestiary_back=NO;
            if (tlr_bestiary_detail) {tlr_bestiary_detail=NO;LOG("TLR Bestiary: returned list row=%lu",(unsigned long)tlr_bestiary_row);}
            else {tlr_bestiary_open=NO;dm_input_hold(0);LOG("TLR Bestiary: closed");return;}
        }
        pressed=0;
    }
    if (!tlr_bestiary_detail) {
        if (pressed & DM_BTN_Y) {tlr_bestiary_by_area=!tlr_bestiary_by_area;tlr_bestiary_sort();LOG("TLR Bestiary: sort=%s row=%lu",tlr_bestiary_by_area?"area":"level",(unsigned long)tlr_bestiary_row);}
        if (pressed & DM_BTN_ZR) {tlr_bestiary_current_map=!tlr_bestiary_current_map;tlr_bestiary_sort();LOG("TLR Bestiary: current-map=%d scene=%s count=%lu",tlr_bestiary_current_map,tlr_bestiary_scene.UTF8String ?: "unknown",(unsigned long)tlr_bestiary_entries.count);}
    }
    NSUInteger count=tlr_bestiary_entries.count;
    tlr_scale_menu_rect(660,205,1180,745,.035f,.055f,.10f,.985f);
    tlr_scale_menu_rect(660,205,1180,3,.68f,.72f,.82f,1);
    tlr_frame_line(f,700,230,1.02f,TLR_GOLD,@"\u602a\u7269\u624b\u518c");
    if (!tlr_bestiary_detail) {
        tlr_frame_line(f,1040,242,.66f,TLR_AQUA,tlr_bestiary_by_area?@"\u6309\u5730\u533a\u6392\u5e8f":@"\u6309\u7b49\u7ea7\u6392\u5e8f");
        tlr_frame_line(f,1310,242,.62f,TLR_AQUA,tlr_bestiary_current_map?@"当前地图及子地图":@"全部地图");
        tlr_frame_line(f,1560,242,.62f,TLR_GRAY,[NSString stringWithFormat:@"\u5171%lu\u79cd",(unsigned long)count]);
        tlr_frame_line(f,710,910,.56f,TLR_WHITE,tlr_bestiary_current_map?@"ZR 显示全部地图  B 返回":@"ZR 只看当前地图及子地图  B 返回");
    }
    if (!count) {
        tlr_frame_line(f,720,400,.8f,TLR_GRAY,tlr_bestiary_current_map ?
            (tlr_bestiary_scene.length?@"当前地图及子地图暂无已知稀有怪":@"当前地图尚未确认") : @"\u6682\u65e0\u5df2\u89e3\u6790\u7a00\u6709\u602a\u6570\u636e");
        return;
    }
    if (!tlr_bestiary_detail) {
        if ((pressed & DM_BTN_UP) && tlr_bestiary_row) tlr_bestiary_row--;
        if ((pressed & DM_BTN_DOWN) && tlr_bestiary_row+1<count) tlr_bestiary_row++;
        if ((pressed & (DM_BTN_RIGHT|DM_BTN_R)) && tlr_bestiary_row/8+1<(count+7)/8) tlr_bestiary_row=MIN(tlr_bestiary_row+8,count-1);
        if ((pressed & (DM_BTN_LEFT|DM_BTN_L)) && tlr_bestiary_row>=8) tlr_bestiary_row-=8;
        if (pressed & DM_BTN_A) {
            tlr_bestiary_detail=YES;tlr_bestiary_config=tlr_bestiary_tab=tlr_bestiary_scroll=tlr_bestiary_location=tlr_bestiary_condition_page=0;
            LOG("TLR Bestiary: detail key=%s name=%s",[tlr_bestiary_entries[tlr_bestiary_row][@"key"] UTF8String],[tlr_bestiary_entries[tlr_bestiary_row][@"name"] UTF8String]);
        }
    }
    NSDictionary *entry=tlr_bestiary_entries[tlr_bestiary_row];
    NSString *key = entry[@"key"];
    if (pressed & DM_BTN_X) tlr_tracking_add(key);
    BOOL tracked = tlr_tracking_contains(key);
    tlr_frame_line(f,1530,915,.56f,tracked ? TLR_AQUA : TLR_WHITE,
        tracked ? @"\u5df2\u8ffd\u8e2a" : @"X \u6dfb\u52a0\u8ffd\u8e2a");
    if (!tlr_bestiary_detail) {
        tlr_frame_line(f,740,300,.65f,TLR_GRAY,@"\u5e8f\u53f7");
        tlr_frame_line(f,805,300,.65f,TLR_GRAY,@"\u7a00\u6709\u602a\u7269");
        tlr_frame_line(f,1190,300,.65f,TLR_GRAY,@"\u7b49\u7ea7");
        tlr_frame_line(f,1380,300,.65f,TLR_GRAY,@"\u5730\u533a");
        NSUInteger page=tlr_bestiary_row/8;
        for (NSUInteger i=0;i<8 && page*8+i<count;i++) {
            NSUInteger row=page*8+i;NSDictionary *item=tlr_bestiary_entries[row];float y=350+60*i;
            if (row==tlr_bestiary_row) tlr_scale_menu_rect(690,y-6,1110,51,.08f,.24f,.30f,.85f);
            if (tlr_bestiary_kills_contains(item)) tlr_bestiary_check(700,y+15);
            tlr_frame_line(f,740,y,.65f,TLR_GRAY,[NSString stringWithFormat:@"%lu",(unsigned long)row+1]);
            if ([item[@"hasOneTime"] boolValue]) tlr_frame_line(f,785,y,.72f,TLR_GOLD,@"!");
            tlr_frame_line(f,805,y,.72f,row==tlr_bestiary_row?TLR_GOLD:TLR_WHITE,tlr_bestiary_short(item[@"name"],16));
            tlr_frame_line(f,1190,y,.67f,TLR_AQUA,item[@"levelText"] ?: @"\u672a\u786e\u8ba4");
            tlr_frame_line(f,1380,y,.65f,TLR_GRAY,tlr_bestiary_short([item[@"areas"] componentsJoinedByString:@"\u3001"],18));
        }
        tlr_frame_line(f,710,835,.56f,TLR_GOLD,@"! \u542b\u4e00\u6b21\u6027\u5237\u65b0\u5730\u70b9\uff1b\u51fb\u8d25\u540e\u4e0d\u518d\u5237\u65b0\uff0c\u8be6\u89c1\u5237\u65b0\u9875");
        tlr_frame_line(f,710,870,.61f,TLR_WHITE,@"\u4e0a\u4e0b\u9009\u62e9  L/R\u7ffb\u9875  Y\u5207\u6362\u6392\u5e8f  A\u8be6\u60c5  B\u8fd4\u56de");
        tlr_frame_line(f,1650,870,.65f,TLR_GOLD,[NSString stringWithFormat:@"%lu/%lu",(unsigned long)page+1,(unsigned long)(count+7)/8]);
        return;
    }
    NSArray *configs=entry[@"configs"];
    if (!configs.count) return;
    if (pressed & (DM_BTN_ZL|DM_BTN_ZR)) {
        tlr_bestiary_config=(tlr_bestiary_config+configs.count+((pressed&DM_BTN_ZR)?1:-1))%configs.count;
        tlr_bestiary_scroll=tlr_bestiary_location=tlr_bestiary_condition_page=0;
        LOG("TLR Bestiary: config=%lu",(unsigned long)tlr_bestiary_config);
    }
    if (pressed & (DM_BTN_L|DM_BTN_R)) {
        tlr_bestiary_tab=(tlr_bestiary_tab+3+((pressed&DM_BTN_R)?1:-1))%3;
        tlr_bestiary_scroll=tlr_bestiary_location=tlr_bestiary_condition_page=0;
        LOG("TLR Bestiary: tab=%lu",(unsigned long)tlr_bestiary_tab);
    }
    NSDictionary *config=configs[tlr_bestiary_config];
    tlr_frame_line(f,960,235,.92f,TLR_AQUA,tlr_bestiary_short(entry[@"name"],24));
    tlr_frame_line(f,710,283,.62f,TLR_GRAY,tlr_bestiary_short([NSString stringWithFormat:@"%@  %lu/%lu",config[@"label"],(unsigned long)tlr_bestiary_config+1,(unsigned long)configs.count],53));
    NSArray *tabs=@[@"\u53c2\u6570",@"\u6389\u843d",@"\u5237\u65b0"];
    for (NSUInteger i=0;i<3;i++) tlr_frame_line(f,750+220*i,327,.8f,i==tlr_bestiary_tab?TLR_GOLD:TLR_GRAY,tabs[i]);
    if (tlr_bestiary_tab<2) {
        NSMutableArray *texts=[NSMutableArray array];
        if (!tlr_bestiary_tab) {
            [texts addObject:@"\u539f\u59cb\u914d\u7f6e\u53c2\u6570\uff08\u672a\u5957\u7528\u96be\u5ea6\u500d\u7387\uff09"];
            for (NSDictionary *stat in config[@"stats"]) [texts addObject:[NSString stringWithFormat:@"%@\uff1a%@",stat[@"label"],stat[@"value"]]];
        } else [texts addObjectsFromArray:config[@"drops"] ?: @[]];
        if (!texts.count) [texts addObject:@"\u6682\u65e0\u5df2\u89e3\u6790\u6389\u843d"];
        NSArray *lines=tlr_bestiary_wrap(texts,45);
        if ((pressed & DM_BTN_UP) && tlr_bestiary_scroll) tlr_bestiary_scroll--;
        if ((pressed & DM_BTN_DOWN) && tlr_bestiary_scroll+11<lines.count) tlr_bestiary_scroll++;
        tlr_bestiary_scroll=MIN(tlr_bestiary_scroll,lines.count>11?lines.count-11:0);
        for (NSUInteger i=0;i<11 && tlr_bestiary_scroll+i<lines.count;i++)
            tlr_frame_line(f,730,385+i*39,.72f,i?TLR_WHITE:TLR_AQUA,lines[tlr_bestiary_scroll+i]);
        tlr_frame_line(f,1640,835,.58f,TLR_GRAY,[NSString stringWithFormat:@"%lu/%lu",(unsigned long)MIN(lines.count,tlr_bestiary_scroll+11),(unsigned long)lines.count]);
    } else {
        NSArray *locations=config[@"locations"] ?: @[];
        if ((pressed & DM_BTN_UP) && tlr_bestiary_location) {tlr_bestiary_location--;tlr_bestiary_condition_page=0;}
        if ((pressed & DM_BTN_DOWN) && tlr_bestiary_location+1<locations.count) {tlr_bestiary_location++;tlr_bestiary_condition_page=0;}
        if (!locations.count) tlr_frame_line(f,740,440,.75f,TLR_GRAY,@"\u5237\u65b0\u5730\u70b9\u5c1a\u672a\u5b9a\u4f4d");
        else {
            NSDictionary *location=locations[tlr_bestiary_location];
            NSMutableArray *texts=[NSMutableArray arrayWithObjects:location[@"area"] ?: @"",location[@"map"] ?: @"",nil];
            [texts addObjectsFromArray:location[@"conditions"] ?: @[]];
            NSArray *lines=tlr_bestiary_wrap(texts,22);NSUInteger pages=MAX(1,(lines.count+10)/11);
            if ((pressed & DM_BTN_LEFT) && tlr_bestiary_condition_page) tlr_bestiary_condition_page--;
            if ((pressed & DM_BTN_RIGHT) && tlr_bestiary_condition_page+1<pages) tlr_bestiary_condition_page++;
            for (NSUInteger i=0;i<11 && tlr_bestiary_condition_page*11+i<lines.count;i++)
                tlr_frame_line(f,720,395+i*37,.65f,i<2?TLR_AQUA:TLR_WHITE,lines[tlr_bestiary_condition_page*11+i]);
            tlr_frame_line(f,720,825,.57f,TLR_GRAY,[NSString stringWithFormat:@"\u5730\u70b9%lu/%lu  \u6761\u4ef6%lu/%lu",(unsigned long)tlr_bestiary_location+1,(unsigned long)locations.count,(unsigned long)tlr_bestiary_condition_page+1,(unsigned long)pages]);
            tlr_bestiary_map(f,location);
        }
        tlr_frame_line(f,1220,875,.53f,TLR_GRAY,@"\u5019\u9009\u4f4d\u7f6e\uff1b\u4e0d\u4ee3\u8868\u672c\u8f6e\u5df2\u5237\u65b0");
    }
    tlr_frame_line(f,710,915,.56f,TLR_WHITE,tlr_bestiary_tab==2?
        @"\u4e0a\u4e0b\u6362\u5730\u70b9  \u5de6\u53f3\u7ffb\u6761\u4ef6  L/R\u6362\u9875  ZL/ZR\u6362\u914d\u7f6e  B\u5217\u8868":
        @"\u4e0a\u4e0b\u6eda\u52a8  L/R\u6362\u9875  ZL/ZR\u6362\u914d\u7f6e  B\u8fd4\u56de\u5217\u8868");
}
