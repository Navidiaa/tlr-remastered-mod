#include "tlr_direct_touch.h"
#include <pthread.h>

// The input observer runs only in the active controller input branch. UIKit
// posts row numbers against a recent view. Only the game thread uses the owner.
typedef struct {
    uintptr_t owner, rows;
    int first, selected, count;
    uint64_t signature, keys[24];
    int keyCount;
} TlrTouchView;
static struct { TlrTouchView view; uint64_t since, seen; } tlr_touch_views[TlrTouchKindCount];
static struct {
    enum TlrListKind kind;
    TlrTouchView view;
    int target;
    bool scroll, moved;
    uint64_t expires;
} tlr_touch_pending;
static int tlr_battle_tapped_row = -1;
static pthread_mutex_t tlr_touch_lock = PTHREAD_MUTEX_INITIALIZER;
static const uint64_t tlr_touch_fresh = UINT64_C(160000000);

void tlr_touch_cancel(void) {
    pthread_mutex_lock(&tlr_touch_lock);
    tlr_touch_pending.kind = TlrNoList;
    pthread_mutex_unlock(&tlr_touch_lock);
}

void tlr_touch_reset(void) {
    pthread_mutex_lock(&tlr_touch_lock);
    tlr_battle_tapped_row = -1;
    tlr_touch_pending.kind = TlrNoList;
    tlr_touch_views[TlrBattleList].seen = 0;
    pthread_mutex_unlock(&tlr_touch_lock);
}

bool tlr_touch_request(enum TlrListKind kind, int cursor, int row, int scroll, uint64_t began) {
    if (kind <= TlrNoList || kind >= TlrTouchKindCount || row < 0) return false;
    pthread_mutex_lock(&tlr_touch_lock);
    TlrTouchView v = tlr_touch_views[kind].view;
    uint64_t now = now_ns();
    bool valid = tlr_touch_views[kind].seen && now-tlr_touch_views[kind].seen < tlr_touch_fresh &&
        began >= tlr_touch_views[kind].since && cursor == v.selected-v.first;
    int target = scroll ? MAX(0, MIN(v.count-1, v.selected+scroll)) : v.first+row;
    if (valid && target >= 0 && target < v.count && (scroll || !v.keyCount || row<v.keyCount)) {
        tlr_touch_pending = (__typeof__(tlr_touch_pending)){kind,v,target,scroll!=0,false,now+tlr_touch_fresh};
    } else valid = false;
    pthread_mutex_unlock(&tlr_touch_lock);
    return valid;
}

static TlrTouchView tlr_touch_view(enum TlrListKind kind, uint8_t *panel) {
    TlrTouchView v = {.owner=(uintptr_t)panel};
    if (kind == TlrQuantity || kind >= TlrQuantityUp) { v.count=1; return v; }
    if (kind == TlrMainList) {
        v.selected=tlr_i32(panel+0x2e8); v.count=tlr_i32(panel+0x2b8);
        v.rows=(uintptr_t)tlr_pointer(panel+0x2b0);
    } else {
        v.selected=tlr_i32(panel+0x22c);
        v.count=tlr_i32(panel+0x228);
        if (kind == TlrShopStock || kind == TlrSmithStock) {
            v.count=tlr_i32(panel+0x2c0); v.first=tlr_i32(panel+0x284);
            v.rows=(uintptr_t)tlr_pointer(panel+0x2b8);
        } else if (kind == TlrBattleList) {
            v.count=MIN(v.count,tlr_i32(panel+0x2c8));
            v.rows=(uintptr_t)tlr_pointer(panel+0x2c0);
            memcpy(&v.signature,panel+0x2a8,sizeof(v.signature));
        }
    }
    return v;
}

static void tlr_touch_observe(uint64_t *r, int kind) {
    bool equipmentList=(kind==13);
    if (equipmentList) kind=TlrSmithStock;
    if (kind <= TlrNoList || kind >= TlrTouchKindCount) return;
    uint8_t *panel=(uint8_t *)r[19];
    if (kind==TlrMainList && (tlr_scale_menu_open || tlr_tracking_menu_open || tlr_bestiary_open || tlr_quest_open)) return;
    TlrTouchView v=tlr_touch_view(kind,panel);
    if (v.count < 1 || v.count > 65535 || v.first < 0 || v.selected < v.first || v.selected >= v.count) return;
    if (v.rows && (kind==TlrShopStock || kind==TlrSmithStock || kind==TlrBattleList || kind==TlrMainList)) {
        // Ignore animated layout data. Fingerprint the visible command/item IDs.
        int end=MIN(v.count,v.first+(kind==TlrMainList ? 24 : kind==TlrBattleList ? 5 : kind==TlrShopStock ? 7 : 6));
        size_t stride=kind==TlrBattleList ? 0x68 : 0x40;
        if (equipmentList) stride=0x38;
        for (int i=v.first;i<end;i++) {
            uint64_t id=0;
            if (kind==TlrMainList) id=((uint8_t *)v.rows)[i];
            else memcpy(&id,(uint8_t *)v.rows+i*stride+(kind==TlrBattleList ? 0x20 : kind==TlrShopStock ? 0x24 : 0x18),sizeof(id));
            v.keys[v.keyCount++]=id;
            v.signature=(v.signature^id)*UINT64_C(1099511628211);
        }
    }
    pthread_mutex_lock(&tlr_touch_lock);
    uint64_t now=now_ns();
    __typeof__(tlr_touch_views[0]) *slot=&tlr_touch_views[kind];
    bool changed=now-slot->seen >= tlr_touch_fresh || v.owner!=slot->view.owner || v.rows!=slot->view.rows ||
        v.first!=slot->view.first || v.count!=slot->view.count ||
        v.signature!=slot->view.signature;
    bool cursorChanged=v.selected!=slot->view.selected;
    if (changed || cursorChanged) slot->since=now;
    if (kind==TlrBattleList && (changed || (cursorChanged && v.selected!=tlr_battle_tapped_row)))
        tlr_battle_tapped_row=-1;
    slot->seen=now;
    slot->view=v;
    if (tlr_touch_pending.kind==kind) {
        int target=tlr_touch_pending.target;
        TlrTouchView prior=tlr_touch_pending.view;
        bool moved=tlr_touch_pending.moved;
        int oldLine=target-prior.first, newLine=target-v.first;
        bool sameItem=!prior.keyCount || (oldLine>=0 && oldLine<prior.keyCount &&
            newLine>=0 && newLine<v.keyCount && prior.keys[oldLine]==v.keys[newLine]);
        bool valid=now<=tlr_touch_pending.expires && prior.owner==v.owner && prior.rows==v.rows &&
            prior.count==v.count && (moved ? target==v.selected && sameItem :
            prior.first==v.first && prior.selected==v.selected && prior.signature==v.signature);
        bool scroll=tlr_touch_pending.scroll;
        tlr_touch_pending.kind=TlrNoList;
        bool selecting=false;
        if (valid && kind==TlrBattleList) {
            bool confirm=!scroll && tlr_battle_tapped_row==target && v.selected==target;
            tlr_battle_tapped_row=confirm || scroll ? -1 : target;
            selecting=!confirm && !scroll;
            if (confirm) r[9]=0x100;
            else if (v.selected!=target) {
                r[10]=(uint32_t)(target-v.selected);
                r[9]=0x300;
            }
        } else if (valid && kind==TlrMainList) {
            memcpy(panel+0x2e8,&target,sizeof(target));
            panel[0xa1]=1;
            if (!scroll) r[9]=0x100;
        } else if (valid && v.selected!=target) {
            // One call to the native list movement method with the full delta
            // updates the preview, scroll origin and selected item together.
            r[10]=(uint32_t)(target-v.selected);
            r[9]=0x300;
            if (!scroll) {
                tlr_touch_pending.kind=kind;
                tlr_touch_pending.moved=true;
            }
        } else if (valid && !scroll) r[9]=0x100;
        if (valid) LOG("TLR direct touch: kind=%d row=%d action=%s",kind,target,
            selecting || r[9]==0x300 ? "select" : scroll ? "scroll" : "activate");
    }
    pthread_mutex_unlock(&tlr_touch_lock);
}
