#ifndef MODRELAY_PICA_TEXTURE_H
#define MODRELAY_PICA_TEXTURE_H

/* Textures of the 3DS GPU (PICA200), for menu labels painted by a mod.
 * Pixels are stored in 8x8 tiles, in Morton order inside a tile. An ETC1A4
 * tile holds four 4x4 blocks: eight alpha bytes, then the colour word
 * (selectors low, bases and tables high). Text comes from a 4-bit coverage
 * function, 0 (none) to 15 (full). */
#include <stdint.h>

/* Index of pixel (x, y) in an uncompressed texture `width` pixels wide. */
static inline unsigned mr_pica_texel(unsigned width, unsigned x, unsigned y) {
    const unsigned morton = (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
                            ((x & 4) << 2) | ((y & 4) << 3);
    return ((y >> 3) * (width / 8) + (x >> 3)) * 64 + morton;
}

/* Coverage of the text at (x, y), 0..15; 0 outside the text. */
typedef unsigned (*mr_text_coverage)(unsigned label, int x, int y);

/* The 4x4 block holding pixel (x, y) of a texture `width` pixels wide. */
static inline uint8_t *mr_etc1a4_block(uint8_t *pixels, unsigned width, unsigned x, unsigned y) {
    const unsigned column = x / 4, row = y / 4;
    return pixels + (((row / 2) * (width / 8) + column / 2) * 4 + (row & 1) * 2 + (column & 1)) * 16;
}

/* Strongest coverage around (x, y): the text's outline. */
static inline unsigned mr_text_shadow(mr_text_coverage coverage, unsigned label, int x, int y) {
    unsigned shadow = 0;
    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
        const unsigned sample = coverage(label, x + dx, y + dy);
        if (sample > shadow) shadow = sample;
    }
    return shadow;
}

/* One base colour with the widest modifier table gives four levels: the
 * background fill, a dark outline, a soft edge and white ink. Paints the
 * opaque block whose top-left pixel is text pixel (x, y). */
static inline void mr_etc1a4_paint_text(uint8_t *block, uint32_t base, mr_text_coverage coverage,
                                        unsigned label, int x, int y) {
    uint32_t selectors = 0;
    for (unsigned column = 0; column < 4; ++column) for (unsigned row = 0; row < 4; ++row) {
        const unsigned ink = coverage(label, x + (int)column, y + (int)row);
        const unsigned bit = column * 4 + row;
        if (ink >= 11) selectors |= 1u << bit;
        else if (ink < 5)
            selectors |= (mr_text_shadow(coverage, label, x + (int)column, y + (int)row) >= 6 ? 0x10001u : 0x10000u) << bit;
    }
    for (unsigned i = 0; i < 8; ++i) block[i] = 0xff;
    for (unsigned i = 0; i < 4; ++i) {
        block[8 + i] = (uint8_t)(selectors >> (8 * i));
        block[12 + i] = (uint8_t)(base >> (8 * i));
    }
}

#endif