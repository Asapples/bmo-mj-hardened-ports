#ifndef MODRELAY_RESEND_H
#define MODRELAY_RESEND_H

/* Large parts of a snapshot that rarely change (a model's materials, say) can
 * travel only when they do. Every snapshot carries their hash; the part itself
 * follows a change for a few snapshots, since a busy link sends only the
 * latest one, then once in a while for players who join later. The receiver
 * keeps the last part it got and reuses it while the hash matches. */
#include <stdint.h>

/* FNV-1a over `bytes` (a multiple of four) of word-aligned data, word by word. */
static inline uint32_t mr_hash_words(uint32_t hash, const void* data, uint32_t bytes) {
    const uint32_t* words = (const uint32_t*)data;
    for (uint32_t i = 0; i < bytes / 4; i++) hash = (hash ^ words[i]) * 16777619u;
    return hash;
}

typedef struct { uint32_t hash, repeats, age; } mr_resend;

/* Whether the snapshot about to be sent carries the part whose hash is `hash`:
 * on the `repeats` snapshots from a change, then one in `refresh`. */
static inline int mr_resend_due(mr_resend* r, uint32_t hash, uint32_t repeats, uint32_t refresh) {
    if (hash != r->hash) {
        r->hash = hash;
        r->repeats = repeats;
    }
    if (r->repeats) --r->repeats;
    else if (++r->age < refresh) return 0;
    r->age = 0;
    return 1;
}

#endif
