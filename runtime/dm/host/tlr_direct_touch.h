#pragma once
#include <stdint.h>
#include <stdbool.h>

enum TlrListKind { TlrNoList, TlrMainList, TlrShopEntry, TlrSmithEntry, TlrShopStock, TlrSmithStock,
    TlrChoice, TlrQuantity, TlrBattleList, TlrQuantityUp, TlrQuantityDown, TlrQuantityLeft, TlrQuantityRight,
    TlrTouchKindCount };
// Scroll is a signed distance. A zero distance taps the given visible row.
bool tlr_touch_request(enum TlrListKind kind, int cursor, int row, int scroll, uint64_t began);
void tlr_touch_cancel(void);

void tlr_touch_reset(void);
