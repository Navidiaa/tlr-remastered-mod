#ifndef TLR_SKILL_VARIANT_XP_H
#define TLR_SKILL_VARIANT_XP_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { TLR_VARIANT_XP_MAX = -2 };

typedef struct {
    int speed, power, score;
    bool valid, at_cap;
} TlrSkillVariantXp;

/* The signed score includes pending battle XP. Check Arts uses the two
 * remaining gaps; the battle rows use the score itself. */
static inline TlrSkillVariantXp tlr_skill_variant_xp(const uint8_t *def, const uint8_t *entry,
                                                     const uint8_t *limits) {
    int stage = (int8_t)entry[0x14];
    if (!limits || stage < -2 || stage > 2 || stage != (int8_t)def[0x15])
        return (TlrSkillVariantXp){0};
    int32_t low, high, accumulated, pending;
    memcpy(&low, limits + 0x28, sizeof(low));
    memcpy(&high, limits + 0x2c, sizeof(high));
    if (low <= 0 || high < low) return (TlrSkillVariantXp){0};
    memcpy(&accumulated, entry + 12, sizeof(accumulated));
    memcpy(&pending, entry + 16, sizeof(pending));
    int64_t xp = (int64_t)accumulated + pending;
    if (xp < -high) xp = -high;
    if (xp > high) xp = high;
    const int speed_threshold[] = {0, -high, -low, 1 - low, 1 - high};
    const int power_threshold[] = {1 - high, 1 - low, low, high, 0};
    int64_t speed = xp - speed_threshold[stage + 2];
    int64_t power = power_threshold[stage + 2] - xp;
    if (speed > INT32_MAX) speed = INT32_MAX;
    if (power > INT32_MAX) power = INT32_MAX;
    return (TlrSkillVariantXp){
        .speed = stage == -2 ? TLR_VARIANT_XP_MAX : (speed > 0 ? (int)speed : 0),
        .power = stage == 2 ? TLR_VARIANT_XP_MAX : (power > 0 ? (int)power : 0),
        .score = (int)xp,
        .valid = true,
        .at_cap = xp == -high || xp == high,
    };
}

#endif
