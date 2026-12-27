#include <assert.h>
#include <stdio.h>
#include "../Sources/DmButtonLatch.h"
int main(void) {
    DmButtonLatch s = {0};
    assert(dm_button_latch_begin(&s, 1)); dm_button_latch_end(&s, 1.1, true); assert(!s.latched);
    assert(dm_button_latch_begin(&s, 1.2)); dm_button_latch_end(&s, 1.3, true); assert(s.latched);
    assert(!dm_button_latch_begin(&s, 2)); assert(!s.latched); dm_button_latch_end(&s, 2.1, true); assert(!s.pending);
    assert(dm_button_latch_begin(&s, 3)); dm_button_latch_end(&s, 4, true); assert(!s.latched && !s.pending);
    assert(dm_button_latch_begin(&s, 5)); dm_button_latch_end(&s, 5.1, true);
    assert(dm_button_latch_begin(&s, 6)); dm_button_latch_end(&s, 6.1, true); assert(!s.latched);
    assert(dm_button_latch_begin(&s, 6.2)); dm_button_latch_end(&s, 6.3, false); assert(!s.latched && !s.pending);
    assert(dm_button_latch_begin(&s, 7)); dm_button_latch_end(&s, 7.1, true);
    s = (DmButtonLatch){0}; assert(!s.latched && !s.pending);
    puts("button latch: single/double tap, unlock, long press, timeout, cancellation and reset passed");
}
