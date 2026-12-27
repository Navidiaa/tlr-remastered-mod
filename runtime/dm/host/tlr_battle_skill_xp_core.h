#ifndef TLR_BATTLE_SKILL_XP_CORE_H
#define TLR_BATTLE_SKILL_XP_CORE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "tlr_native_text.h"
#include "tlr_skill_variant_xp.h"

enum { TLR_BATTLE_XP_TEXT_CAPACITY = TLR_NATIVE_TEXT_CAPACITY };

/* Battle awards remain in pending until settlement. The displayed numerator
 * includes them; the denominator is the actual promotion boundary, never the
 * already-subtracted "XP remaining" used by the Check Arts screen. */
typedef struct {
    int64_t current, threshold;
    bool valid, maximum;
} TlrBattleXpPair;

typedef struct {
    TlrBattleXpPair art, category;
    TlrSkillVariantXp variants;
} TlrBattleSkillXp;

static inline TlrBattleXpPair tlr_battle_xp_pair(int32_t accumulated, int32_t pending,
                                                int32_t threshold, int adjustment,
                                                bool maximum) {
    if (accumulated < 0 || pending < 0 || (!maximum && threshold < 0))
        return (TlrBattleXpPair){0};
    return (TlrBattleXpPair){
        .current = (int64_t)accumulated + pending,
        .threshold = (int64_t)threshold + adjustment,
        .valid = true, .maximum = maximum,
    };
}

static inline int tlr_battle_xp_pair_text(char *out, size_t capacity, TlrBattleXpPair pair) {
    if (!pair.valid) return snprintf(out, capacity, "-");
    if (pair.maximum) return snprintf(out, capacity, "%lld/MAX", (long long)pair.current);
    return snprintf(out, capacity, "%lld/%lld", (long long)pair.current,
                     (long long)pair.threshold);
}

/* Both fields keep their positions if only one source is available. Special
 * actions with no growable art/category return an empty suffix. */
static inline bool tlr_battle_xp_text(char *out, size_t capacity, TlrBattleSkillXp xp) {
    if (!out || !capacity) return false;
    out[0] = '\0';
    if (!xp.art.valid && !xp.category.valid) return false;
    char art[64], category[64];
    tlr_battle_xp_pair_text(art, sizeof(art), xp.art);
    tlr_battle_xp_pair_text(category, sizeof(category), xp.category);
    int count = snprintf(out, capacity, "%s %s", art, category);
    if (count < 0 || (size_t)count >= capacity) { out[0] = '\0'; return false; }
    if (xp.variants.valid && xp.variants.score) {
        // Speed advances the native score in the negative direction.
        bool speed_leads = xp.variants.score < 0;
        char direction = speed_leads ? 'S' : 'P';
        int total = speed_leads ? -xp.variants.score : xp.variants.score;
        size_t space = capacity - (size_t)count;
        int added = xp.variants.at_cap ? snprintf(out + count, space, "  %c:MAX", direction)
                                       : snprintf(out + count, space, "  %c:%d", direction, total);
        if (added < 0 || (size_t)added >= space) out[count] = '\0';
    }
    return true;
}

/* The battle suffix is ASCII; the shared text helper preserves native controls. */
static inline size_t tlr_battle_xp_append_utf16(const void *source, size_t source_bytes,
                                               const char *suffix,
                                               uint16_t out[TLR_BATTLE_XP_TEXT_CAPACITY]) {
    if (!suffix || !suffix[0]) return 0;
    uint16_t text[TLR_BATTLE_XP_TEXT_CAPACITY] = {' ', ' '};
    size_t n = 2;
    for (; *suffix; ++suffix) {
        unsigned char c = (unsigned char)*suffix;
        if (c < 0x20 || c > 0x7e || n == TLR_BATTLE_XP_TEXT_CAPACITY) return 0;
        text[n++] = c;
    }
    return tlr_native_text_append(source, source_bytes, text, n, out);
}

#endif
