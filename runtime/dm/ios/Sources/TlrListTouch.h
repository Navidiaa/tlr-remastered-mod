// Geometry in the game's 720 x 405 reference viewport. The shop and smith
// redraw the same visible slots when scrolling. Compare their labels across
// input steps so a tap follows the original item as the viewport moves.
#pragma once
#include "TlrTouchPixels.h"
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../../host/tlr_direct_touch.h"
typedef struct { uint64_t line[2][9]; } TlrListLabel;
typedef struct {
    enum TlrListKind kind;
    int cursor, count, left, right, spacing, y[24];
    bool moreAbove, moreBelow;
    TlrListLabel label[24];
} TlrListFrame;

static const uint8_t *tlr_list_pixel(const uint8_t *rgb, int x, int y) {
    return rgb + 4 * (720 * y + x);
}
static int tlr_gold_count(const uint8_t *rgb, int x, int y, int w, int h) {
    int count = 0;
    for (int j = y; j < y+h; j++) for (int i = x; i < x+w; i++) {
        const uint8_t *p = tlr_list_pixel(rgb,i,j);
        count += p[0] > 105 && p[1] > 65 && p[0] > p[2]+50 && p[1] > p[2]+20;
    }
    return count;
}
static int tlr_scroll_arrow_line(const uint8_t *rgb,int y) {
    int gold=0;
    for (int x=663;x<=667;x++) {
        const uint8_t *p=tlr_list_pixel(rgb,x,y);
        if (p[0]>p[2]) gold+=p[0]-p[2];
    }
    return gold;
}
// Gold headings are static across list positions. Match their foreground
// mask as well as the empty pixels around it to reject gold scenery.
static bool tlr_heading(const uint8_t *rgb,int x,int y,const uint16_t *mask,int width,int height) {
    int overlap=0,total=0;
    for (int i=0;i<width;i++) {
        unsigned column=0;
        for (int j=0;j<height;j++) if (tlr_gold_count(rgb,x+i,y+j,1,1)) column|=1u<<j;
        overlap+=__builtin_popcount(column&mask[i]);
        total+=__builtin_popcount(column)+__builtin_popcount(mask[i]);
    }
    return total && overlap*200>total*53;
}
// The active list has a cream/orange chevron immediately left of the label.
// In modal dialogs the background row can retain its blue bar but loses this marker.
static bool tlr_list_chevron(const uint8_t *rgb, int x, int y) {
    for (int cy=y-2; cy<=y+2; cy++) for (int cx=x-2; cx<=x+2; cx++) {
        int hits=0;
        for (int dy=-4; dy<=4; dy++) {
            int tip=cx-(abs(dy)+1)/2;
            for (int dx=0; dx<=1; dx++) {
                const uint8_t *p=tlr_list_pixel(rgb,tip+dx,cy+dy);
                if (p[0]>143 && p[1]>78 && p[0]>p[2]+35) { hits++; break; }
            }
        }
        if (hits>=7) return true;
    }
    return false;
}
static TlrListLabel tlr_list_label(const uint8_t *rgb, int x, int y, bool withPrice) {
    TlrListLabel out = {0};
    for (int part=0; part<(withPrice ? 2 : 1); part++) {
        int left=part ? 593 : x;
        for (int j=0; j<9; j++) for (int i=0; i<64; i++) {
            const uint8_t *p=tlr_list_pixel(rgb,left+i,y+j-4);
            // Horizontal glyph edges survive the vertical highlight gradient.
            int contrast=abs(p[0]-p[4])+abs(p[1]-p[5])+abs(p[2]-p[6]);
            if (contrast>82) out.line[part][j] |= UINT64_C(1)<<i;
        }
    }
    return out;
}
static int tlr_label_score(TlrListLabel a, TlrListLabel b) {
    int best=0;
    for (int dy=-2; dy<=2; dy++) {
        int overlap=0,total=0;
        for (int part=0; part<2; part++) for (int j=2; j<7; j++) {
            uint64_t u=a.line[part][j],v=b.line[part][j+dy];
            overlap+=__builtin_popcountll(u&v);
            total+=__builtin_popcountll(u)+__builtin_popcountll(v);
        }
        if (total>=12 && overlap*200/total>best) best=overlap*200/total;
    }
    return best;
}
// Main-menu groups have different gaps, and localized rows can change height.
// Read the visible strokes on the menu panel to locate each actual touch target.
static TlrListFrame tlr_main_list(const uint8_t *rgb) {
    TlrListFrame f={.cursor=-1,.left=60,.right=235,.spacing=11};
    int start=0;
    for (int y=92; y<355; y++) {
        const uint8_t *panel=tlr_list_pixel(rgb,160,y);
        int strokes=0;
        if (panel[2]>panel[0]+5 && panel[0]<85) {
            for (int x=83; x<113; x++) {
                const uint8_t *p=tlr_list_pixel(rgb,x,y);
                int low=fmin(p[0],fmin(p[1],p[2]));
                int high=fmax(p[0],fmax(p[1],p[2]));
                int edge=abs(p[0]-p[4])+abs(p[1]-p[5])+abs(p[2]-p[6]);
                if (low>100 && high-low<65 && edge>65) strokes++;
            }
        }
        if (strokes>=2) {
            if (!start) start=y;
            continue;
        }
        if (start && y-start>=5 && y-start<=12) {
            int center=(start+y)/2;
            if (f.count && center-f.y[f.count-1]>25) break;
            int row=f.count++;
            f.y[row]=center;
            f.label[row]=tlr_list_label(rgb,83,center,false);
            if (tlr_list_chevron(rgb,69,center+2)) {
                if (f.cursor>=0) { f.cursor=-1; return f; }
                f.cursor=row;
            }
            if (f.count==24) break;
        }
        start=0;
        if (f.count && y-f.y[f.count-1]>25) break;
    }
    if (f.cursor>=0 && f.count>=2) f.kind=TlrMainList;
    return f;
}
static TlrListFrame tlr_parse_list(const uint8_t *rgb) {
    TlrListFrame f={.cursor=-1};
    int arrow=0, text=0, slots=0;
    double first=0,pitch=0;
    static const uint16_t info[] = {0, 0, 504, 248, 0, 496, 496, 96, 448, 496, 0, 496, 496, 80, 80, 80, 0, 224, 496, 272, 432, 480, 0, 496, 240, 80, 496, 352, 0, 496, 240, 448, 240, 496, 0, 448, 240, 240, 480, 384, 16, 16, 496, 496, 16, 16, 0, 240, 496, 0, 0, 480, 304, 272, 496, 224, 0, 496, 112, 192, 496, 496, 0};
    static const uint16_t rank[] = {0, 0, 960, 376, 336, 1008, 312, 496, 744, 768, 128, 160, 208, 144, 1016, 128, 0, 208, 248, 496, 736, 760, 1016, 224, 224, 368, 808, 920, 760, 424, 504, 608, 0, 0};
    static const uint16_t party[] = {0, 0, 64, 1760, 624, 992, 1008, 752, 224, 64, 896, 752, 928, 544, 1008, 944, 1776, 0, 1008, 496, 768, 480, 240, 768, 512, 1472, 624, 624, 496, 624, 624, 1984, 0};
    static const uint16_t details[] = {0, 0, 0, 504, 504, 264, 280, 504, 96, 480, 480, 352, 352, 352, 0, 0, 32, 480, 224, 0, 0, 384, 224, 96, 480, 384, 0, 32, 480, 0, 0, 480, 256, 256, 256, 256, 0, 352, 352, 160, 416, 416};
    static const uint16_t stockPrice[] = {0, 504, 248, 72, 120, 56, 0, 496, 496, 80, 240, 496, 0, 32, 496, 0, 0, 480, 304, 272, 304, 160, 0, 496, 336, 336, 336, 272, 0, 0, 0};
    static const uint16_t smithPrice[] = {0, 1008, 1008, 144, 240, 224, 0, 960, 960, 320, 960, 960, 0, 64, 960, 0, 0, 960, 576, 64, 576, 576, 0, 960, 704, 64, 64, 64, 0, 0, 0};
    static const uint16_t choice[] = {0, 0, 144, 440, 360, 360, 472, 0, 480, 480, 320, 320, 320, 0, 480, 480, 256, 256, 256, 0, 480, 480, 320, 320, 320, 0, 480, 480, 0, 288, 288, 0, 0, 96, 480, 0, 0, 0, 480, 480, 0, 0, 480, 288, 32, 480, 224, 32, 480, 96, 192, 480, 480};
    static const uint16_t amount[] = {0, 0, 112, 126, 62, 124, 64, 120, 120, 120, 112, 120, 120, 112, 120, 136, 136, 120, 48, 0, 120, 128, 128, 248, 120, 24, 120, 56, 96, 120, 120, 8, 8, 120, 120, 8, 8, 0, 0, 0};
    if (tlr_heading(rgb,411,260,choice,53,11)) {
        f.kind=TlrChoice; f.left=403; f.right=690; arrow=416; text=428; first=280; pitch=18; slots=2;
    }
    if (!f.kind && tlr_heading(rgb,83,20,info,63,10) &&
        tlr_heading(rgb,487,92,rank,34,12) && tlr_heading(rgb,487,136,party,33,12)) {
        return tlr_main_list(rgb);
    }
    if (!f.kind && tlr_heading(rgb,55,85,details,42,10)) {
        // Quantity popup travels with the selected merchandise line.
        for (int i=0;i<7;i++) {
            int y=131+i*18;
            if (tlr_heading(rgb,372,y+9,amount,40,11)) {
                f.kind=TlrQuantity; f.y[0]=y; f.count=1; f.cursor=0; return f;
            }
        }
        if (tlr_heading(rgb,627,114,stockPrice,31,10)) {
            f.kind=TlrShopStock; f.left=308; f.right=670; arrow=317; text=345; first=131; pitch=18; slots=7;
        } else if (tlr_heading(rgb,600,99,smithPrice,31,12)) {
            f.kind=TlrSmithStock; f.left=299; f.right=670; arrow=307; text=336; first=119; pitch=15.75; slots=6;
        }
    }
    if (!f.kind) {
        // Both entry panels have a narrow text column at the upper left.
        // Their shared bottom dialogue panel distinguishes them from field HUDs.
        const uint8_t *box=tlr_list_pixel(rgb,355,369);
        if (box[2]<box[0]+5 || box[0]>75) return f;
        if (tlr_heading(rgb,627,114,stockPrice,31,10)) {
            f.kind=TlrShopEntry; f.left=56; f.right=172; arrow=67; text=85; first=114; pitch=18; slots=2;
        } else {
            f.kind=TlrSmithEntry; f.left=60; f.right=270; arrow=69; text=81; first=117; pitch=18; slots=3;
        }
    }
    f.spacing=(int)round(pitch);
    for (int slot=0; slot<slots; slot++) {
        int y=(int)round(first+pitch*slot);
        TlrListLabel label=tlr_list_label(rgb,text,y,f.kind==TlrShopStock || f.kind==TlrSmithStock);
        TlrListLabel nameOnly=label;
        memset(nameOnly.line[1],0,sizeof(nameOnly.line[1]));
        if (!tlr_label_score(nameOnly,nameOnly)) break;
        int i=f.count++;
        f.y[i]=y; f.label[i]=label;
        if (tlr_list_chevron(rgb,arrow,y+2)) {
            if (f.cursor>=0) { f.cursor=-1; break; }
            f.cursor=i;
        }
    }
    if (f.cursor<0) { f.kind=TlrNoList; return f; }
    if ((f.kind==TlrShopStock || f.kind==TlrSmithStock) && f.count==slots) {
        // An enabled scroll arrow has a wide triangular base. A disabled
        // endpoint draws only a small gold dot, even in a very long list.
        int top=f.kind==TlrShopStock?122:109, bottom=f.kind==TlrShopStock?256:211;
        bool track=tlr_gold_count(rgb,662,top-2,7,5)>=2 && tlr_gold_count(rgb,662,bottom-3,7,6)>=2;
        int upperBase=tlr_scroll_arrow_line(rgb,top+ (f.kind==TlrShopStock?2:1));
        int lowerBase=tlr_scroll_arrow_line(rgb,bottom-2);
        f.moreAbove=track && upperBase>90 && upperBase*3>tlr_scroll_arrow_line(rgb,top);
        f.moreBelow=track && lowerBase>90 && lowerBase*2>tlr_scroll_arrow_line(rgb,bottom);
    }
    return f;
}
static TlrListFrame tlr_read_list(CGImageRef image) {
    TlrListFrame result={.cursor=-1};
    uint8_t *rgb=tlr_touch_pixels(image);
    if (rgb) { result=tlr_parse_list(rgb); free(rgb); }
    return result;
}
static int tlr_touched_list_row(TlrListFrame f, CGPoint uv) {
    double x=uv.x*720,y=uv.y*405;
    if (x<f.left || x>=f.right) return -1;
    for (int i=0;i<f.count;i++) if (fabs(y-f.y[i])<=f.spacing*0.5) return i;
    return -1;
}
