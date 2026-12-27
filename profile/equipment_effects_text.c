#include "tlr_native_text.h"

typedef struct {
    const void *data;
    uint32_t bytes;
    uint32_t capacity;
} GameText;

typedef void (*AssignText)(GameText *, const void *, uint32_t, uint32_t, uint32_t);

void equipment_effects_text(GameText *text, uint32_t item, int native_effect,
                            const uint32_t *index, AssignText assign) {
    if (item >= index[0] || !index[item + 1] || text->bytes > text->capacity) return;

    const uint16_t *record = (const uint16_t *)((const uint8_t *)index + index[item + 1]);
    size_t words = *record++;
    uint16_t original_empty[] = {0xe001, 0xe00b};
    const void *original = text->data;
    size_t original_bytes = text->bytes;
    uint16_t suffix[TLR_NATIVE_TEXT_CAPACITY];
    size_t prefix = 0;

    if (native_effect == 1 || !original_bytes) {
        original = original_empty;
        original_bytes = sizeof(original_empty);
    } else {
        suffix[prefix++] = 0xe003;
    }
    if (words + prefix > TLR_NATIVE_TEXT_CAPACITY) return;
    for (size_t i = 0; i < words; i++) suffix[prefix + i] = record[i];

    uint16_t combined[TLR_NATIVE_TEXT_CAPACITY];
    size_t bytes = tlr_native_text_append(original, original_bytes, suffix, words + prefix, combined);
    if (bytes) assign(text, combined, (uint32_t)bytes, text->capacity, 0);
}
