#ifndef TLR_NATIVE_TEXT_H
#define TLR_NATIVE_TEXT_H

#include <stddef.h>
#include <stdint.h>

enum { TLR_NATIVE_TEXT_CAPACITY = 256 };

/* Keep the text/control words and append before the native E001 E00B ending.
 * E01B owns two operands, which may look like padding or delimiters. */
static inline size_t tlr_native_text_append(const void *source, size_t source_bytes,
                                            const uint16_t *suffix, size_t suffix_words,
                                            uint16_t out[TLR_NATIVE_TEXT_CAPACITY]) {
    if (!source || !suffix || !suffix_words || !out || source_bytes < 4 ||
        source_bytes > 2048 || (source_bytes & 1)) return 0;
    const uint8_t *bytes = source;
    size_t words = source_bytes / 2;
#define TLR_TEXT_WORD(index) \
    ((uint16_t)((uint16_t)bytes[2 * (index)] | ((uint16_t)bytes[2 * (index) + 1] << 8)))
    if (TLR_TEXT_WORD(words - 2) != 0xe001 || TLR_TEXT_WORD(words - 1) != 0xe00b) return 0;
    size_t body_words = words - 2, keep = 0;
    for (size_t i = 0; i < body_words;) {
        uint16_t c = TLR_TEXT_WORD(i);
        if (c == 0xe01b) {
            if (body_words - i < 3) return 0;
            i += 3;
            keep = i;
        } else if (c == 0xe001 || c == 0xe00b) {
            return 0;
        } else if (c >= 0xd800 && c <= 0xdbff) {
            if (body_words - i < 2) return 0;
            uint16_t low = TLR_TEXT_WORD(i + 1);
            if (low < 0xdc00 || low > 0xdfff) return 0;
            i += 2;
            keep = i;
        } else {
            if (c >= 0xdc00 && c <= 0xdfff) return 0;
            i++;
            if (c) keep = i;
        }
    }
    if (suffix_words > TLR_NATIVE_TEXT_CAPACITY - 2 ||
        keep > TLR_NATIVE_TEXT_CAPACITY - 2 - suffix_words) return 0;
    for (size_t i = 0; i < keep; i++) out[i] = TLR_TEXT_WORD(i);
#undef TLR_TEXT_WORD
    size_t n = keep;
    for (size_t i = 0; i < suffix_words; i++) out[n++] = suffix[i];
    out[n++] = 0xe001;
    out[n++] = 0xe00b;
    return n * sizeof(*out);
}

#endif
