// resend.h: the hash and the send schedule of a part that travels only when it changes.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include <modrelay/resend.h>

int main(void) {
    // FNV-1a over words, as mods already hashed them.
    uint32_t words[37];
    for (unsigned i = 0; i < 37; i++) words[i] = (uint32_t)rand() * 2654435761u;
    uint32_t expected = 2166136261u ^ 5u;
    for (unsigned i = 0; i < 37; i++) expected = (expected ^ words[i]) * 16777619u;
    assert(mr_hash_words(2166136261u ^ 5u, words, sizeof words) == expected);
    assert(mr_hash_words(7, words, 0) == 7);
    // Chained over two blocks: the same as over both at once.
    assert(mr_hash_words(mr_hash_words(1, words, 20 * 4), words + 20, 17 * 4) == mr_hash_words(1, words, sizeof words));

    // The schedule against a reference: `repeats` sends from each change, then one in `refresh`.
    mr_resend r = {0};
    uint32_t sent_hash = 0, repeats = 0, age = 0;
    unsigned sends = 0;
    for (unsigned frame = 0; frame < 1000; frame++) {
        uint32_t hash = frame < 300 ? 0x11 : frame < 301 ? 0x22 : frame < 700 ? 0x33 : 0;
        int included = 1;
        if (hash != sent_hash) {
            sent_hash = hash;
            repeats = 6;
        }
        if (repeats) --repeats;
        else if (++age < 30) included = 0;
        if (included) age = 0;
        int due = mr_resend_due(&r, hash, 6, 30);
        assert(due == included);
        sends += (unsigned)due;
        if (frame < 6 || (frame >= 301 && frame < 307)) assert(due);
        if (frame >= 6 && frame < 35) assert(!due);
    }
    assert(sends < 120);
    // A refresh of 1 sends every time.
    mr_resend every = {0};
    for (unsigned i = 0; i < 50; i++) assert(mr_resend_due(&every, 9, 0, 1));
    puts("RESEND_OK");
    return 0;
}
