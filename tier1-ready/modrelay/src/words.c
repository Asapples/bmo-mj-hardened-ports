#include <modrelay/words.h>

/* Eight words per turn. On 32-bit ARM (the 3DS) they move as blocks
 * (ldm/stm), several times faster than single words for the large records
 * poses are. */
void mr_copy_words(void *to, const void *from, uint32_t bytes) {
    uint32_t *d = (uint32_t *)to; const uint32_t *s = (const uint32_t *)from;
    uint32_t n = bytes / 4;
    for (; n >= 8; n -= 8) {
#if defined(__arm__) && !defined(__thumb__)
        __asm__ volatile("ldmia %0!, {r3-r6}\n\tstmia %1!, {r3-r6}\n\t"
                         "ldmia %0!, {r3-r6}\n\tstmia %1!, {r3-r6}"
                         : "+r"(s), "+r"(d) : : "r3", "r4", "r5", "r6", "memory");
#else
        for (unsigned i = 0; i < 8; i++) d[i] = s[i];
        d += 8; s += 8;
#endif
    }
    for (uint32_t i = 0; i < n; i++) d[i] = s[i];
}

void mr_copy_shared_words(volatile void *to, const volatile void *from, uint32_t bytes) {
    volatile uint32_t *d = (volatile uint32_t *)to; const volatile uint32_t *s = (const volatile uint32_t *)from;
    for (uint32_t i = 0; i < bytes / 4; i++) d[i] = s[i];
}

void mr_zero_words(void *to, uint32_t bytes) {
    uint32_t *d = (uint32_t *)to;
    uint32_t n = bytes / 4;
    for (; n >= 8; n -= 8) {
#if defined(__arm__) && !defined(__thumb__)
        __asm__ volatile("mov r3, #0\n\tmov r4, #0\n\tmov r5, #0\n\tmov r6, #0\n\t"
                         "stmia %0!, {r3-r6}\n\tstmia %0!, {r3-r6}"
                         : "+r"(d) : : "r3", "r4", "r5", "r6", "memory");
#else
        for (unsigned i = 0; i < 8; i++) d[i] = 0;
        d += 8;
#endif
    }
    for (uint32_t i = 0; i < n; i++) d[i] = 0;
}
