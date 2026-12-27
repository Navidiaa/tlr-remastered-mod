#ifndef TLR_DIG_MAP_CORE_H
#define TLR_DIG_MAP_CORE_H
#include <stdbool.h>
#include <stdint.h>
#include <float.h>
#include <math.h>

typedef struct { uintptr_t panel; bool enabled, down, seen; } TlrDigMapSwitch;
static inline void tlr_dig_map_frame_tick(TlrDigMapSwitch *s) {
    if (!s->seen) {s->panel=0;s->down=false;}
    s->seen = false;
}
static inline void tlr_dig_map_switch(TlrDigMapSwitch *s, uintptr_t panel, bool down) {
    if (s->panel != panel) *s = (TlrDigMapSwitch){.panel=panel, .down=down, .enabled=s->enabled};
    else if (down && !s->down) s->enabled = !s->enabled;
    s->down = down;
    s->seen = true;
}
typedef struct { float x,y,w,h; } TlrDigMapBox;
static inline float tlr_dig_map_overlap(TlrDigMapBox a, TlrDigMapBox b) {
    float w = fminf(a.x+a.w+2,b.x+b.w+2)-fmaxf(a.x-2,b.x-2);
    float h = fminf(a.y+a.h+2,b.y+b.h+2)-fmaxf(a.y-2,b.y-2);
    return w > 0 && h > 0 ? w*h : 0;
}
static inline TlrDigMapBox tlr_dig_map_place(float x,float y,float w,float h,
        TlrDigMapBox clip,const TlrDigMapBox *occupied,unsigned count) {
    TlrDigMapBox best = {clip.x,clip.y,w,h};
    float best_score = FLT_MAX;
    for (unsigned ring=0;ring<12;ring++) for (unsigned side=0;side<8;side++) {
        float gap=10+18*ring;
        float px = (side&1) ? x-w-gap : x+gap;
        float py = y-h*.5f;
        if (side&2) py=y-h-gap;
        if (side&4) py=y+gap;
        px=fmaxf(clip.x,fminf(px,clip.x+clip.w-w));
        py=fmaxf(clip.y,fminf(py,clip.y+clip.h-h));
        TlrDigMapBox box={px,py,w,h};float overlap=0;
        for(unsigned i=0;i<count;i++) overlap+=tlr_dig_map_overlap(box,occupied[i]);
        float score=overlap*1000+fabsf(px-x)+fabsf(py-y);
        if(score<best_score){best=box;best_score=score;}
        if(overlap==0) return box;
    }
    return best; // Crowded maps retain every label rather than omit outputs.
}
#endif
