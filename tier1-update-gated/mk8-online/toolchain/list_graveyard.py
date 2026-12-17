"""Free retired command lists by their use, not after a fixed 20,000 lists (#206: memory growing per course).

nvn/cmdbuf.c copies every recorded command list into host memory and, once the list is retired (the game recorded
over its command memory, or finalized its pool), keeps it in a graveyard for GRAVE_DELAY = 20,000 newer lists
before freeing it. The bound counts lists, not bytes: a heavier course's lists are larger, and in a traced Grand
Prix those copies held 57-79 MB on the first course and 555-597 MB after the second loaded, the runtime's default
heap 356 -> 974 MB (MK8_MALLOC_SITES diagnostic build, runtime/mk8/support/malloc_sites.c).

Retired lists are still read: a call from another list, CopyCommands, the submission's fence scan, the prefetch scan
or the translation. Freeing them as soon as the translation had passed them crashed (0xc0000005 after 46 s). Every
read of a buried list is now recorded (a map of buried lists with its own leaf lock). In a four-race Grand Prix,
689,900 reads came 0-1,325 lists after retirement (98% under 256; none past 4,000).

The graveyard now frees a list once GRAVE_IDLE = 5,000 lists have been recorded since it was retired or last read,
and, with asynchronous translation, once the translator finished the newest item queued when it was retired. A
list read again after GRAVE_IDLE (a list retired by the estimate while still in use) is buried again instead of
freed, so it lives as long as it is read. MK8_TRACE_VRAM=1 adds the read ages to the command list report.
"""

MAP = '''// MK8 (toolchain/list_graveyard.py): buried lists by address: retirement and last read (list clock), and the
// newest translation ticket when retired. A leaf lock: no other lock is taken while it is held.
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#ifndef LOG  // (rt.h's, in the runtime; a test compiling this part alone may have none)
#define LOG(...) ((void)0)
#endif
#define MK8_GRAVE_MAP (1u << 18)
static struct { uintptr_t mem; uint64_t at, read, ticket; } mk8_grave_map[MK8_GRAVE_MAP];
static pthread_mutex_t mk8_grave_map_lock = PTHREAD_MUTEX_INITIALIZER;
static int mk8_grave_traced = -1;
static uint64_t mk8_grave_reads, mk8_grave_oldest, mk8_grave_ages[6];
static _Atomic uint64_t mk8_list_clock_now;
// (weak: defined by nvn/objects.c's translation queue; absent, the graveyard behaves as with synchronous translation)
extern uint64_t mk8_q_issued_ticket(void) __attribute__((weak));
extern uint64_t mk8_q_done_ticket(void) __attribute__((weak));
extern bool mk8_q_translating_async(void) __attribute__((weak));
static bool mk8_grave_async(void) { return mk8_q_translating_async && mk8_q_done_ticket && mk8_q_translating_async(); }
static uint32_t mk8_grave_slot(uintptr_t p) { return (uint32_t)((p >> 4) * 0x9E3779B97F4A7C15ull >> 46) & (MK8_GRAVE_MAP - 1); }
static uint32_t mk8_grave_find(uintptr_t p) {  // (map lock held) the slot of p, or the empty slot it would take
    uint32_t i = mk8_grave_slot(p);
    while (mk8_grave_map[i].mem && mk8_grave_map[i].mem != p) i = (i + 1) & (MK8_GRAVE_MAP - 1);
    return i;
}
static void mk8_grave_remember(uint8_t *mem, uint64_t at) {
    if (!mem) return;
    uint64_t ticket = mk8_q_issued_ticket ? mk8_q_issued_ticket() : 0;
    pthread_mutex_lock(&mk8_grave_map_lock);
    uint32_t i = mk8_grave_find((uintptr_t)mem);
    mk8_grave_map[i].mem = (uintptr_t)mem, mk8_grave_map[i].at = mk8_grave_map[i].read = at;
    mk8_grave_map[i].ticket = ticket;
    pthread_mutex_unlock(&mk8_grave_map_lock);
}
static void mk8_grave_forget(uint8_t *mem) {
    if (!mem) return;
    pthread_mutex_lock(&mk8_grave_map_lock);
    uint32_t i = mk8_grave_find((uintptr_t)mem);
    if (mk8_grave_map[i].mem) {  // backward-shift deletion keeps every other entry reachable
        uint32_t hole = i, j = i;
        for (;;) {
            j = (j + 1) & (MK8_GRAVE_MAP - 1);
            if (!mk8_grave_map[j].mem) break;
            uint32_t home = mk8_grave_slot(mk8_grave_map[j].mem);
            if (((j - home) & (MK8_GRAVE_MAP - 1)) >= ((j - hole) & (MK8_GRAVE_MAP - 1)))
                mk8_grave_map[hole] = mk8_grave_map[j], hole = j;
        }
        mk8_grave_map[hole].mem = 0;
    }
    pthread_mutex_unlock(&mk8_grave_map_lock);
}
void mk8_list_touch(uint64_t handle) {  // any reader of a list: a buried one is still in use
    if (!handle) return;
    pthread_mutex_lock(&mk8_grave_map_lock);
    uint32_t i = mk8_grave_find((uintptr_t)handle);
    if (mk8_grave_map[i].mem) {
        uint64_t now = atomic_load(&mk8_list_clock_now), age = now - mk8_grave_map[i].at;
        mk8_grave_map[i].read = now;
        if (mk8_grave_traced < 0) mk8_grave_traced = getenv("MK8_TRACE_VRAM") != NULL;
        if (mk8_grave_traced) {
            static const uint64_t limits[5] = {256, 1000, 4000, 10000, 20000};
            int k = 0;
            while (k < 5 && age >= limits[k]) k++;
            mk8_grave_ages[k]++, mk8_grave_reads++;
            if (age > mk8_grave_oldest) mk8_grave_oldest = age;
        }
    }
    pthread_mutex_unlock(&mk8_grave_map_lock);
}
void mk8_list_touch_report(void) {
    pthread_mutex_lock(&mk8_grave_map_lock);
    LOG("[mk8:vram] retired lists read again: %llu, oldest %llu lists after retirement; "
        "<256 %llu, <1k %llu, <4k %llu, <10k %llu, <20k %llu, more %llu\\n", (unsigned long long)mk8_grave_reads,
        (unsigned long long)mk8_grave_oldest, (unsigned long long)mk8_grave_ages[0], (unsigned long long)mk8_grave_ages[1],
        (unsigned long long)mk8_grave_ages[2], (unsigned long long)mk8_grave_ages[3], (unsigned long long)mk8_grave_ages[4],
        (unsigned long long)mk8_grave_ages[5]);
    pthread_mutex_unlock(&mk8_grave_map_lock);
}
// 0: free it; 1: still needed (stop); 2: read since retirement but idle long enough to be moved to the head
#define GRAVE_IDLE 5000
static int mk8_grave_state(uint8_t *mem, uint64_t clock) {
    pthread_mutex_lock(&mk8_grave_map_lock);
    uint32_t i = mk8_grave_find((uintptr_t)mem);
    uint64_t at = mk8_grave_map[i].mem ? mk8_grave_map[i].at : 0, read = mk8_grave_map[i].mem ? mk8_grave_map[i].read : 0;
    uint64_t ticket = mk8_grave_map[i].mem ? mk8_grave_map[i].ticket : 0;
    pthread_mutex_unlock(&mk8_grave_map_lock);
    if (clock - read <= GRAVE_IDLE) return read > at && clock - at > GRAVE_IDLE ? 2 : 1;
    if (mk8_grave_async() && mk8_q_done_ticket() < ticket) return 1;
    return 0;
}
'''
FREE = 'static void mk8_free_list(uint8_t *mem) {\n'
FREE_NEW = MAP + FREE + '    mk8_grave_forget(mem);  // MK8 (toolchain/list_graveyard.py)\n'
BURY = '    graveyard[grave_head++ % NGRAVE].at = list_clock;\n'
BURY_NEW = '    mk8_grave_remember(mem, list_clock);  // MK8 (toolchain/list_graveyard.py)\n' + BURY
CLOCK = '    list_clock++;\n'
CLOCK_NEW = CLOCK + '    atomic_store(&mk8_list_clock_now, list_clock);  // MK8 (toolchain/list_graveyard.py)\n'
DRAIN = ('    while (grave_tail < grave_head && list_clock - graveyard[grave_tail % NGRAVE].at > GRAVE_DELAY)\n'
         '        mk8_free_list(graveyard[grave_tail++ % NGRAVE].mem);')
DRAIN_NEW = '''    // MK8 (toolchain/list_graveyard.py): by use; a list still read goes back to the head
    while (grave_tail < grave_head) {
        uint8_t *mem = graveyard[grave_tail % NGRAVE].mem;
        int state = mk8_grave_state(mem, list_clock);
        if (state == 1) break;
        grave_tail++;
        if (state == 0) { mk8_free_list(mem); continue; }
        mk8_grave_remember(mem, list_clock);
        graveyard[grave_head % NGRAVE].mem = mem;
        graveyard[grave_head++ % NGRAVE].at = list_clock;
    }'''
COPY = '        for (uint64_t p = handles[i], guard = 0; guard < 1000000; guard++) {\n'
COPY_NEW = '        mk8_list_touch(handles[i]);  // MK8 (toolchain/list_graveyard.py)\n' + COPY
REPORT = 'void mk8_command_lifetime_report(void) {\n'
REPORT_NEW = REPORT + '    mk8_list_touch_report();  // MK8 (toolchain/list_graveyard.py)\n'
EXEC = 'static void exec_list(uint64_t handle, int depth) {\n'
SCAN = 'static void scan_list(uint64_t handle, int depth) {\n'
# (weak: a file compiled without nvn/cmdbuf.c, as some tests do, still links and simply reports nothing)
TOUCH = ('    extern void mk8_list_touch(uint64_t handle) __attribute__((weak));  // MK8 (toolchain/list_graveyard.py)\n'
         '    if (mk8_list_touch) mk8_list_touch(handle);\n')
FENCES = 'static int mk8_scan_fences(uint64_t p, int depth, NvnSync **out, int n, int cap) {\n'
FENCES_NEW = FENCES + ('    extern void mk8_list_touch(uint64_t handle) __attribute__((weak));  // MK8 (toolchain/list_graveyard.py)\n'
                       '    if (mk8_list_touch) mk8_list_touch(p);\n')
QUEUE = 'static uint64_t mk8_q_issued, mk8_q_done;'
TICKETS = '''// MK8 (toolchain/list_graveyard.py): the translation queue's progress for nvn/cmdbuf.c's graveyard.
uint64_t mk8_q_issued_ticket(void) { return __atomic_load_n(&mk8_q_issued, __ATOMIC_ACQUIRE); }
uint64_t mk8_q_done_ticket(void) { return __atomic_load_n(&mk8_q_done, __ATOMIC_ACQUIRE); }
bool mk8_q_translating_async(void) { return mk8_async_on(); }
'''


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Command list graveyard boundary changed: {old[:80]}')
    return text.replace(old, new)


def prepare(runtime):
    commands = runtime/'nvn/cmdbuf.c'
    text = commands.read_text(encoding='utf-8')
    for old, new in ((FREE, FREE_NEW), (BURY, BURY_NEW), (CLOCK, CLOCK_NEW), (DRAIN, DRAIN_NEW), (COPY, COPY_NEW),
                     (REPORT, REPORT_NEW)):
        text = replace(text, old, new)
    commands.write_text(text, encoding='utf-8')
    execute = runtime/'nvn/vulkan/exec.c'
    text = execute.read_text(encoding='utf-8')
    text = replace(text, EXEC, EXEC + TOUCH)
    text = replace(text, SCAN, SCAN + TOUCH)
    execute.write_text(text, encoding='utf-8')
    objects = runtime/'nvn/objects.c'
    text = objects.read_text(encoding='utf-8')
    on = text.find('static bool mk8_async_on(void) {')
    if text.count(QUEUE) != 1 or on < 0 or on > text.index(QUEUE):
        raise ValueError('Command list graveyard boundary changed: the translation queue (async_submit.py)')
    end = text.index('\n', text.index(QUEUE)) + 1  # in the queue's own section, right after its counters
    text = text[:end] + TICKETS + text[end:]
    objects.write_text(replace(text, FENCES, FENCES_NEW), encoding='utf-8')
