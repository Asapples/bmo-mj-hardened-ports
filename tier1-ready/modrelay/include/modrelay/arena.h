#ifndef MODRELAY_ARENA_H
#define MODRELAY_ARENA_H

/* Allocator over one block of memory, for features that get a zone from the
 * game (ImGui). First fit over an address-ordered free list; freed blocks
 * merge with their free neighbours. Every block is a multiple of 16 bytes and
 * starts with a 16-byte header, which records where the block starts: an
 * aligned allocation keeps its leading gap and returns it when freed.
 * Not thread-safe. */
#include <stddef.h>
#include <stdint.h>

typedef struct mr_arena_block {
    size_t size;
    struct mr_arena_block* next;
} mr_arena_block;

typedef struct {
    mr_arena_block* free;
    size_t capacity;
    size_t used;
} mr_arena;

enum { MR_ARENA_GRAIN = 16 };

static inline uintptr_t mr_arena_align(uintptr_t value, size_t alignment) {
    return (value + alignment - 1) & ~(uintptr_t)(alignment - 1);
}

static inline void mr_arena_init(mr_arena* arena, void* base, size_t size) {
    const uintptr_t start = mr_arena_align((uintptr_t)base, MR_ARENA_GRAIN);
    const uintptr_t end = ((uintptr_t)base + size) & ~(uintptr_t)(MR_ARENA_GRAIN - 1);
    arena->free = 0;
    arena->capacity = arena->used = 0;
    if (!base || end <= start || end - start < 2 * MR_ARENA_GRAIN) return;
    arena->free = (mr_arena_block*)start;
    arena->free->size = arena->capacity = end - start;
    arena->free->next = 0;
}

/* alignment: a power of two; anything below 16 gives 16. */
static inline void* mr_arena_alloc(mr_arena* arena, size_t size, size_t alignment) {
    if (alignment < MR_ARENA_GRAIN) alignment = MR_ARENA_GRAIN;
    if (alignment & (alignment - 1) || size > arena->capacity) return 0;
    size = mr_arena_align(size ? size : 1, MR_ARENA_GRAIN);
    for (mr_arena_block** link = &arena->free; *link; link = &(*link)->next) {
        mr_arena_block* block = *link;
        const uintptr_t start = (uintptr_t)block, limit = start + block->size;
        const uintptr_t user = mr_arena_align(start + MR_ARENA_GRAIN, alignment);
        if (user + size > limit || user + size < user) continue;
        uintptr_t end = user + size;
        if (limit - end >= 2 * MR_ARENA_GRAIN) {
            mr_arena_block* rest = (mr_arena_block*)end;
            rest->size = limit - end;
            rest->next = block->next;
            *link = rest;
        } else {
            end = limit;
            *link = block->next;
        }
        size_t* header = (size_t*)(user - MR_ARENA_GRAIN);
        header[0] = user - start;
        header[1] = end - start;
        arena->used += end - start;
        return (void*)user;
    }
    return 0;
}

static inline void mr_arena_free(mr_arena* arena, void* pointer) {
    if (!pointer) return;
    const size_t* header = (const size_t*)((uintptr_t)pointer - MR_ARENA_GRAIN);
    mr_arena_block* block = (mr_arena_block*)((uintptr_t)pointer - header[0]);
    const size_t size = header[1];
    arena->used -= size;
    block->size = size;
    mr_arena_block* previous = 0;
    mr_arena_block* next = arena->free;
    while (next && next < block) {
        previous = next;
        next = next->next;
    }
    block->next = next;
    if (next && (uintptr_t)block + block->size == (uintptr_t)next) {
        block->size += next->size;
        block->next = next->next;
    }
    if (previous && (uintptr_t)previous + previous->size == (uintptr_t)block) {
        previous->size += block->size;
        previous->next = block->next;
    } else if (previous) {
        previous->next = block;
    } else {
        arena->free = block;
    }
}

#endif
