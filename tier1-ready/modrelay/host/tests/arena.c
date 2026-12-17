#include <modrelay/arena.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

static size_t free_bytes(const mr_arena* arena, unsigned* blocks) {
    size_t total = 0;
    *blocks = 0;
    for (const mr_arena_block* block = arena->free; block; block = block->next) {
        // Ordered and never touching: neighbours always merge.
        if (block->next && (uintptr_t)block + block->size >= (uintptr_t)block->next) return (size_t)-1;
        total += block->size;
        ++*blocks;
    }
    return total;
}

int main(void) {
    enum { Size = 1 << 20 };
    unsigned char* memory = malloc(Size + 64);
    mr_arena arena;
    unsigned blocks;

    // An unaligned zone is trimmed to 16-byte bounds.
    mr_arena_init(&arena, memory + 3, Size);
    CHECK(arena.capacity == Size - 16 && arena.used == 0);
    CHECK(free_bytes(&arena, &blocks) == arena.capacity && blocks == 1);

    // Alignment, no overlap, and the content survives other allocations.
    void* page = mr_arena_alloc(&arena, 0x1000, 0x1000);
    void* small = mr_arena_alloc(&arena, 5, 0);
    void* wide = mr_arena_alloc(&arena, 1000, 64);
    CHECK(page && small && wide);
    CHECK(((uintptr_t)page & 0xfff) == 0 && ((uintptr_t)small & 15) == 0 && ((uintptr_t)wide & 63) == 0);
    memset(page, 0xa5, 0x1000);
    memset(small, 0x5a, 5);
    memset(wide, 0x3c, 1000);
    CHECK(((unsigned char*)page)[0xfff] == 0xa5 && ((unsigned char*)small)[4] == 0x5a);
    CHECK(free_bytes(&arena, &blocks) + arena.used == arena.capacity);

    // Freeing in any order merges everything back into one block.
    mr_arena_free(&arena, small);
    mr_arena_free(&arena, page);
    mr_arena_free(&arena, wide);
    CHECK(arena.used == 0 && free_bytes(&arena, &blocks) == arena.capacity && blocks == 1);

    // Too large, bad alignment, null free.
    CHECK(!mr_arena_alloc(&arena, Size, 16));
    CHECK(!mr_arena_alloc(&arena, 16, 24));
    mr_arena_free(&arena, NULL);

    // Random workload against a shadow table.
    void* pointers[256] = {0};
    size_t sizes[256] = {0};
    srand(7);
    for (int step = 0; step < 200000; ++step) {
        const int slot = rand() % 256;
        if (pointers[slot]) {
            for (size_t i = 0; i < sizes[slot]; ++i)
                CHECK(((unsigned char*)pointers[slot])[i] == (unsigned char)slot);
            mr_arena_free(&arena, pointers[slot]);
            pointers[slot] = NULL;
        } else {
            sizes[slot] = (size_t)(rand() % 6000);
            const size_t alignment = (size_t)1 << (rand() % 13);
            pointers[slot] = mr_arena_alloc(&arena, sizes[slot], alignment);
            if (pointers[slot]) {
                CHECK(((uintptr_t)pointers[slot] & (alignment - 1)) == 0);
                CHECK((unsigned char*)pointers[slot] >= memory &&
                      (unsigned char*)pointers[slot] + sizes[slot] <= memory + Size + 3);
                memset(pointers[slot], slot, sizes[slot]);
            }
        }
        if (step % 1000 == 0) CHECK(free_bytes(&arena, &blocks) + arena.used == arena.capacity);
    }
    for (int slot = 0; slot < 256; ++slot) mr_arena_free(&arena, pointers[slot]);
    CHECK(arena.used == 0 && free_bytes(&arena, &blocks) == arena.capacity && blocks == 1);

    free(memory);
    puts("arena: ok");
    return 0;
}
