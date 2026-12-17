// Live heap bytes by allocation site, for the diagnostic build (runtime/mk8/support/malloc_sites.h, #206).
// Built into every runtime but empty unless MK8_MALLOC_SITES is defined; never part of a release package.
#ifdef MK8_MALLOC_SITES
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"

#define SITES 8192
#define PTRS (1u << 22)  // live allocations tracked (open addressing, backward-shift deletion)
typedef struct { const char *file; int line; uint64_t bytes, count, made; } Site;
typedef struct { uintptr_t pointer; uint32_t site; uint64_t size; } Entry;
static Site sites[SITES];
static Entry *entries;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t site_of(const char *file, int line) {  // (lock held)
    uint32_t h = (uint32_t)(((uintptr_t)file >> 3) * 2654435761u ^ (uint32_t)line * 40503u) & (SITES - 1);
    for (uint32_t n = 0; n < SITES; n++, h = (h + 1) & (SITES - 1)) {
        if (sites[h].file == file && sites[h].line == line) return h;
        if (!sites[h].file) { sites[h].file = file, sites[h].line = line; return h; }
    }
    return 0;  // (full: counted with whatever is in slot 0)
}
static uint32_t slot_of(uintptr_t p) { return (uint32_t)((p >> 4) * 0x9E3779B97F4A7C15ull >> 42) & (PTRS - 1); }

static void track(void *pointer, size_t size, const char *file, int line) {
    if (!pointer) return;
    pthread_mutex_lock(&lock);
    if (!entries) entries = calloc(PTRS, sizeof *entries);  // (libc's: this unit has no macros)
    if (entries) {
        uint32_t s = site_of(file, line), i = slot_of((uintptr_t)pointer);
        while (entries[i].pointer && entries[i].pointer != (uintptr_t)pointer) i = (i + 1) & (PTRS - 1);
        if (entries[i].pointer) {  // (freed by code without the macros, then handed out again)
            sites[entries[i].site].bytes -= entries[i].size;
            sites[entries[i].site].count--;
        }
        entries[i] = (Entry){(uintptr_t)pointer, s, size};
        sites[s].bytes += size, sites[s].count++, sites[s].made++;
    }
    pthread_mutex_unlock(&lock);
}
static void untrack(void *pointer) {
    if (!pointer) return;
    pthread_mutex_lock(&lock);
    if (entries) {
        uint32_t i = slot_of((uintptr_t)pointer);
        while (entries[i].pointer && entries[i].pointer != (uintptr_t)pointer) i = (i + 1) & (PTRS - 1);
        if (entries[i].pointer) {
            sites[entries[i].site].bytes -= entries[i].size;
            sites[entries[i].site].count--;
            // backward-shift deletion keeps every remaining key reachable from its home slot
            uint32_t hole = i, j = i;
            for (;;) {
                j = (j + 1) & (PTRS - 1);
                if (!entries[j].pointer) break;
                uint32_t home = slot_of(entries[j].pointer);
                if (((j - home) & (PTRS - 1)) >= ((j - hole) & (PTRS - 1))) entries[hole] = entries[j], hole = j;
            }
            entries[hole] = (Entry){0};
        }
    }
    pthread_mutex_unlock(&lock);
}

void *mk8_site_malloc(size_t size, const char *file, int line) {
    void *p = malloc(size);
    track(p, size, file, line);
    return p;
}
void *mk8_site_calloc(size_t count, size_t size, const char *file, int line) {
    void *p = calloc(count, size);
    track(p, count * size, file, line);
    return p;
}
void *mk8_site_realloc(void *pointer, size_t size, const char *file, int line) {
    void *p = realloc(pointer, size);
    if (p || !size) untrack(pointer);
    track(p, size, file, line);
    return p;
}
char *mk8_site_strdup(const char *text, const char *file, int line) {
    char *p = text ? strdup(text) : NULL;
    track(p, p ? strlen(p) + 1 : 0, file, line);
    return p;
}
void mk8_site_free(void *pointer) {
    untrack(pointer);
    free(pointer);
}

// The sites holding the most live bytes (MK8_TRACE_VRAM's report, every 30 s).
void mk8_malloc_sites_report(void) {
    enum { TOP = 16 };
    Site top[TOP] = {0};
    pthread_mutex_lock(&lock);
    for (uint32_t i = 0; i < SITES; i++) {
        if (!sites[i].file) continue;
        for (int k = 0; k < TOP; k++)
            if (sites[i].bytes > top[k].bytes) {
                memmove(&top[k + 1], &top[k], (TOP - 1 - k) * sizeof *top);
                top[k] = sites[i];
                break;
            }
    }
    pthread_mutex_unlock(&lock);
    for (int k = 0; k < TOP && top[k].file; k++) {
        const char *name = strrchr(top[k].file, '/'), *back = strrchr(top[k].file, '\\');
        if (back > name) name = back;
        LOG("[mk8:malloc] %s:%d %.1f MB in %llu blocks (%llu made)\n", name ? name + 1 : top[k].file, top[k].line,
            top[k].bytes / 1048576.0, (unsigned long long)top[k].count, (unsigned long long)top[k].made);
    }
}
#endif
