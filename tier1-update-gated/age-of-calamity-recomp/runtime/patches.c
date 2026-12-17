// Code patch sets (recomp/patches.py, gen.py --patches). The generator lifts both the original and the replacement
// instructions of every patched site, and rt_patch_on[set] picks one when the site runs, so a set is switched at start
// without touching code, and also while the game runs (rt_patch_switch: the frame-limit setting of the menu). The sets,
// their environment switches and defaults, and the patch page come from the generated patches.h; without it (C
// generated without --patches) there are no sets and every site runs the original.
//
// The patch page is the first 4 KiB page after main's image, inside the module window memory.c reserved: replacement
// code reaches it with one adrp, as MacNativeGames' data page after main (games/totk/runtime/game_patches.c). Its
// layout belongs to the sets that use it (frame_rate.c: +0 the 30 Hz ratio, +4 the frame step in seconds, +8 the
// step in 60 Hz ticks).
// Contested sites: a site that two or more ordered sets patch (the mods' ExeFS patch files, tools/exefs_patches.py)
// tests one byte, rt_patch_pick[site], instead of each set's switch. rt_patch_picks fills it from the sets that are on
// and the ranks their owner gave them (mods.c: the Mods tab's position), so the load order decides which mod's code
// runs there, as it decides RomFS files and data writes. Adapted from totk-pc-recomp runtime/patches.c.
// Probe modes never call rt_patches_init: every set stays off.
#include "cfg.h"
#include "platform/platform.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"

#if __has_include("patches.h")
#include "patches.h"
#endif
#ifndef RT_PATCH_COUNT
#define RT_PATCH_COUNT 0
#endif
#ifndef RT_PATCH_PICK_COUNT
#define RT_PATCH_PICK_COUNT 0
#endif

uint8_t rt_patch_on[RT_PATCH_COUNT > 0 ? RT_PATCH_COUNT : 1];   // read by the generated C at every patched site
uint8_t rt_patch_pick[RT_PATCH_PICK_COUNT > 0 ? RT_PATCH_PICK_COUNT : 1];   // read at every contested site

#if RT_PATCH_COUNT
static const struct { const char *name, *env; int on; } sets[] = {
#define X(i, n, e, d) {#n, e, d},
    RT_PATCH_SETS(X)
#undef X
};
static void *page;
#endif

typedef struct { const int16_t *sets; int nsets; } Pick;   // a contested site's ordered sets, in the order its C tests
#if RT_PATCH_PICK_COUNT
#define X(i, m, o, ...) static const int16_t pick_sets_##i[] = {__VA_ARGS__};
RT_PATCH_PICKS(X)
#undef X
static const Pick picks[] = {
#define X(i, m, o, ...) {pick_sets_##i, (int)(sizeof pick_sets_##i / sizeof *pick_sets_##i)},
    RT_PATCH_PICKS(X)
#undef X
};
#endif
static uint16_t rank[RT_PATCH_COUNT > 0 ? RT_PATCH_COUNT : 1];   // rank + 1; 0 unranked

// The place in p's sets of the one that runs: on, the lowest rank, a tie to the later one; -1 when none is on.
#if RT_PATCH_PICK_COUNT
static int winner(const Pick *p) {
    int best = -1;
    unsigned best_key = 0;
    for (int j = 0; j < p->nsets; j++) {
        int s = p->sets[j];
        if (s < 0 || s >= RT_PATCH_COUNT || !rt_patch_on[s]) continue;
        unsigned key = rank[s] ? rank[s] : 0x10000u;
        if (best < 0 || key <= best_key) best = j, best_key = key;
    }
    return best;
}
#endif

// The picks of the contested sites set touches (every site for -1).
static void repick(int set) {
#if RT_PATCH_PICK_COUNT
    for (int i = 0; i < RT_PATCH_PICK_COUNT; i++) {
        int has = set < 0;
        for (int j = 0; !has && j < picks[i].nsets; j++) has = picks[i].sets[j] == set;
        if (has) __atomic_store_n(&rt_patch_pick[i], (uint8_t)(winner(&picks[i]) + 1), __ATOMIC_RELAXED);
    }
#else
    (void)set;
#endif
}

void rt_patch_rank(int set, int r) {
    if (set >= 0 && set < RT_PATCH_COUNT) rank[set] = (uint16_t)(r < 0 ? 1 : r > 0xFFFE ? 0xFFFF : r + 1);
}

void rt_patch_picks(void) {
    repick(-1);
#if RT_PATCH_PICK_COUNT
    for (int i = 0; i < RT_PATCH_PICK_COUNT; i++) {
        int w = rt_patch_pick[i] - 1;
        if (w >= 0) rt_log("patches: contested site %d: %s runs", i, sets[picks[i].sets[w]].name);
    }
#endif
}

void rt_patches_init(void) {
#if RT_PATCH_COUNT
    if (!plat_mem_commit(RT_PATCH_PAGE, 0x1000))
        rt_fatal("patches: cannot commit the patch page at %#llx", RT_PATCH_PAGE);
    page = (void *)(uintptr_t)RT_PATCH_PAGE;
    char list[512];
    size_t n = 0;
    list[0] = 0;
    for (int i = 0; i < RT_PATCH_COUNT; i++) {
        const char *e = cfg_get(sets[i].env);
        // a set with a row in the settings table takes its default from there; the generated default serves the rest
        rt_patch_on[i] = (uint8_t)(cfg_meta(sets[i].env) ? cfg_bool(sets[i].env) : e && *e ? strcmp(e, "0") != 0 : sets[i].on);
        n += (size_t)snprintf(list + n, sizeof list - n, "%s%s %s", i ? ", " : "", sets[i].name,
                              rt_patch_on[i] ? "on" : "off");
        if (n >= sizeof list) n = sizeof list - 1;
    }
    rt_log("patches: %s (page %#llx)", list, RT_PATCH_PAGE);
    rt_patch_picks();   // a set the environment switched on runs at its sites, unranked
#endif
}

int rt_patch_set(const char *name) {
#if RT_PATCH_COUNT
    for (int i = 0; i < RT_PATCH_COUNT; i++)
        if (!strcmp(sets[i].name, name)) return i;
#endif
    (void)name;
    return -1;
}

int rt_patch_enabled(int set) { return set >= 0 && set < RT_PATCH_COUNT && rt_patch_on[set]; }

void rt_patch_disable(int set) {
    if (set >= 0 && set < RT_PATCH_COUNT) rt_patch_on[set] = 0;
    repick(set);
}

void rt_patch_switch(int set, int on) {
    if (set < 0 || set >= RT_PATCH_COUNT) return;
    __atomic_store_n(&rt_patch_on[set], (uint8_t)(on != 0), __ATOMIC_RELAXED);
    repick(set);
}

// Switches off every set whose name starts with prefix (cheats.c: the code cheats, whose switches the settings keep
// even when their mod is off or gone; cheats_init switches the loaded ones on again).
void rt_patch_off_prefix(const char *prefix) {
#if RT_PATCH_COUNT
    size_t n = strlen(prefix);
    for (int i = 0; i < RT_PATCH_COUNT; i++)
        if (!strncmp(sets[i].name, prefix, n) && rt_patch_on[i]) rt_patch_switch(i, 0);
#else
    (void)prefix;
#endif
}
void *rt_patch_page(void) {
#if RT_PATCH_COUNT
    return page;
#else
    return NULL;
#endif
}
