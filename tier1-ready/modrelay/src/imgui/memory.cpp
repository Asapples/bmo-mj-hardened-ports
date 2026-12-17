#include "memory.hpp"
#include <modrelay/arena.h>
#include <modrelay/imgui.hpp>
#include <stdint.h>

#ifndef MODRELAY_IMGUI_HEAP
#define MODRELAY_IMGUI_HEAP 0x200000
#endif

namespace modrelay::imgui {
namespace {

AllocateFunction g_allocate;
FreeFunction g_free;
ZoneFunction g_zone;
mr_arena g_arena;
// Settled: the allocator, or an arena over the zone or the module heap.
bool g_settled;
bool g_unavailable;

#if MODRELAY_IMGUI_HEAP > 0
alignas(0x1000) uint8_t g_heap[MODRELAY_IMGUI_HEAP];
#endif

}

void set_allocator(AllocateFunction allocate, FreeFunction free) {
    if (g_settled || !allocate || !free) return;
    g_allocate = allocate;
    g_free = free;
}

void set_zone(ZoneFunction zone) {
    if (!g_settled) g_zone = zone;
}

namespace memory {

bool acquire() {
    if (g_settled) return true;
    if (g_allocate) return g_settled = true;
    void* base = nullptr;
    size_t size = 0;
    if (g_zone) {
        if (!g_zone(&base, &size)) return false;
    } else {
#if MODRELAY_IMGUI_HEAP > 0
        base = g_heap;
        size = sizeof(g_heap);
#endif
    }
    mr_arena_init(&g_arena, base, size);
    if (!g_arena.capacity) {
        g_unavailable = true;
        return false;
    }
    return g_settled = true;
}

bool unavailable() { return g_unavailable; }

void* allocate(size_t size, size_t alignment) {
    if (!g_settled) return nullptr;
    return g_allocate ? g_allocate(size, alignment) : mr_arena_alloc(&g_arena, size, alignment);
}

void usage(size_t* used, size_t* capacity) {
    const bool arena = g_settled && !g_allocate;
    *used = arena ? g_arena.used : 0;
    *capacity = arena ? g_arena.capacity : 0;
}

void release(void* pointer) {
    if (!pointer || !g_settled) return;
    if (g_free) g_free(pointer);
    else mr_arena_free(&g_arena, pointer);
}

}
}
