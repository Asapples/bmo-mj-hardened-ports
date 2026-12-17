// (#236) Course music off: the course streams (Audio/Resource/Stream/pBGM_*.bfstm, including a track pack's) are
// served with their sample data zeroed while they are read from the RomFS (services/fs.c rix_read, toolchain/
// course_music.py). Headers, loop points and lengths stay intact, so streaming, timing and online play are unchanged;
// menus, results, effects and voices keep playing. Only PCM and DSP ADPCM streams are touched: zero ADPCM frames decode
// to silence. The setting applies to the next chunk the game streams.
#include "rt.h"
#include "platform.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

extern bool mk8_course_music_enabled(void);

enum { MUSIC_SLOTS = 1024, HEADER = 0x100 };
// One slot per stream file, keyed by its index path pointer (stable for the RomFS index lifetime).
static struct { const char *path; uint64_t start, end; } g_slots[MUSIC_SLOTS];
static atomic_flag g_lock = ATOMIC_FLAG_INIT;

static bool course_stream(const char *path) {
    static const char folder[] = "Audio/Resource/Stream/pBGM_";
    size_t n = strlen(path);
    return !strncmp(path, folder, sizeof folder - 1) && n > 6 && !strcmp(path + n - 6, ".bfstm");
}

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// The silenced byte range of a little-endian BFSTM: its DATA block after the block header. [0,0) when unsupported.
void mk8_course_music_range(const uint8_t *h, size_t size, uint64_t file_size, uint64_t *start, uint64_t *end) {
    *start = *end = 0;
    if (size < 0x20 || memcmp(h, "FSTM", 4) || h[4] != 0xFF || h[5] != 0xFE) return;
    unsigned sections = u16(h + 0x10);
    if (sections > 8 || 0x14 + 12 * (size_t)sections > size) return;
    uint64_t info = 0, data = 0, data_size = 0;
    for (unsigned i = 0; i < sections; i++) {
        const uint8_t *e = h + 0x14 + 12 * i;
        if (u16(e) == 0x4000) info = u32(e + 4);
        if (u16(e) == 0x4002) data = u32(e + 4), data_size = u32(e + 8);
    }
    if (!info || info + 16 > size || memcmp(h + info, "INFO", 4) || u16(h + info + 8) != 0x4100) return;
    uint64_t stream = info + 8 + u32(h + info + 12);
    if (stream >= size || h[stream] > 2) return;  // 0 PCM8, 1 PCM16, 2 DSP ADPCM; never Opus or other codecs
    if (data_size < 8 || data + data_size > file_size) return;
    *start = data + 8, *end = data + data_size;
}

static void range_for(const char *path, int fd, uint64_t file_size, uint64_t *start, uint64_t *end) {
    *start = *end = 0;
    size_t slot = ((uintptr_t)path >> 4) % MUSIC_SLOTS;
    while (atomic_flag_test_and_set_explicit(&g_lock, memory_order_acquire)) {}
    for (size_t i = 0; i < MUSIC_SLOTS; i++) {
        size_t k = (slot + i) % MUSIC_SLOTS;
        if (g_slots[k].path == path) {
            *start = g_slots[k].start, *end = g_slots[k].end;
            atomic_flag_clear_explicit(&g_lock, memory_order_release);
            return;
        }
        if (!g_slots[k].path) { slot = k; break; }
    }
    atomic_flag_clear_explicit(&g_lock, memory_order_release);
    uint8_t h[HEADER];
    ssize_t n = pread(fd, h, sizeof h, 0);
    if (n > 0) mk8_course_music_range(h, (size_t)n, file_size, start, end);
    if (!*end) LOG("[mk8:music] %s keeps its sound (unsupported stream)\n", path);
    while (atomic_flag_test_and_set_explicit(&g_lock, memory_order_acquire)) {}
    if (!g_slots[slot].path) g_slots[slot].path = path, g_slots[slot].start = *start, g_slots[slot].end = *end;
    atomic_flag_clear_explicit(&g_lock, memory_order_release);
}

// dst holds [offset, offset + length) of the file at path, just read from fd.
void mk8_course_music_filter(const char *path, int fd, uint64_t file_size, uint8_t *dst, uint64_t offset,
                             uint64_t length) {
    if (mk8_course_music_enabled() || !path || !course_stream(path)) return;
    uint64_t start, end;
    range_for(path, fd, file_size, &start, &end);
    uint64_t a = offset > start ? offset : start, b = offset + length < end ? offset + length : end;
    if (a < b) memset(dst + (a - offset), 0, b - a);
}
