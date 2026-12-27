// Double tap a button to latch it; the next press releases without a new key pulse.
#ifndef DM_BUTTON_LATCH_H
#define DM_BUTTON_LATCH_H
#include <stdbool.h>
typedef struct { bool latched, pending, releasing; double down, lastRelease; } DmButtonLatch;
static inline bool dm_button_latch_begin(DmButtonLatch *s, double now) {
    if (s->latched) { s->latched = false; s->pending = false; s->releasing = true; return false; }
    s->releasing = false; s->down = now; return true;
}
static inline void dm_button_latch_end(DmButtonLatch *s, double now, bool valid) {
    if (s->releasing) { s->releasing = false; return; }
    if (!valid || now - s->down > 0.3 || now < s->down) { s->pending = false; return; }
    if (s->pending && now - s->lastRelease <= 0.35 && now >= s->lastRelease) {
        s->latched = true; s->pending = false;
    } else { s->pending = true; s->lastRelease = now; }
}
#endif
