#import <Foundation/Foundation.h>
#include "tlr_class_route_game.h"
#include "tlr_field_hud_catalog.inc"

typedef enum { TLR_WHITE, TLR_GOLD, TLR_GRAY, TLR_PURPLE, TLR_GREEN } TlrInk;
static NSMutableArray *drawn;
static NSString *tlr_tracking_map_name(NSString *map) { return map; }
static void tlr_frame_line(TlrNativeFrame *frame, float x, float y, float scale, TlrInk ink, NSString *text) {
    assert(x >= 56 && x + 32 * tlr_custom_text_scale(scale) * text.length < 980);
    assert(y >= 530 && y < 1018 && scale > 0);
    [drawn addObject:@[text, @(ink), @(x), @(y)]];
    frame->count++;
}
#include "tlr_field_hud.inc"

static BOOL has_label(NSString *text, TlrInk color) {
    for (NSArray *label in drawn)
        if ([label[0] isEqual:text] && [label[1] intValue] == color) return YES;
    return NO;
}

int main(void) {
    @autoreleasepool {
        NSDictionary *catalog = tlr_field_hud_catalog();
        assert([catalog[@"items"] count] == 124);
        assert([catalog[@"rares"] count] && [catalog[@"gathering"] count]);
        for (NSArray *outputs in [catalog[@"drops"] allValues])
            for (NSString *item in outputs) assert(catalog[@"items"][item]);

        NSArray *placements = @[@[@"a", @"M", @"一次性怪物", @1, @17, @45],
                                @[@"a2", @"M", @"一次性怪物", @4, @17, @49],
                                @[@"b", @"M", @"未刷新怪物", @2, @(-1), @14],
                                @[@"c", @"N", @"子地图怪物", @3, @(-1), @25]];
        NSDictionary *drops = @{@"1":@[@"紫", @"金", @"金"], @"4":@[@"紫"]};
        NSSet *spawned = [NSSet setWithArray:@[@"a", @"c"]];
        NSDictionary *guildTypes = @{@"1": @12, @"4": @12, @"2": @14};
        NSDictionary *progress = @{@"kills":@{@12:@2}, @"items":@{@9044000:@3},
                                   @"lockedKills":@{@12:@7, @14:@8}, @"lockedItems":@{@9044000:@9}};
        uint8_t flags[256] = {0};
        NSArray *before = tlr_field_hud_rare_rows(placements, drops, spawned, flags, @"M", guildTypes, progress);
        assert(before.count == 3 && [before[0][@"name"] isEqual:@"一次性怪物"]);
        assert([before[0][@"items"] count] == 2 && [before[1][@"map"] isEqual:@"N"]);
        assert([before[2][@"status"] intValue] == TLR_FIELD_RARE_CANDIDATE);
        assert([before[0][@"levels"] firstIndex] == 45 && [before[0][@"levels"] count] == 1);
        flags[16] = 2;
        NSArray *after = tlr_field_hud_rare_rows(placements, drops, spawned, flags, @"M", guildTypes, progress);
        assert([after[0][@"map"] isEqual:@"N"] && [after[2][@"status"] intValue] == TLR_FIELD_RARE_DEFEATED);
        flags[16] = 0;
        assert([tlr_field_hud_rare_rows(placements, drops, spawned, flags, @"M", guildTypes, progress) isEqual:before]);

        NSMutableDictionary *points = [@{@[@"紫", @101]:[NSSet setWithArray:@[@"M", @"N"]],
                                          @[@"紫", @102]:[NSSet setWithObject:@"N"],
                                          @[@"金", @103]:[NSSet setWithObject:@"M"]} mutableCopy];
        NSArray *gather = tlr_field_hud_gather_rows(points, @"M");
        assert(gather.count == 3 && [gather[0][0] isEqual:@"M"]);
        [points removeObjectForKey:@[@"紫", @101]];
        gather = tlr_field_hud_gather_rows(points, @"M");
        assert((gather.count == 2 && [gather[1] isEqual:@[@"N", @"紫"]]));
        [points removeAllObjects];
        assert(!tlr_field_hud_gather_rows(points, @"M").count);

        NSDictionary *items = @{@"紫":@[@"紫色素材", @2], @"金":@[@"金色素材", @5]};
        NSArray *spots = @[@[@"M", @"M_MP0", @[@[@12, @"普通怪物"]], @[@"9044000"]],
                           @[@"N", @"N_MP0", @[], @[@"9044000"]],
                           @[@"Z", @"Z_MP0", @[@[@12, @"未开放地图"]], @[]]];
        NSDictionary *mounts = @{@"M":[NSSet setWithObject:@"M_MP0"], @"N":[NSSet setWithObject:@"N_MP0"]};
        NSArray *guild = tlr_field_hud_guild_rows(spots, progress, @{@"9044000":@"任务素材"}, @"M", mounts, nil);
        assert(guild.count == 6 && [guild[0][1] isEqual:@"普通怪物"] && [guild[2][0] isEqual:@"N"]);
        assert(![guild[2][4] boolValue] && [guild[3][4] boolValue] && [guild[3][2] intValue] == 7);
        assert(tlr_field_hud_guild_rows(spots, progress, @{@"9044000":@"任务素材"}, @"M", nil, nil).count == 4);
        NSDictionary *snapshot = @{@"scene":@"M", @"hudMaps":@{@"N":@"子地图"}, @"hudRares":after,
                                   @"hudGathering":@[@[@"N", @"紫"]], @"hudGuild":guild};
        drawn = [NSMutableArray array];
        TlrNativeFrame frame = {0};
        NSMutableIndexSet *defeatedRows = [NSMutableIndexSet indexSet];
        tlr_field_hud_draw_panel(&frame, tlr_field_hud_rare_text(snapshot, items, defeatedRows),
            @"稀有怪", 10, 1018, defeatedRows);
        assert(has_label(@"子地图怪物", TLR_GREEN) && has_label(@"未刷新怪物#", TLR_WHITE));
        assert(has_label(@"一次性怪物*#", TLR_GRAY) && [defeatedRows containsIndex:2]);
        assert(has_label(@" Lv.25", TLR_GREEN) && has_label(@" Lv.45-49", TLR_GRAY));
        assert(has_label(@"紫色素材", TLR_PURPLE) && has_label(@"金色素材", TLR_GOLD));
        tlr_field_hud_draw_panel(&frame, tlr_field_hud_gather_text(snapshot, items), @"限量采集", 6, 890, nil);
        assert(frame.rect_count == 3 && has_label(@" 【子地图】", TLR_GRAY));
        frame = (TlrNativeFrame){0};
        NSArray *realRares = tlr_field_hud_rare_rows(placements, catalog[@"drops"], spawned, NULL,
            @"M", guildTypes, progress);
        tlr_field_hud_draw(&frame, @{@"scene":@"M", @"hudRares":realRares, @"hudMaps":@{@"N":@"子地图"},
                                    @"hudGathering":@[@[@"N", @"9044000"]], @"hudGuild":guild});
        assert(has_label(@"公会任务", TLR_GOLD) && has_label(@" [子地图]", TLR_GRAY) &&
               has_label(@" x2", TLR_WHITE) && has_label(@" x3", TLR_WHITE));
        assert(has_label(@"普通怪物#", TLR_WHITE) && has_label(@"任务素材#", TLR_GOLD) &&
               has_label(@" x7", TLR_WHITE) && has_label(@" x9", TLR_WHITE));
        assert(frame.rect_count == 3 && frame.rects[2].y < frame.rects[1].y);
        frame = (TlrNativeFrame){0};
        tlr_field_hud_draw(&frame, @{@"scene":@"M"});
        assert(!frame.count && !frame.rect_count);
        puts("field HUD catalog, states, sorting, grouping, colors and layout OK");
    }
}
