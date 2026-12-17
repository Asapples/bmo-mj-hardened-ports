#ifndef MODRELAY_TEXT_H
#define MODRELAY_TEXT_H

/* UTF-8 and UTF-16 conversions for the system keyboards, which work in
 * UTF-16. Both stop at the first terminator and always terminate the
 * output. */
#include <stdbool.h>
#include <stdint.h>

/* Copies text into out (capacity units, terminator included). Malformed
 * sequences become '?'; characters that do not fit are dropped. */
static inline void mr_utf8_to_utf16(const char* text, uint16_t* out, unsigned capacity) {
    unsigned used = 0;
    const unsigned char* in = (const unsigned char*)(text ? text : "");
    while (*in && capacity && used + 1 < capacity) {
        uint32_t code = *in++;
        unsigned more = 0;
        if (code >= 0xc2 && code <= 0xdf) { more = 1; code &= 0x1f; }
        else if (code >= 0xe0 && code <= 0xef) { more = 2; code &= 0x0f; }
        else if (code >= 0xf0 && code <= 0xf4) { more = 3; code &= 0x07; }
        else if (code >= 0x80) code = '?';
        for (unsigned i = 0; i < more; ++i) {
            if ((*in & 0xc0) != 0x80) { code = '?'; more = 0; break; }
            code = (code << 6) | (*in++ & 0x3f);
        }
        const uint32_t minimum[] = {0, 0x80, 0x800, 0x10000};
        if (more && (code < minimum[more] || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)))
            code = '?';
        if (code >= 0x10000) {
            if (used + 2 >= capacity) break;
            code -= 0x10000;
            out[used++] = (uint16_t)(0xd800 + (code >> 10));
            out[used++] = (uint16_t)(0xdc00 + (code & 0x3ff));
        } else {
            out[used++] = (uint16_t)code;
        }
    }
    if (capacity) out[used] = 0;
}

/* Converts at most length units of text into out (capacity bytes,
 * terminator included). Returns false, with an empty out, when text holds an
 * unpaired surrogate or a terminator, or does not fit. */
static inline bool mr_utf16_to_utf8(const uint16_t* text, unsigned length, char* out, unsigned capacity) {
    unsigned used = 0;
    if (!capacity) return false;
    out[0] = 0;
    for (unsigned i = 0; i < length; ++i) {
        uint32_t code = text[i];
        if (!code || (code >= 0xdc00 && code <= 0xdfff)) return out[0] = 0, false;
        if (code >= 0xd800 && code <= 0xdbff) {
            if (i + 1 >= length || text[i + 1] < 0xdc00 || text[i + 1] > 0xdfff) return out[0] = 0, false;
            code = 0x10000 + ((code - 0xd800) << 10) + (text[++i] - 0xdc00);
        }
        const unsigned bytes = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
        if (used + bytes >= capacity) return out[0] = 0, false;
        if (bytes == 1) {
            out[used++] = (char)code;
            continue;
        }
        static const unsigned char lead[] = {0, 0, 0xc0, 0xe0, 0xf0};
        out[used++] = (char)(lead[bytes] | (code >> (6 * (bytes - 1))));
        for (unsigned j = bytes - 1; j-- > 0;) out[used++] = (char)(0x80 | ((code >> (6 * j)) & 0x3f));
    }
    out[used] = 0;
    return true;
}

#endif
