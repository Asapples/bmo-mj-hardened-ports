#ifndef MODRELAY_WORDS_H
#define MODRELAY_WORDS_H

/* Word-by-word copies for mods built without a C library (src/words.c).
 * Sizes are in bytes, multiples of four; the regions are word-aligned and do
 * not overlap. */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void mr_copy_words(void *to, const void *from, uint32_t bytes);
/* For shared memory another thread writes or reads. */
void mr_copy_shared_words(volatile void *to, const volatile void *from, uint32_t bytes);
void mr_zero_words(void *to, uint32_t bytes);

#ifdef __cplusplus
}
#endif
#endif
