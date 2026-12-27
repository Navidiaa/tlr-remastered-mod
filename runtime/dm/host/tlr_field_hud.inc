static float tlr_field_hud_text_units(NSString *text) {
    float units = 0;
    for (NSUInteger i = 0; i < text.length; i++)
        units += [text characterAtIndex:i] < 128 ? .56f : 1.f;
    return units;
}

static NSArray *tlr_field_hud_item_segment(NSString *item, NSDictionary *items) {
    NSArray *details = items[item];
    return @[details[0], @([details[1] intValue] <= 2 ? TLR_PURPLE : TLR_GOLD)];
}

static void tlr_field_hud_append_map(NSMutableArray *segments, NSString *map, NSDictionary *snapshot) {
    if ([map isEqual:snapshot[@"scene"]]) return;
    NSString *label = snapshot[@"hudMaps"][map] ?: tlr_tracking_map_name(map);
    [segments addObject:@[[NSString stringWithFormat:@" 【%@】", label], @(TLR_GRAY)]];
}

static NSArray *tlr_field_hud_rare_text(NSDictionary *snapshot, NSDictionary *items, NSMutableIndexSet *defeated_rows) {
    NSMutableArray *lines = [NSMutableArray array];
    for (NSDictionary *row in snapshot[@"hudRares"]) {
        NSInteger status = [row[@"status"] integerValue];
        TlrInk ink = status == TLR_FIELD_RARE_DEFEATED ? TLR_GRAY :
            status == TLR_FIELD_RARE_SPAWNED ? TLR_GREEN : TLR_WHITE;
        NSMutableArray *segments = [NSMutableArray array];
        if ([row[@"once"] boolValue]) [segments addObject:@[@"! ", @(ink == TLR_GRAY ? TLR_GRAY : TLR_GOLD)]];
        NSString *name = row[@"name"];
        if ([row[@"guildTarget"] boolValue]) name = [name stringByAppendingString:@"*"];
        if ([row[@"guildLockedTarget"] boolValue]) name = [name stringByAppendingString:@"#"];
        [segments addObject:@[name, @(ink)]];
        NSIndexSet *levels = row[@"levels"];
        if (levels.count) {
            NSString *level = levels.count == 1 ? [NSString stringWithFormat:@" Lv.%lu", (unsigned long)levels.firstIndex] :
                [NSString stringWithFormat:@" Lv.%lu-%lu", (unsigned long)levels.firstIndex, (unsigned long)levels.lastIndex];
            [segments addObject:@[level, @(ink)]];
        }
        NSArray *drops = [row[@"items"] array];
        if (drops.count) {
            [segments addObject:@[@"（", @(ink)]];
            for (NSUInteger i = 0; i < drops.count; i++) {
                if (i) [segments addObject:@[@"、", @(ink)]];
                [segments addObject:tlr_field_hud_item_segment(drops[i], items)];
            }
            [segments addObject:@[@"）", @(ink)]];
        }
        if (status == TLR_FIELD_RARE_DEFEATED) [defeated_rows addIndex:lines.count];
        tlr_field_hud_append_map(segments, row[@"map"], snapshot);
        [lines addObject:segments];
    }
    return lines;
}

static NSArray *tlr_field_hud_gather_text(NSDictionary *snapshot, NSDictionary *items) {
    NSMutableArray *lines = [NSMutableArray array];
    for (NSArray *row in snapshot[@"hudGathering"]) {
        NSMutableArray *segments = [NSMutableArray arrayWithObject:tlr_field_hud_item_segment(row[1], items)];
        tlr_field_hud_append_map(segments, row[0], snapshot);
        [lines addObject:segments];
    }
    return lines;
}

static NSArray *tlr_field_hud_guild_text(NSDictionary *snapshot) {
    NSMutableArray *lines = [NSMutableArray array];
    for (NSArray *row in snapshot[@"hudGuild"]) {
        NSString *map = snapshot[@"hudMaps"][row[0]] ?: tlr_tracking_map_name(row[0]);
        NSString *name = row[1];
        if ([row[4] boolValue]) name = [name stringByAppendingString:@"#"];
        [lines addObject:@[@[name, @([row[3] boolValue] ? TLR_GOLD : TLR_WHITE)],
                           @[[NSString stringWithFormat:@" [%@]", map], @(TLR_GRAY)],
                           @[[NSString stringWithFormat:@" x%@", row[2]], @(TLR_WHITE)]]];
    }
    return lines;
}

static void tlr_field_hud_draw_panel(TlrNativeFrame *frame, NSArray *entries, NSString *title,
        unsigned max_rows, float bottom, NSIndexSet *defeated_rows) {
    if (!entries.count || !max_rows) return;
    const float left = 56, padding = 12, line_height = 23;
    NSUInteger columns = entries.count > max_rows ? 2 : 1;
    NSUInteger shown = MIN(entries.count, max_rows * columns);
    BOOL overflow = shown < entries.count;
    if (overflow) shown--;
    NSUInteger rows = MIN(max_rows, shown + overflow);
    float column_width = 132;
    for (NSArray *segments in entries) {
        float units = 0;
        for (NSArray *segment in segments) units += tlr_field_hud_text_units(segment[0]);
        column_width = MAX(column_width, 32.f * tlr_custom_text_scale(.62f) * units + 2 * padding);
    }
    column_width = MIN(column_width, 452.f);
    float width = columns * column_width;
    float top = bottom - (39 + rows * line_height);
    frame->rects[frame->rect_count++] = (TlrNativeRect){left,top,width,bottom-top,{.012f,.023f,.05f,.74f}};
    tlr_frame_line(frame,left+padding,top+6,.65f,TLR_GOLD,title);
    for (NSUInteger i = 0; i < shown + overflow; i++) {
        float start = left + padding + (i / rows) * column_width;
        float x = start;
        float y = top + 29 + (i % rows) * line_height;
        if (i == shown) {
            tlr_frame_line(frame,x,y,.58f,TLR_GRAY,
                [NSString stringWithFormat:@"另有 %lu 项", (unsigned long)(entries.count - shown)]);
            break;
        }
        NSArray *segments = entries[i];
        float units = 0;
        for (NSArray *segment in segments) units += tlr_field_hud_text_units(segment[0]);
        float scale = MIN(.62f, (column_width - 2 * padding) / (32 * MAX(units, 1.f)) + 2.f / 32.f);
        for (NSArray *segment in segments) {
            tlr_frame_line(frame,x,y,scale,[segment[1] intValue],segment[0]);
            x += 32.f * tlr_custom_text_scale(scale) * tlr_field_hud_text_units(segment[0]);
        }
        if ([defeated_rows containsIndex:i] && frame->rect_count < TLR_NATIVE_RECTS) {
            frame->rects[frame->rect_count++] = (TlrNativeRect){
                start, y + 19.f * scale, x - start, 1.6f, {.77f,.79f,.81f,.92f}
            };
        }
    }
}

static void tlr_field_hud_draw(TlrNativeFrame *frame, NSDictionary *snapshot) {
    NSDictionary *items = tlr_field_hud_catalog()[@"items"];
    NSMutableIndexSet *defeated_rows = [NSMutableIndexSet indexSet];
    NSArray *rares = tlr_field_hud_rare_text(snapshot, items, defeated_rows);
    NSArray *gathering = tlr_field_hud_gather_text(snapshot, items);
    NSArray *guild = tlr_field_hud_guild_text(snapshot);
    unsigned panels = (rares.count > 0) + (gathering.count > 0) + (guild.count > 0);
    unsigned guild_rows = (unsigned)MIN(5, guild.count);
    unsigned gather_rows = (unsigned)MIN(panels == 3 ? 4 : 6, gathering.count);
    unsigned rare_rows = (unsigned)MIN(rares.count, 20 - 2 * panels - gather_rows - guild_rows);
    const float bottom = 1018;
    tlr_field_hud_draw_panel(frame, rares, @"稀有怪", rare_rows, bottom, defeated_rows);
    float gather_bottom = bottom - (rare_rows ? 49 + rare_rows * 23 : 0);
    tlr_field_hud_draw_panel(frame, gathering, @"限量采集", gather_rows, gather_bottom, nil);
    float guild_bottom = gather_bottom - (gather_rows ? 49 + gather_rows * 23 : 0);
    tlr_field_hud_draw_panel(frame, guild, @"\u516c\u4f1a\u4efb\u52a1", guild_rows, guild_bottom, nil);
}
