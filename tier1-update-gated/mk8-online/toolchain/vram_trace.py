"""Diagnostics for VRAM and save-file errors seen in long sessions.

VRAM: the dedicated GPU memory Windows reports rose by ~256 MB steps per new track (668, 932, 1189, 1453 MB in one
Grand Prix), the size of a Vulkan Memory Allocator block, so it counts reserved blocks, not what is in use.
MK8_TRACE_VRAM=1 logs, every 10 s: per device-local heap the bytes in blocks and in allocations, VMA's estimated
usage/budget (the allocator does not enable EXT_memory_budget), the vertex/index cache and the live game images; then the listed textures by the
frame of their last use (this second, this minute, older) with their memory, and the shapes of the older ones. Only
with the variable set is a texture's last use recorded (one store per lookup).

Save files: an automated Grand Prix ended with the game's own abort right after nn::fs::CreateDirectory; the
filesystem service did not log failures. Every failed IFileSystem command is now logged with its path and errno.
"""

STATS = '''    stat_feedback_copies = stat_upload_bytes = 0;
    {
        extern void vk_alias_stats(void);
        vk_alias_stats();
    }
'''
STATS_TRACED = STATS + '''    if (getenv("MK8_TRACE_VRAM")) {  // MK8 (toolchain/vram_trace.py): every fifth stats line (10 s)
        static int every;
        extern void mk8_vram_report(void);
        if (every++ % 5 == 0) mk8_vram_report();
    }
'''
REPORT = '''
// MK8 (toolchain/vram_trace.py)
void mk8_vram_report(void) {
    extern void mk8_descriptors_report(void);
    mk8_descriptors_report();
    VmaTotalStatistics st;
    vmaCalculateStatistics(g_vk.vma, &st);
    VmaBudget budget[VK_MAX_MEMORY_HEAPS];
    memset(budget, 0, sizeof budget);
    vmaGetHeapBudgets(g_vk.vma, budget);
    const VkPhysicalDeviceMemoryProperties *mp;
    vmaGetMemoryProperties(g_vk.vma, &mp);
    extern int mk8_live_textures(void);
    for (uint32_t i = 0; i < mp->memoryHeapCount; i++) {
        // (all heaps: the system-memory one holds the host-visible staging, rings and readback buffers)
        const VmaStatistics *s = &st.memoryHeap[i].statistics;
        LOG("[mk8:vram] heap %u: %.0f MB in %u blocks, %.0f MB used by %u allocations; VMA estimate %.0f of %.0f MB; "
            "vertex cache %.0f MB; %d live textures\\n", i, s->blockBytes / 1048576.0, s->blockCount,
            s->allocationBytes / 1048576.0, s->allocationCount, budget[i].usage / 1048576.0, budget[i].budget / 1048576.0,
            vc_bytes / 1048576.0, mk8_live_textures());
    }
    // (#206) Host memory: the driver's compiled pipelines and shader modules count in the process's private bytes,
    // not in any device heap above. Players on 8 GB report slow motion once the process passes ~3 GB.
    // (toolchain/shader_storage.py's growable tables count their entries)
    double glsl = 0;  // (translated shader sources the programs keep)
    for (uint32_t i = 0; i < prog_tab_capacity; i++) {
        const Prog *p = prog_tab[i].prog;
        if (!p) continue;
        const ShaderInfo *stages[3] = {p->vi, p->fi, p->gi};
        for (int s = 0; s < 3; s++)
            if (stages[s] && stages[s]->msl) glsl += (double)strlen(stages[s]->msl);
    }
    LOG("[mk8:vram] host: %u programs (%.0f MB of shader source), %u graphics pipelines, process private %.0f MB\\n",
        prog_tab_count, glsl / 1048576.0, pipe_tab_count, mk8_process_private_bytes() / 1048576.0);
    double guest_private, guest_mapped, host_private;
    mk8_process_split(&guest_private, &guest_mapped, &host_private);
    double default_heap, other_heaps;
    int heaps = mk8_process_heaps(&default_heap, &other_heaps);
    if (guest_private + guest_mapped + host_private > 0)
        LOG("[mk8:vram] committed: game window %.0f MB private + %.0f MB mapped, outside it %.0f MB private "
            "(default heap %.0f MB allocated, %d other heaps %.0f MB)\\n", guest_private / 1048576.0,
            guest_mapped / 1048576.0, host_private / 1048576.0, default_heap / 1048576.0, heaps - 1,
            other_heaps / 1048576.0);
    static int walks;
    if (walks++ % 3 == 0) {  // (every 30 s: the walk locks the heap)
        mk8_default_heap_sizes();
#ifdef MK8_MALLOC_SITES
        mk8_malloc_sites_report();  // (diagnostic build: runtime/mk8/support/malloc_sites.c)
#endif
    }
    extern void mk8_texture_age_report(void);
    static int every;
    if (every++ % 3 == 0) mk8_texture_age_report();  // (every 30 s)
}
'''
PRIVATE_BYTES = '''
// MK8 (toolchain/vram_trace.py): committed private memory of this process.
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
static double mk8_process_private_bytes(void) {
    PROCESS_MEMORY_COUNTERS_EX pmc = {.cb = sizeof pmc};
    return GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof pmc)
               ? (double)pmc.PrivateUsage : 0;
}
// Committed memory by owner: the game's own address window (rt.h GUEST_LO..GUEST_HI) and everything else
// (runtime and library heaps, the graphics driver, Vulkan host allocations).
static void mk8_process_split(double *guest_private, double *guest_mapped, double *host_private) {
    *guest_private = *guest_mapped = *host_private = 0;
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t at = 0;
    while (VirtualQuery((const void *)at, &mbi, sizeof mbi) == sizeof mbi) {
        uintptr_t lo = (uintptr_t)mbi.BaseAddress, hi = lo + mbi.RegionSize;
        bool guest = lo >= GUEST_LO && hi <= GUEST_HI;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE) *(guest ? guest_private : host_private) += mbi.RegionSize;
        else if (mbi.State == MEM_COMMIT && mbi.Type == MEM_MAPPED && guest) *guest_mapped += mbi.RegionSize;
        if (hi <= at) break;
        at = hi;
    }
}
#ifdef MK8_MALLOC_SITES
void mk8_malloc_sites_report(void);
#endif
// The default heap's busy blocks by size: how much of it is a few big buffers and how much many small records.
static void mk8_default_heap_sizes(void) {
    static const char *names[] = {"<4K", "4K-64K", "64K-1M", "1M-16M", ">=16M"};
    double bytes[5] = {0}, big[4] = {0};
    unsigned count[5] = {0};
    HANDLE heap = GetProcessHeap();
    if (!HeapLock(heap)) return;
    PROCESS_HEAP_ENTRY e = {0};
    static uint32_t mid[16384];  // (the 64K-1M block sizes, for their most common values)
    unsigned nmid = 0;
    while (HeapWalk(heap, &e)) {
        if (!(e.wFlags & PROCESS_HEAP_ENTRY_BUSY)) continue;
        double n = (double)e.cbData;
        if (n >= 65536 && n < 1048576 && nmid < 16384) mid[nmid++] = (uint32_t)e.cbData;
        int k = n < 4096 ? 0 : n < 65536 ? 1 : n < 1048576 ? 2 : n < 16777216 ? 3 : 4;
        bytes[k] += n, count[k]++;
        for (int i = 0; i < 4; i++)
            if (n > big[i]) { for (int j = 3; j > i; j--) big[j] = big[j - 1]; big[i] = n; break; }
    }
    HeapUnlock(heap);
    LOG("[mk8:vram] default heap blocks:");
    for (int k = 0; k < 5; k++) LOG(" %s %u (%.0f MB)", names[k], count[k], bytes[k] / 1048576.0);
    LOG("; largest %.1f %.1f %.1f %.1f MB\\n", big[0] / 1048576.0, big[1] / 1048576.0, big[2] / 1048576.0,
        big[3] / 1048576.0);
    // most common exact sizes among the 64K-1M blocks (insertion sort: a few thousand entries every 30 s)
    for (unsigned i = 1; i < nmid; i++) {
        uint32_t v = mid[i];
        unsigned j = i;
        while (j && mid[j - 1] > v) { mid[j] = mid[j - 1]; j--; }
        mid[j] = v;
    }
    uint32_t top[6] = {0}, topn[6] = {0};
    for (unsigned i = 0; i < nmid;) {
        unsigned j = i;
        while (j < nmid && mid[j] == mid[i]) j++;
        uint32_t n = j - i;
        for (int k = 0; k < 6; k++)
            if (n > topn[k]) {
                for (int m = 5; m > k; m--) top[m] = top[m - 1], topn[m] = topn[m - 1];
                top[k] = mid[i], topn[k] = n;
                break;
            }
        i = j;
    }
    LOG("[mk8:vram] common 64K-1M sizes:");
    for (int k = 0; k < 6 && topn[k]; k++) LOG(" %u x %u", topn[k], top[k]);
    LOG("\\n");
}
// Bytes allocated in the process's default heap (the runtime's malloc) and in the other heaps (drivers, libraries).
static int mk8_process_heaps(double *default_heap, double *other_heaps) {
    *default_heap = *other_heaps = 0;
    HANDLE heaps[128], own = GetProcessHeap();
    DWORD n = GetProcessHeaps(128, heaps);
    if (n > 128) n = 128;
    for (DWORD i = 0; i < n; i++) {
        HEAP_SUMMARY hs = {.cb = sizeof hs};
        if (HeapSummary(heaps[i], 0, &hs)) *(heaps[i] == own ? default_heap : other_heaps) += (double)hs.cbAllocated;
    }
    return (int)n;
}
#else
static void mk8_process_split(double *guest_private, double *guest_mapped, double *host_private) {
    *guest_private = *guest_mapped = *host_private = 0;  // (Windows only)
}
static int mk8_process_heaps(double *default_heap, double *other_heaps) {
    *default_heap = *other_heaps = 0;
    return 0;
}
static void mk8_default_heap_sizes(void) {}
#include <unistd.h>
static double mk8_process_private_bytes(void) {  // (resident set: /proc/self/statm field 2, in pages)
    FILE *f = fopen("/proc/self/statm", "r");
    unsigned long size = 0, resident = 0;
    if (f) { if (fscanf(f, "%lu %lu", &size, &resident) != 2) resident = 0; fclose(f); }
    return (double)resident * (double)sysconf(_SC_PAGESIZE);
}
#endif
'''
LIVE = '''static void live_remove(TexBackend *b) {'''
LIVE_COUNT = '''int mk8_unlisted_images(uint64_t *bytes);
int mk8_live_textures(void) {  // MK8 (toolchain/vram_trace.py): allocated images, not retired backend records
    int n = 0;
    for (int i = 0; i < g_nlive; i++) {
        TexBackend *b = g_live[i]->backend;
        if (b && b->mem) n++;
    }
    uint64_t bytes = 0;
    return n + mk8_unlisted_images(&bytes);
}
static int mk8_vram_traced(void) {
    static int on = -1;
    if (on < 0) on = getenv("MK8_TRACE_VRAM") != NULL;
    return on;
}
// Live textures by their last use; the older ones by shape (MK8_TRACE_VRAM, translation thread).
void mk8_texture_age_report(void) {
    uint64_t now = renderer_present_count();
    uint64_t count[3] = {0}, bytes[3] = {0};
    struct { uint32_t w, h, fmt, layers; uint64_t n, bytes; } shapes[256];
    int nshapes = 0;
    int listed = 0;
    for (int i = 0; i < g_nlive; i++) {
        TexBackend *b = g_live[i]->backend;
        if (!b || !b->mem) continue;
        VmaAllocationInfo info;
        vmaGetAllocationInfo(g_vk.vma, b->mem, &info);
        uint64_t age = now > b->mk8_used ? now - b->mk8_used : 0;
        int k = age <= 60 ? 0 : age <= 3600 ? 1 : 2;
        count[k]++;
        bytes[k] += info.size;
        if (k != 2) continue;
        {
            if (listed < 16 && info.size >= (4u << 20)) {
                listed++;
                NvnTexture *t = g_live[i];
                LOG("[mk8:vram]   older texture storage %llx %ux%u, %llu bytes; refs %u commands %u finalized %u aliases %d\\n",
                    (unsigned long long)t->addr, b->width, b->height, (unsigned long long)info.size,
                    __atomic_load_n(&t->mk8_refs, __ATOMIC_RELAXED),
                    __atomic_load_n(&t->mk8_command_refs, __ATOMIC_RELAXED),
                    __atomic_load_n(&t->mk8_finalized, __ATOMIC_RELAXED), b->refs);
            }
        }
        int s = 0;
        while (s < nshapes && !(shapes[s].w == b->width && shapes[s].h == b->height && shapes[s].fmt == (uint32_t)b->format &&
                                shapes[s].layers == b->layers)) s++;
        if (s == nshapes && nshapes < (int)(sizeof shapes / sizeof shapes[0]))
            shapes[nshapes++] = (typeof(shapes[0])){b->width, b->height, (uint32_t)b->format, b->layers, 0, 0};
        if (s < nshapes) { shapes[s].n++; shapes[s].bytes += info.size; }
    }
    LOG("[mk8:vram] listed textures used this second: %llu (%.0f MB); this minute: %llu (%.0f MB); older: %llu (%.0f MB)\\n",
        (unsigned long long)count[0], bytes[0] / 1048576.0, (unsigned long long)count[1], bytes[1] / 1048576.0,
        (unsigned long long)count[2], bytes[2] / 1048576.0);
    uint64_t unlisted_bytes = 0;
    int unlisted = mk8_unlisted_images(&unlisted_bytes);
    LOG("[mk8:vram] shared images without original owner: %d (%.0f MB)\\n", unlisted, unlisted_bytes / 1048576.0);
    extern void mk8_command_lifetime_report(void);
    mk8_command_lifetime_report();
    for (int s = 0; s < nshapes; s++)
        if (shapes[s].bytes >= (4u << 20))
            LOG("[mk8:vram]   older: %ux%u vk format %u x%u layers: %llu textures, %.0f MB\\n", shapes[s].w, shapes[s].h,
                shapes[s].fmt, shapes[s].layers, (unsigned long long)shapes[s].n, shapes[s].bytes / 1048576.0);
}
''' + LIVE
UNLISTED = '''
// The first owner can be finalized while another texture still references the backend (no g_live entry).
int mk8_unlisted_images(uint64_t *bytes) {
    int n = 0;
    for (unsigned k = 0; k < ALIAS_BUCKETS; k++) {
        for (Alias *a = g_alias[k]; a; a = a->next) {
            TexBackend *b = a->b;
            if (b->reg || !b->mem) continue;
            VmaAllocationInfo info;
            vmaGetAllocationInfo(g_vk.vma, b->mem, &info);
            *bytes += info.size;
            n++;
        }
    }
    return n;
}
'''
USE = '''static TexBackend *tex_backend(NvnTexture *t) {
    TexBackend *b = t->backend;
    if (b) {
'''
USED = USE + '''        if (mk8_vram_traced()) b->mk8_used = renderer_present_count();  // MK8 (toolchain/vram_trace.py)
'''
FIELD = '''    int refs;  // texture objects sharing it (aliases of the same storage: textures.c tex_backend)
'''
FIELDED = FIELD + '''    uint64_t mk8_used;  // MK8 (toolchain/vram_trace.py): frame of the last lookup, with MK8_TRACE_VRAM
'''

POOL = '''NVN(nvnMemoryPoolFinalize) {
    NvnPool *p = HOST(NvnPool, A(0));
'''
POOL_TRACED = POOL + '''    if (p && getenv("MK8_TRACE_VRAM"))  // MK8 (toolchain/vram_trace.py)
        LOG("[mk8:vram] pool finalized: storage %llx size %llx\\n", (unsigned long long)p->storage, (unsigned long long)p->size);
'''

COMMAND_REF = '''// MK8 (toolchain/vram_trace.py): distinguish recorded references from descriptors/game ownership.
static void mk8_trace_command_ref(NvnTexture *t, int delta) {
    static __thread int on = -1;
    if (on < 0) on = getenv("MK8_TRACE_VRAM") != NULL;
    if (!on || !t) return;
    if (delta > 0) __atomic_fetch_add(&t->mk8_command_refs, 1, __ATOMIC_RELAXED);
    else if (!__atomic_fetch_sub(&t->mk8_command_refs, 1, __ATOMIC_RELAXED))
        FATAL("Command reference diagnostic underflow\\n");
}
'''
COMMAND_REPORT = '''
void mk8_command_lifetime_report(void) {
    uint64_t active = 0, retired, clock;
    pthread_mutex_lock(&list_lock);
    for (unsigned i = 0; i < LIST_BUCKETS; i++)
        for (ListInfo *l = list_buckets[i]; l; l = l->next) active++;
    retired = grave_head - grave_tail;
    clock = list_clock;
    pthread_mutex_unlock(&list_lock);
    LOG("[mk8:vram] command lists: %llu active, %llu retired, clock %llu\\n",
        (unsigned long long)active, (unsigned long long)retired, (unsigned long long)clock);
}
'''

FS_END = '''    default: LOG("[fs] IFileSystem cmd %u (ok)\\n", req->cmd);
    }
}

static Service *open_host_fs('''
FS_LOGGED = '''    default: LOG("[fs] IFileSystem cmd %u (ok)\\n", req->cmd);
    }
    if (resp->result) {  // MK8 (toolchain/vram_trace.py): a failure the game may abort on
        static int logged;
        if (logged++ < 200) LOG("[fs] IFileSystem cmd %u %s -> result %#x (errno %d)\\n", req->cmd, p, resp->result, errno);
    }
}

static Service *open_host_fs('''


CREATED = '    b->format = vf;\n    b->width = tw; b->height = th; b->depth = depth; b->layers = layers; b->levels = levels; b->samples = samples;\n'
# Large images as they are made (16 MB and up): what fills the heap when a track loads at a high internal resolution.
CREATED_TRACED = CREATED + '''    if (getenv("MK8_TRACE_VRAM")) {  // MK8 (toolchain/vram_trace.py)
        VmaAllocationInfo info;
        vmaGetAllocationInfo(g_vk.vma, b->mem, &info);
        if (info.size >= (16u << 20))
            LOG("[mk8:vram] image %.0f MB at %llx frame %llu: nvn %ux%ux%u fmt %#x target %u levels %u samples %u flags %#x "
                "-> %ux%ux%u x%u%s\\n", info.size / 1048576.0, (unsigned long long)t->addr,
                (unsigned long long)renderer_present_count(), t->width, t->height, t->depth, t->format, t->target, t->levels, t->samples, t->flags,
                tw, th, depth, layers, b->scalable ? " scaled" : "");
    }
'''


def prepare(runtime):
    from texture_lifetime import replace
    exec_c = runtime/'nvn/vulkan/exec.c'
    text = exec_c.read_text(encoding='utf-8')
    if text.count(STATS) != 1 or text.count('static uint64_t vc_bytes;') != 1:
        raise ValueError('Renderer statistics boundary changed upstream')
    exec_c.write_text(text.replace(STATS, STATS_TRACED) + PRIVATE_BYTES + REPORT, encoding='utf-8')
    textures = runtime/'nvn/vulkan/textures.c'
    text = textures.read_text(encoding='utf-8')
    if text.count(LIVE) != 1 or text.count(USE) != 1 or text.count(CREATED) != 1:
        raise ValueError('Live texture list boundary changed upstream')
    text = text.replace(LIVE, LIVE_COUNT).replace(USE, USED).replace(CREATED, CREATED_TRACED)
    textures.write_text(text + UNLISTED, encoding='utf-8')
    header = runtime/'nvn/vulkan/vk.h'
    text = header.read_text(encoding='utf-8')
    if text.count(FIELD) != 1:
        raise ValueError('Texture backend boundary changed upstream')
    header.write_text(text.replace(FIELD, FIELDED), encoding='utf-8')
    objects = runtime/'nvn/objects.c'
    text = objects.read_text(encoding='utf-8')
    if text.count(POOL) != 1:
        raise ValueError('Memory pool boundary changed upstream')
    text = text.replace(POOL, POOL_TRACED)
    # Cópias guest compartilham a única referência de Initialize; descritores/comandos mantêm as suas.
    text = replace(text, 'if (t) { game_texture_final(t->addr); mk8_texture_release(t); }',
                   'if (t && !__atomic_exchange_n(&t->mk8_finalized, 1, __ATOMIC_ACQ_REL)) '
                   '{ game_texture_final(t->addr); mk8_texture_release(t); }')
    for kind in ('Texture', 'Sampler'):
        text = replace(text, f'NVN(nvn{kind}PoolFinalize) {{\n',
                       f'NVN(nvn{kind}PoolFinalize) {{\n    if (getenv("MK8_TRACE_VRAM")) LOG("[mk8:vram] {kind}PoolFinalize %llx\\n", (unsigned long long)A(0));\n')
    objects.write_text(text, encoding='utf-8')
    nvn = runtime/'nvn/nvn.h'
    nvn.write_text(replace(nvn.read_text(encoding='utf-8'), '    unsigned mk8_refs;',
                          '    unsigned mk8_refs;\n    unsigned mk8_command_refs, mk8_finalized;  // MK8 VRAM diagnostics'), encoding='utf-8')
    commands = runtime/'nvn/cmdbuf.c'
    text = commands.read_text(encoding='utf-8')
    text = replace(text, 'static void mk8_command_texture(', COMMAND_REF + '\nstatic void mk8_command_texture(')
    text = replace(text, '    refs->textures[refs->count++] = mk8_texture_retain(t);',
                   '    refs->textures[refs->count++] = mk8_texture_retain(t);\n    mk8_trace_command_ref(t, 1);')
    text = replace(text, '''            for (unsigned i = 0; i < r->mk8_textures->count; i++)
                mk8_texture_release(r->mk8_textures->textures[i]);''', '''            for (unsigned i = 0; i < r->mk8_textures->count; i++) {
                mk8_trace_command_ref(r->mk8_textures->textures[i], -1);
                mk8_texture_release(r->mk8_textures->textures[i]);
            }''')
    commands.write_text(text + COMMAND_REPORT, encoding='utf-8')
    fs = runtime/'services/fs.c'
    text = fs.read_text(encoding='utf-8')
    if text.count(FS_END) != 1:
        raise ValueError('Filesystem service boundary changed upstream')
    fs.write_text(text.replace(FS_END, FS_LOGGED), encoding='utf-8')
