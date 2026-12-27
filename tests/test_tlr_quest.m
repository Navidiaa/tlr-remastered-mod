#import <Foundation/Foundation.h>
#include <stdatomic.h>
#include <assert.h>
#include <math.h>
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
static BOOL tlr_quest_open;
#include "tlr_bestiary_kills.inc"
#include "tlr_bestiary.inc"


static BOOL tlr_quest_auto_completed(TlrNativeFrame *f,unsigned number) {(void)f;(void)number;return NO;}
#include "tlr_quest_menu.inc"

static void tick_quest(uint64_t b) {input_buttons=b;clock_ns+=16000000;frame.count=frame.rect_count=0;tlr_quest_show(&frame);}
static void tap_quest(uint64_t b) {tick_quest(b);tick_quest(0);}
int main(void) {@autoreleasepool {
    drawn_texts=[NSMutableArray array];drawn_check_anchors=[NSMutableArray array];
    CHECK(tlr_quest_catalog().count==70);
    for(int i=0;i<70;i++)CHECK([tlr_quest_catalog()[i][@"number"] intValue]==i+1);
    tlr_quest_opened();tick_quest(0);CHECK(input_held);
    tap_quest(DM_BTN_X);CHECK(tlr_quest_marked(1));
    tick_quest(DM_BTN_X);tick_quest(DM_BTN_X);CHECK(!tlr_quest_marked(1));tick_quest(0);
    for(int i=0;i<8;i++)tap_quest(DM_BTN_R);CHECK(tlr_quest_row==69);
    tap_quest(DM_BTN_X);CHECK(tlr_quest_marked(70));
    NSArray *saved=tlr_quest_export();tlr_quest_import(nil);CHECK(!tlr_quest_marked(70));
    tlr_quest_import(saved);CHECK(tlr_quest_marked(70));
    tlr_quest_import(@[@0,@71,@1.5,@YES,@"2",@2]);CHECK(!tlr_quest_marked(1)&&tlr_quest_marked(2)&&!tlr_quest_marked(70));
    for(int i=0;i<8;i++)tap_quest(DM_BTN_L);CHECK(tlr_quest_row==0);
    tick_quest(DM_BTN_B);CHECK(input_held);tick_quest(0);CHECK(!input_held&&!tlr_quest_open);
    printf("PASS quest UI and state: %lu checks\n",(unsigned long)checks);
}}
