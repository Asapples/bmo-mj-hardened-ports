/* Version check before anything else runs. These functions are linked into
 * the title's code cave (.text.bootstrap.*): on Luma3DS nothing else of the
 * module is executable yet, so they call nothing outside it. */
#include <modrelay/native.h>

#define STARTUP __attribute__((section(".text.bootstrap.modrelay_startup")))

STARTUP uint32_t mr_3ds_fingerprint(const uint32_t (*ranges)[2], unsigned count) {
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < count; ++i)
        for (const volatile uint32_t* p = (const volatile uint32_t*)ranges[i][0];
             (uintptr_t)p < ranges[i][1]; ++p)
            hash = (hash ^ *p) * 16777619u;
    return hash;
}

STARTUP void mr_3ds_reject_game(uintptr_t config_address, uint32_t mod_id, uint32_t compatible_key) {
    volatile mr_config_bus* bus = (volatile mr_config_bus*)config_address;
    bus->magic[0] = 0;
    bus->magic[1] = MR_CONFIG_MAGIC_1;
    bus->abi = MR_CONFIG_ABI;
    bus->bytes = sizeof(*bus);
    bus->count = 1;
    bus->mod_id = mod_id;
    bus->reserved[0] = bus->reserved[1] = 0;
    volatile uint32_t* slot = (volatile uint32_t*)&bus->slots[0];
    for (unsigned i = 0; i < sizeof(bus->slots[0]) / 4; i++) slot[i] = 0;
    bus->slots[0].key = compatible_key;
    bus->slots[0].type = MR_CONFIG_BOOL;
    bus->slots[0].applied_sequence = 2;
    uint32_t zero = 0;  // The barrier inline: mr_config_fence may not be in the cave.
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 5" :: "r"(zero) : "memory");
    bus->magic[0] = MR_CONFIG_MAGIC_0;
}
