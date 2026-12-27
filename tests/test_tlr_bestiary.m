#import <Foundation/Foundation.h>
#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include "tlr_class_route_game.h"
#include "dm_input.h"

// Only the host input and drawing boundary is mocked. The catalogue, ordering,
// modal state machine, pagination, wrapping and map conversion are production.
#define LOG(...) ((void)0)
typedef enum {TLR_WHITE,TLR_GOLD,TLR_AQUA,TLR_RED,TLR_GRAY} TlrInk;
static BOOL tlr_bestiary_open;
static NSString *tlr_rare_scene;
static uint64_t input_buttons,clock_ns;
static int32_t input_axes[4];
static int input_held,hold_calls,release_calls;
static TlrNativeFrame frame;
static NSUInteger checks,rendered_maps,rendered_configs;
static NSMutableArray *drawn_texts;
static NSMutableArray *drawn_numbers,*drawn_names,*drawn_check_anchors;
static NSUInteger drawn_check_boxes;
#define CHECK(test) do {checks++; if (!(test)) {fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#test);abort();}} while (0)

static uint64_t now_ns(void) {return clock_ns;}
void dm_input_peek(uint64_t *buttons,int32_t axes[4]) {
    *buttons=input_buttons;memcpy(axes,input_axes,sizeof(input_axes));
}
void dm_input_hold(int on) {
    input_held=on;if(on)hold_calls++;else release_calls++;
}
static void tlr_frame_line(TlrNativeFrame *f,float x,float y,float scale,TlrInk ink,NSString *text) {
    (void)ink;CHECK(text!=nil);CHECK(isfinite(x)&&isfinite(y)&&isfinite(scale));
    CHECK(x>=0&&x<1920&&y>=0&&y<1080&&scale>0);
    CHECK(text.length<TLR_NATIVE_CHARS);CHECK(++f->count<=TLR_NATIVE_LINES);
    [drawn_texts addObject:text];
    if(x==740&&y>=350&&y<=770)[drawn_numbers addObject:text];
    if(x==805&&y>=350&&y<=770)[drawn_names addObject:text];
}
static void tlr_scale_menu_rect(float x,float y,float w,float h,float r,float g,float b,float a) {
    (void)r;(void)g;(void)b;(void)a;
    CHECK(x>=0&&y>=0&&w>0&&h>0&&x+w<=1920&&y+h<=1080);
    CHECK(++frame.rect_count<=TLR_NATIVE_RECTS);
    if(r==.37f&&g==.94f&&b==.78f&&w==3&&h==3) {
        drawn_check_boxes++;
        if(x==700)[drawn_check_anchors addObject:@(y)];
    }
}
#include "tlr_tracking_core.inc"
#include "tlr_bestiary_kills.inc"
#include "tlr_bestiary.inc"

static void reset_frame(void) {
    frame.count=frame.rect_count=frame.map_rect_count=0;frame.map_rects=0;
    drawn_texts=[NSMutableArray array];
    drawn_numbers=[NSMutableArray array];drawn_names=[NSMutableArray array];
    drawn_check_anchors=[NSMutableArray array];drawn_check_boxes=0;
}
static void tick(uint64_t buttons) {
    input_buttons=buttons;clock_ns+=UINT64_C(16000000);reset_frame();
    tlr_bestiary_show(&frame);
}
static void tap(uint64_t buttons) {tick(buttons);tick(0);}
static NSString *selected(void) {return tlr_bestiary_entries[tlr_bestiary_row][@"key"];}
static void check_list_rows(void) {
    CHECK(!tlr_bestiary_detail);
    NSUInteger first=tlr_bestiary_row/8*8,count=MIN(8,tlr_bestiary_entries.count-first),marked=0;
    CHECK(drawn_numbers.count==count&&drawn_names.count==count);
    NSMutableArray *anchors=[NSMutableArray array];
    for(NSUInteger i=0;i<count;i++) {
        NSDictionary *entry=tlr_bestiary_entries[first+i];
        NSString *number=[NSString stringWithFormat:@"%lu",(unsigned long)first+i+1];
        CHECK([drawn_numbers[i] isEqual:number]);
        CHECK([drawn_names[i] isEqual:tlr_bestiary_short(entry[@"name"],16)]);
        if(tlr_bestiary_kills_contains(entry)){marked++;[anchors addObject:@(365+60*i)];}
    }
    CHECK(drawn_check_boxes==23*marked);
    CHECK([drawn_check_anchors isEqual:anchors]);
}
static void check_map_bounds(void) {
    CHECK(frame.map_rect_count<=4096);
    if (!frame.map_rect_count) return;
    CHECK(frame.map_rects==(uintptr_t)tlr_bestiary_tiles);
    for(NSUInteger i=0;i<frame.map_rect_count;i++) {
        TlrNativeRect r=tlr_bestiary_tiles[i];
        CHECK(isfinite(r.x)&&isfinite(r.y)&&isfinite(r.width)&&isfinite(r.height));
        CHECK(r.width>0&&r.height>0);
        CHECK(r.x>=1233.9f&&r.y>=403.9f&&r.x+r.width<=1786.1f&&r.y+r.height<=836.1f);
    }
    rendered_maps++;
}

int main(void) {@autoreleasepool {
    tlr_bestiary_opened();CHECK(tlr_bestiary_open&&input_held&&hold_calls==1);
    CHECK(!tlr_bestiary_detail&&!tlr_bestiary_by_area&&tlr_bestiary_row==0);
    NSArray *catalog=tlr_bestiary_catalog();CHECK(catalog.count>200);
    tlr_bestiary_kills_new_game();tick(0);check_list_rows();CHECK(!drawn_check_boxes);
    CHECK([drawn_texts containsObject:@"X \u6dfb\u52a0\u8ffd\u8e2a"]);
    NSString *firstTarget = selected();
    tap(DM_BTN_X);tap(DM_BTN_X);
    CHECK(tlr_tracking_targets().count == 1 && tlr_tracking_contains(firstTarget));
    CHECK([drawn_texts containsObject:@"\u5df2\u8ffd\u8e2a"]);
    for (NSUInteger row = 1; row < tlr_bestiary_entries.count; ++row) {
        if ([tlr_bestiary_entries[row][@"configs"] count] < 2) continue;
        tlr_bestiary_row = row;
        break;
    }
    NSDictionary *second = tlr_bestiary_entries[tlr_bestiary_row];
    CHECK([second[@"configs"] count] > 1);
    tap(DM_BTN_A);tap(DM_BTN_X);
    CHECK(tlr_bestiary_detail && tlr_tracking_contains(second[@"key"]));
    NSData *savedTracking = tlr_tracking_export();
    tlr_tracking_clear(NO);tlr_tracking_import(savedTracking);
    CHECK(tlr_tracking_targets().count == 2 && tlr_tracking_contains(firstTarget));
    CHECK([tlr_tracking_targets().lastObject[@"configs"] isEqual:[second[@"configs"] valueForKey:@"id"]]);
    tlr_tracking_remove(second[@"key"]);CHECK(!tlr_tracking_contains(second[@"key"]));
    tlr_tracking_clear(NO);
    tap(DM_BTN_B);tlr_bestiary_row = 0;
    // A single confirmed configuration completes its named row. A staged kill
    // stays unmarked until victory, and importing an older snapshot removes it.
    NSDictionary *firstEntry=tlr_bestiary_entries[0];int firstConfig=[firstEntry[@"configs"][0][@"id"] intValue];
    NSData *emptyKills=tlr_bestiary_kills_export();
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat(firstConfig,YES);
    tick(0);check_list_rows();CHECK(!drawn_check_boxes);
    tlr_bestiary_kills_finish(YES);tick(0);check_list_rows();CHECK(drawn_check_boxes==23);
    NSData *oneKill=tlr_bestiary_kills_export();
    tap(DM_BTN_Y);check_list_rows();CHECK(tlr_bestiary_kills_contains(firstEntry));
    tap(DM_BTN_Y);check_list_rows();CHECK(drawn_check_boxes==23);
    tlr_bestiary_kills_import(emptyKills);tick(0);check_list_rows();CHECK(!drawn_check_boxes);
    tlr_bestiary_kills_import(oneKill);tick(0);check_list_rows();CHECK(drawn_check_boxes==23);
    // Rendering every real list page in both orders proves numbering and marks
    // are derived from each current row's identity, never the previous order.
    for(NSUInteger order=0;order<2;order++) {
        for(NSUInteger row=0;row<catalog.count;row+=8){tlr_bestiary_row=row;tick(0);check_list_rows();}
        tap(DM_BTN_Y);check_list_rows();
    }
    tlr_bestiary_row=0;
    NSMutableSet *keys=[NSMutableSet set];
    for(NSDictionary *entry in catalog) {
        CHECK([entry[@"key"] length]>0);CHECK(![keys containsObject:entry[@"key"]]);
        [keys addObject:entry[@"key"]];CHECK([entry[@"configs"] count]>0);
    }
    for(NSUInteger i=1;i<tlr_bestiary_entries.count;i++)
        CHECK([tlr_bestiary_entries[i-1][@"sortLevel"] compare:tlr_bestiary_entries[i][@"sortLevel"]]!=NSOrderedDescending);
    tap(DM_BTN_UP);tap(DM_BTN_L);CHECK(tlr_bestiary_row==0);
    tap(DM_BTN_DOWN);CHECK(tlr_bestiary_row==1);
    NSString *key=selected();tap(DM_BTN_Y);CHECK(tlr_bestiary_by_area&&[selected() isEqual:key]);
    for(NSUInteger i=1;i<tlr_bestiary_entries.count;i++) {
        NSDictionary *a=tlr_bestiary_entries[i-1],*b=tlr_bestiary_entries[i];
        CHECK([a[@"areaOrder"] compare:b[@"areaOrder"]]!=NSOrderedDescending);
        if([a[@"areaOrder"] isEqual:b[@"areaOrder"]])
            CHECK([a[@"sortLevel"] compare:b[@"sortLevel"]]!=NSOrderedDescending);
    }
    tap(DM_BTN_Y);CHECK(!tlr_bestiary_by_area&&[selected() isEqual:key]);
    tlr_bestiary_row=0;tap(DM_BTN_R);CHECK(tlr_bestiary_row==8);check_list_rows();tap(DM_BTN_L);CHECK(!tlr_bestiary_row);check_list_rows();
    for(NSUInteger i=0;i<catalog.count;i++)tap(DM_BTN_R);
    NSUInteger last=tlr_bestiary_row;CHECK(last/8==(catalog.count-1)/8);
    tap(DM_BTN_R);CHECK(tlr_bestiary_row==last);
    tlr_bestiary_row=catalog.count-1;tap(DM_BTN_DOWN);CHECK(tlr_bestiary_row==catalog.count-1);
    check_list_rows();CHECK([drawn_numbers.lastObject isEqual:@"268"]);
    // Opening button stays held across frames without opening/closing twice.
    tick(DM_BTN_A);CHECK(tlr_bestiary_detail&&input_held);
    tick(DM_BTN_A);CHECK(tlr_bestiary_detail&&input_held);tick(0);
    NSUInteger saved_row=tlr_bestiary_row;
    tick(DM_BTN_B);CHECK(tlr_bestiary_detail&&input_held&&!release_calls);
    tick(DM_BTN_B);CHECK(tlr_bestiary_detail&&input_held);tick(0);
    CHECK(!tlr_bestiary_detail&&input_held&&tlr_bestiary_row==saved_row);
    tick(DM_BTN_B);CHECK(tlr_bestiary_open&&input_held);tick(0);
    CHECK(!tlr_bestiary_open&&!input_held&&release_calls==1);
    input_buttons=0;tlr_bestiary_opened();CHECK(!tlr_bestiary_by_area&&!tlr_bestiary_row);
    // Select a real multi-config entry and exercise config/tab wrapping.
    NSUInteger multi=NSNotFound;
    for(NSUInteger i=0;i<tlr_bestiary_entries.count;i++) if([tlr_bestiary_entries[i][@"configs"] count]>1){multi=i;break;}
    CHECK(multi!=NSNotFound);tlr_bestiary_row=multi;tap(DM_BTN_A);
    NSDictionary *multiEntry=tlr_bestiary_entries[multi];
    tlr_bestiary_kills_begin();tlr_bestiary_kills_defeat([multiEntry[@"configs"][1][@"id"] intValue],YES);tlr_bestiary_kills_finish(YES);
    CHECK(tlr_bestiary_kills_contains(multiEntry));
    NSUInteger configs=[tlr_bestiary_entries[multi][@"configs"] count];
    tap(DM_BTN_ZL);CHECK(tlr_bestiary_config==configs-1);tap(DM_BTN_ZR);CHECK(!tlr_bestiary_config);
    tap(DM_BTN_L);CHECK(tlr_bestiary_tab==2);tap(DM_BTN_R);CHECK(!tlr_bestiary_tab);
    tap(DM_BTN_R);CHECK(tlr_bestiary_tab==1);tap(DM_BTN_R);CHECK(tlr_bestiary_tab==2);
    // Every real configuration can render each page and every available map.
    for(NSUInteger i=0;i<tlr_bestiary_entries.count;i++) {
        @autoreleasepool {
            tlr_bestiary_row=i;NSArray *variants=tlr_bestiary_entries[i][@"configs"];
            for(NSUInteger c=0;c<variants.count;c++) {
                tlr_bestiary_config=c;tlr_bestiary_scroll=tlr_bestiary_location=tlr_bestiary_condition_page=0;
                for(NSUInteger tab=0;tab<3;tab++){tlr_bestiary_tab=tab;tick(0);check_map_bounds();}
                NSArray *locations=variants[c][@"locations"];
                for(NSUInteger l=0;l<locations.count;l++) {
                    tlr_bestiary_location=l;tick(0);check_map_bounds();
                    NSDictionary *location=locations[l];
                    for(NSArray *point in location[@"points"])
                        CHECK([point[0] doubleValue]>=0&&[point[0] doubleValue]<=1&&[point[1] doubleValue]>=0&&[point[1] doubleValue]<=1);
                }
                rendered_configs++;
            }
        }
    }
    // An oversized paragraph is preserved, then made reachable by real scrolling.
    NSString *longText=[@"0123456789" stringByPaddingToLength:1100 withString:@"0123456789" startingAtIndex:0];
    NSArray *wrapped=tlr_bestiary_wrap(@[longText],45);
    CHECK([[wrapped componentsJoinedByString:@""] isEqual:longText]);
    for(NSString *line in wrapped)CHECK(line.length<=45);
    NSMutableDictionary *fixture=[catalog[0] mutableCopy];
    NSMutableDictionary *variant=[fixture[@"configs"][0] mutableCopy];
    variant[@"drops"]=@[longText];
    variant[@"locations"]=@[@{@"area":@"Fixture",@"map":@"No map",@"conditions":@[longText],@"points":@[]}];
    fixture[@"configs"]=@[variant];tlr_bestiary_entries=@[fixture];tlr_bestiary_row=0;
    tlr_bestiary_detail=YES;tlr_bestiary_config=tlr_bestiary_scroll=0;tlr_bestiary_tab=1;
    for(NSUInteger i=0;i<100;i++)tap(DM_BTN_DOWN);
    CHECK(tlr_bestiary_scroll==wrapped.count-11);
    for(NSUInteger i=0;i<100;i++)tap(DM_BTN_UP);CHECK(!tlr_bestiary_scroll);
    tap(DM_BTN_R);CHECK(tlr_bestiary_tab==2);tlr_bestiary_location=tlr_bestiary_condition_page=0;
    for(NSUInteger i=0;i<100;i++)tap(DM_BTN_RIGHT);
    NSUInteger conditionPages=(tlr_bestiary_wrap(@[@"Fixture",@"No map",longText],22).count+10)/11;
    CHECK(tlr_bestiary_condition_page==conditionPages-1);
    for(NSUInteger i=0;i<100;i++)tap(DM_BTN_LEFT);CHECK(!tlr_bestiary_condition_page);
    CHECK(!frame.map_rect_count);
    tap(DM_BTN_B);tap(DM_BTN_B);CHECK(!input_held&&!tlr_bestiary_open);
    // The current area's owner-level list includes sibling submaps even when
    // their rare encounters have not spawned during this visit.
    NSMutableSet *scenes=[NSMutableSet set];
    for(NSDictionary *entry in catalog) for(NSDictionary *config in entry[@"configs"])
        for(NSDictionary *loc in config[@"locations"]) if([loc[@"logicalMap"] length]) [scenes addObject:loc[@"logicalMap"]];
    CHECK(scenes.count>50);
    for(NSString *scene in scenes) {
        tlr_rare_scene=scene;input_buttons=0;tlr_bestiary_opened();
        NSMutableSet *expected=[NSMutableSet set];
        NSString *owner=[scene componentsSeparatedByString:@"_"].firstObject;
        NSArray *group=tlr_bestiary_data()[@"mapScopes"][owner];
        NSSet *scope=[group containsObject:scene] ? [NSSet setWithArray:group] : [NSSet setWithObject:scene];
        for(NSDictionary *entry in catalog) for(NSDictionary *config in entry[@"configs"])
            for(NSDictionary *loc in config[@"locations"]) if([scope containsObject:loc[@"logicalMap"]]) [expected addObject:entry[@"key"]];
        tap(DM_BTN_ZR);CHECK(tlr_bestiary_current_map&&tlr_bestiary_entries.count==expected.count);
        for(NSDictionary *entry in tlr_bestiary_entries) CHECK([expected containsObject:entry[@"key"]]);
        for(NSUInteger row=0;row<tlr_bestiary_entries.count;row+=8){tlr_bestiary_row=row;tick(0);check_list_rows();}
        NSString *identity=selected();tap(DM_BTN_Y);CHECK([selected() isEqual:identity]);check_list_rows();
        tap(DM_BTN_ZR);CHECK(!tlr_bestiary_current_map&&tlr_bestiary_entries.count==catalog.count&&[selected() isEqual:identity]);
        tap(DM_BTN_B);CHECK(!tlr_bestiary_open);
    }
    NSSet *gas=tlr_bestiary_scene_maps(@"GAS_0101");
    CHECK([gas containsObject:@"GAS_0201"]&&[gas containsObject:@"GAS_0301"]);
    CHECK(![gas containsObject:@"FRN_0101"]);
    CHECK(![tlr_bestiary_scene_maps(@"ASC_CITY") containsObject:@"UNB_CITY"]);
    tlr_rare_scene=@"GAS_0101";input_buttons=0;tlr_bestiary_opened();tap(DM_BTN_ZR);
    BOOL foundChildOnly=NO;
    for(NSDictionary *entry in tlr_bestiary_entries) {
        BOOL main=NO,child=NO;
        for(NSDictionary *config in entry[@"configs"]) for(NSDictionary *loc in config[@"locations"]) {
            if([loc[@"logicalMap"] isEqual:@"GAS_0101"]) main=YES;
            if([loc[@"logicalMap"] isEqual:@"GAS_0201"]) child=YES;
        }
        if(child&&!main)foundChildOnly=YES;
    }
    CHECK(foundChildOnly);tap(DM_BTN_B);
    for(NSString *scene in @[@"",@"WLD_WRLD",@"ETB_0101_INVALID"]) {
        tlr_rare_scene=scene;input_buttons=0;tlr_bestiary_opened();tap(DM_BTN_ZR);
        CHECK(tlr_bestiary_current_map&&!tlr_bestiary_entries.count);
        tap(DM_BTN_A);tap(DM_BTN_Y);tap(DM_BTN_DOWN);tap(DM_BTN_R);CHECK(!tlr_bestiary_detail&&!tlr_bestiary_row);
        tap(DM_BTN_ZR);CHECK(tlr_bestiary_entries.count==catalog.count&&!tlr_bestiary_current_map);
        tap(DM_BTN_B);CHECK(!tlr_bestiary_open&&!input_held);
    }
    printf("PASS bestiary: %lu assertions; %lu real entries, %lu configurations, %lu map renders; numbered rows, identity-bound checkmarks, victory/load state, owner and submap ZR filters, empty recovery, sorting, selection, modal input, pagination, wrapping and bounds\n",(unsigned long)checks,(unsigned long)catalog.count,(unsigned long)rendered_configs,(unsigned long)rendered_maps);
}return 0;}
