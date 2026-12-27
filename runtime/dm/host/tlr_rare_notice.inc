// RareMap-style timed entry notice, drawn by the original game's FCanvas.
static BOOL tlr_guild_tracking_enabled = YES;
#include "tlr_rare_scan.inc"
static TlrNativeFrame tlr_rare_frame;
static NSDictionary *tlr_rare_latest;
static NSDictionary *tlr_rare_map_snapshot(void) { return tlr_rare_latest; }
static NSString *tlr_rare_scene, *tlr_rare_candidate;
static uint64_t tlr_rare_scene_revision;
static BOOL tlr_rare_announced;
static uint64_t tlr_rare_next_scan, tlr_rare_stable_since, tlr_rare_until;

static void tlr_rare_notice_format(NSDictionary *snapshot) {
    TlrNativeFrame *frame = &tlr_rare_frame;
    NSArray *rares = snapshot[@"rares"];
    frame->count = frame->rect_count = 0;
    BOOL aggregate = [snapshot[@"aggregate"] boolValue];
    NSString *title = aggregate ?
        (rares.count ? @"\u672c\u5730\u70b9\u5df2\u786e\u5b9a\u7684\u7a00\u6709\u602a\uff1a" : @"\u672c\u5730\u70b9\u672a\u53d1\u73b0\u5df2\u786e\u5b9a\u7684\u7a00\u6709\u602a") :
        (rares.count ? @"\u672c\u5730\u56fe\u5df2\u5237\u65b0\u7a00\u6709\u602a\uff1a" : @"\u672c\u5730\u56fe\u672a\u53d1\u73b0\u5df2\u5237\u65b0\u7684\u7a00\u6709\u602a");
    NSMutableArray *lines=[NSMutableArray array];
    for (NSDictionary *rare in rares) {
        NSString *line=[NSString stringWithFormat:@"%@\u3010%@\u3011%@",[rare[@"oneTime"] boolValue] ? @"! " : @"",
            tlr_tracking_map_name(rare[@"map"]),rare[@"name"] ?: @""];
        if ([rare[@"count"] intValue]>1) line=[line stringByAppendingFormat:@" (%@)",rare[@"count"]];
        [lines addObject:@{@"text":line,@"ink":@(TLR_PURPLE)}];
    }
    NSArray *targets=tlr_tracking_targets();NSDictionary *catalog=tlr_tracking_target_catalog();
    if (targets.count) {
        [lines addObject:@{@"text":@"\u8ffd\u8e2a\u76ee\u6807",@"ink":@(TLR_GOLD)}];
        NSSet *keys=[NSSet setWithArray:[targets valueForKey:@"key"]];NSUInteger matched=0;
        for (NSDictionary *result in snapshot[@"tracking"]) {
            if (![keys containsObject:result[@"target"]]) continue;
            NSDictionary *target=catalog[result[@"target"]];NSString *map=result[@"map"];
            map=tlr_tracking_map_name(map);
            NSString *name = target[@"name"], *item = target[@"itemName"];
            if (item) name = [name stringByAppendingFormat:@"\uff08%@\uff09",item];
            NSString *line=[NSString stringWithFormat:@"%@\u3010%@\u3011%@ x %@",
                [result[@"oneTime"] boolValue] ? @"! " : @"",map,name,result[@"count"]];
            [lines addObject:@{@"text":line,@"ink":@(TLR_AQUA)}];matched++;
        }
        if (![snapshot[@"tracking_scope_complete"] boolValue]) [lines addObject:@{@"text":@"\u90e8\u5206\u5b50\u5730\u56fe\u5237\u65b0\u72b6\u6001\u5c1a\u672a\u786e\u8ba4",@"ink":@(TLR_GRAY)}];
        else if (!matched) [lines addObject:@{@"text":@"\u672c\u5730\u70b9\u672a\u53d1\u73b0\u5df2\u5237\u65b0\u7684\u8ffd\u8e2a\u76ee\u6807",@"ink":@(TLR_GRAY)}];
    }
    NSUInteger shown=MIN(lines.count,90),columns=shown>20 ? 3 : shown>10 ? 2 : 1;
    NSUInteger rows=(shown+columns-1)/columns;
    float width=columns==1 ? 1280 : columns==2 ? 1560 : 1800,left=(1920-width)*.5f;
    float row_gap=rows ? MIN(36.f,720.f/rows) : 36,height=80+rows*row_gap;
    frame->rects[frame->rect_count++]=(TlrNativeRect){left,125,width,height,{.012f,.023f,.05f,.88f}};
    frame->rects[frame->rect_count++]=(TlrNativeRect){left,125,width,2,{.68f,.73f,.82f,.9f}};
    tlr_frame_line(frame,left+30,141,1.0f,TLR_GOLD,title);
    for (NSUInteger i=0;i<shown;i++) {
        NSString *line=lines[i][@"text"];float units=0;
        for (NSUInteger j=0;j<line.length;j++) units+=[line characterAtIndex:j]<128 ? .56f : 1;
        float column_width=width/columns,scale=MIN(MIN(1.f,row_gap/36.f),(column_width-70)/(30*MAX(units,1)));
        tlr_frame_line(frame,left+40+(i/MAX(rows,1))*column_width,185+row_gap*(i%MAX(rows,1)),scale,[lines[i][@"ink"] intValue],line);
    }
    frame->show = 6;
    frame->revision++;
    const char *capture = getenv("DM_TLR_RARE_CAPTURE");
    if (capture && *capture) dm_gfx_shot_at(12, capture);
    LOG("TLR RareMap: entry notice scene=%s enemies=%d rares=%lu aggregate=%d",
        [snapshot[@"scene"] UTF8String], [snapshot[@"has_enemies"] boolValue], (unsigned long)rares.count, aggregate);
    for (NSDictionary *rare in rares)
        LOG("TLR RareMap: %s / %s x%ld", [rare[@"map"] UTF8String], [rare[@"name"] UTF8String], (long)[rare[@"count"] integerValue]);
}

static uintptr_t tlr_rare_notice_tick(void) {
    TlrNativeFrame *frame = &tlr_rare_frame;
    if (!frame->main_base) for (int i = 0; i < g_nmod; i++)
        if (!strcmp(g_mod[i].name, "main")) { frame->main_base = (uintptr_t)g_mod[i].base; break; }
    uint64_t now = now_ns();
    static uint64_t load_epoch;
    uint64_t current_epoch=atomic_load(&tlr_tracking_load_epoch);
    if (current_epoch!=load_epoch) {load_epoch=current_epoch;tlr_rare_announced=NO;tlr_rare_candidate=nil;}
    if (frame->show && now >= tlr_rare_until) frame->show = 0;
    if (now >= tlr_rare_next_scan) {
        tlr_rare_next_scan = now + UINT64_C(250000000);
        @autoreleasepool {
            NSDictionary *snapshot = tlr_rare_snapshot((const uint8_t *)frame->main_base, false);
            NSString *scene = snapshot[@"scene"];
            if (scene.length && ![scene isEqualToString:tlr_rare_scene]) frame->show = 0;
            tlr_tracking_set_snapshot(snapshot);
            if (getenv("DM_TLR_TRACKING_PROBE")) {
                static NSString *prior;
                NSString *state=[NSString stringWithFormat:@"%@:%lu:%lu:%@",scene,(unsigned long)[snapshot[@"tracking"] count],(unsigned long)[snapshot[@"tracking_markers"] count],snapshot[@"tracking_scope_complete"]];
                if (![prior isEqual:state]) {
                    prior=state;LOG("TLR Tracking: scan %s targets=%lu matches=%lu markers=%lu scope=%d reason=%s",scene.UTF8String ?: "none",(unsigned long)tlr_tracking_targets().count,(unsigned long)[snapshot[@"tracking"] count],(unsigned long)[snapshot[@"tracking_markers"] count],[snapshot[@"tracking_scope_complete"] boolValue],[snapshot[@"scope_reason"] UTF8String] ?: "pending");
                    for (NSDictionary *result in snapshot[@"tracking"]) LOG("TLR Tracking: match %s map=%s points=%d",[result[@"target"] UTF8String],[result[@"map"] UTF8String],[result[@"count"] intValue]);
                }
            }
            // Navigation maps end a visit even without a field spawn scan.
            // Combat and loading can temporarily replace the scene name.
            BOOL entered_field = [snapshot[@"field_ready"] boolValue] &&
                [snapshot[@"markers_ready"] boolValue];
            BOOL entered_world_map = [scene isEqualToString:@"WLD_WRLD"];
            BOOL entered_city_map = [snapshot[@"city_map"] boolValue];
            if (scene.length && ![scene isEqualToString:tlr_rare_scene] &&
                (entered_field || entered_world_map || entered_city_map)) {
                tlr_rare_scene = [scene copy];
                ++tlr_rare_scene_revision;
                tlr_rare_latest = nil;
                tlr_rare_announced = NO;
                tlr_rare_candidate = nil;
                frame->show = 0;
                LOG("TLR RareMap: entry reset scene=%s reason=%s", [scene UTF8String],
                    entered_world_map ? "world map observed" :
                    entered_city_map ? "city map observed" : "field ready");
            }
            if (scene.length && ([snapshot[@"ready"] boolValue] || [snapshot[@"markers_ready"] boolValue]))
                tlr_rare_latest = snapshot;
            BOOL member_ready = entered_city_map || [snapshot[@"field_ready"] boolValue];
            uint64_t member_until = tlr_member_notice_tick(frame, member_ready ? scene : nil, entered_city_map, now);
            if (member_until) tlr_rare_until = member_until;
            if (!member_until && scene.length && !tlr_rare_announced && ([snapshot[@"ready"] boolValue] || (tlr_tracking_targets().count && [snapshot[@"aggregate"] boolValue] && [snapshot[@"field_ready"] boolValue]))) {
                NSString *fingerprint = [NSString stringWithFormat:@"%@:%@:%@", snapshot[@"has_enemies"],
                    snapshot[@"enemy_count"] ?: @0, @[snapshot[@"rares"] ?: @[],snapshot[@"tracking"] ?: @[]]];
                if (![fingerprint isEqualToString:tlr_rare_candidate]) {
                    tlr_rare_candidate = [fingerprint copy];
                    tlr_rare_stable_since = now;
                } else if (now - tlr_rare_stable_since >= UINT64_C(250000000)) {
                    if ([snapshot[@"has_enemies"] boolValue] || tlr_tracking_targets().count) {
                        tlr_rare_announced = YES;
                        tlr_rare_notice_format(snapshot);
                        tlr_rare_until = now + UINT64_C(6000000000);
                    }
                }
            }
        }
    }
    return frame->show || frame->allocated ? (uintptr_t)frame : 0;
}
