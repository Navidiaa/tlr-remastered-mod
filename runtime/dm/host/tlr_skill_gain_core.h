#ifndef TLR_SKILL_GAIN_CORE_H
#define TLR_SKILL_GAIN_CORE_H
#include <stdint.h>
#include <limits.h>
// Scale only the newly awarded positive delta, before the native accumulator
// and its level/unlock checks. The original game keeps its own experience cap.
static inline int32_t tlr_skill_gain_amount(int32_t pending, int32_t gain, int multiplier) {
    if (multiplier != 2 || gain <= 0 || pending < 0) return gain;
    int64_t scaled = (int64_t)gain * 2;
    int64_t room = (int64_t)INT32_MAX - pending;
    return (int32_t)(scaled < room ? scaled : room);
}

// Weapon variants share a signed counter: negative awards advance speed,
// positive awards advance power. Scale the new award before the native clamp.
static inline int32_t tlr_skill_variant_gain_amount(int32_t pending, int32_t gain, int multiplier) {
    if (multiplier != 2) return gain;
    int64_t scaled = (int64_t)gain * 2;
    int64_t minimum = pending < 0 ? (int64_t)INT32_MIN - pending : INT32_MIN;
    int64_t maximum = pending > 0 ? (int64_t)INT32_MAX - pending : INT32_MAX;
    if (scaled < minimum) return (int32_t)minimum;
    if (scaled > maximum) return (int32_t)maximum;
    return (int32_t)scaled;
}
#endif
