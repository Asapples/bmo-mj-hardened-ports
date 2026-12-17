#ifndef MODRELAY_MEMORY_BUS_H
#define MODRELAY_MEMORY_BUS_H

#include "config.h"
#include "players.h"
#include <string.h>

#define MR_BUS_ABI 1u
#define MR_BUS_MAGIC_0 0x4c52444du
#define MR_BUS_MAGIC_1 0x31535542u
#define MR_BUS_LIMIT (1024u * 1024u)
#define MR_BUS_LANES 16u
#define MR_BUS_KIND_LIMIT 0x00ffffffu
#define MR_BUS_HISTORY 3u

/* Fixed, pointer-free guest/host ABI. Mailbox zero is game -> Hub. Mailboxes
 * one through three are Hub -> game, one per occupied network peer slot. */
typedef struct mr_memory_bus {
    uint32_t magic[2], abi, bytes, mod_id, protocol, capacity, reserved;
} mr_memory_bus;

typedef struct mr_mailbox {
    uint32_t sequence, size, peer, kind;
} mr_mailbox;

typedef struct mr_message {
    uint32_t sequence, size, peer, kind;
} mr_message;

static inline uint32_t mr_bus_lane(const mr_memory_bus* bus) { return bus->reserved >> 16; }
static inline uint32_t mr_bus_aux_mask(const mr_memory_bus* bus) { return bus->reserved & 0xffffu; }

#define MR_BUS_BYTES(capacity) \
    (sizeof(mr_memory_bus) + (1u + MR_BUS_PEERS) * (sizeof(mr_mailbox) + (capacity)))
#define MR_BUS_BUFFERED_BYTES(capacity) \
    (MR_BUS_BYTES(capacity) + MR_BUS_PEERS * MR_BUS_HISTORY * (sizeof(mr_mailbox) + (capacity)))

static inline bool mr_bus_valid(const mr_memory_bus* bus) {
    return bus->magic[0] == MR_BUS_MAGIC_0 && bus->magic[1] == MR_BUS_MAGIC_1 &&
        bus->abi == MR_BUS_ABI && bus->mod_id && bus->protocol &&
        mr_bus_lane(bus) < MR_BUS_LANES && !(mr_bus_aux_mask(bus) & 1u) &&
        (!mr_bus_lane(bus) || !mr_bus_aux_mask(bus)) &&
        bus->capacity && bus->capacity <= MR_BUS_LIMIT && !(bus->capacity & 3u) &&
        (bus->bytes == MR_BUS_BYTES(bus->capacity) ||
         (!mr_bus_lane(bus) && bus->bytes == MR_BUS_BUFFERED_BYTES(bus->capacity)));
}

static inline bool mr_bus_init_channel(void* storage, size_t bytes, const char* mod_id,
                                      uint32_t protocol, uint32_t capacity,
                                      uint32_t lane, uint32_t aux_mask) {
    if (!storage || ((uintptr_t)storage & 3u) || !mod_id || !*mod_id || !protocol ||
        !capacity || capacity > MR_BUS_LIMIT || (capacity & 3u) || lane >= MR_BUS_LANES ||
        (aux_mask & ~0xfffeu) || (lane && aux_mask) ||
        bytes < MR_BUS_BYTES(capacity)) return false;
    mr_memory_bus* bus = (mr_memory_bus*)storage;
    mr_config_store(&bus->magic[0], 0);
    bus->magic[1] = MR_BUS_MAGIC_1;
    bus->abi = MR_BUS_ABI;
    const bool buffered = !lane && bytes == MR_BUS_BUFFERED_BYTES(capacity);
    bus->bytes = (uint32_t)(buffered ? bytes : MR_BUS_BYTES(capacity));
    bus->mod_id = mr_config_hash(mod_id);
    bus->protocol = protocol;
    bus->capacity = capacity;
    bus->reserved = (lane << 16) | aux_mask;
    // Callers provide zero-initialized storage or reset an existing bus
    // while no Hub is attached. Only mailbox headers need to be cleared.
    const unsigned count = 1 + MR_BUS_PEERS + (buffered ? MR_BUS_PEERS * MR_BUS_HISTORY : 0);
    for (unsigned i = 0; i < count; ++i) {
        mr_mailbox* slot = (mr_mailbox*)((uint8_t*)(bus + 1) +
            i * (sizeof(mr_mailbox) + capacity));
        slot->sequence = slot->size = slot->peer = slot->kind = 0;
    }
    mr_config_store(&bus->magic[0], MR_BUS_MAGIC_0);
    return true;
}

static inline size_t mr_bus_offset(uint32_t capacity, unsigned channel) {
    return sizeof(mr_memory_bus) + channel * (sizeof(mr_mailbox) + capacity);
}

static inline size_t mr_bus_history_offset(uint32_t capacity, unsigned peer_slot, uint32_t sequence) {
    const unsigned index = (sequence / 2u) % MR_BUS_HISTORY;
    return MR_BUS_BYTES(capacity) +
        (peer_slot * MR_BUS_HISTORY + index) * (sizeof(mr_mailbox) + capacity);
}

static inline uint32_t mr_bus_next(uint32_t sequence) {
    sequence = (sequence & ~1u) + 2u;
    return sequence ? sequence : 2u;
}

/* Split form of mr_bus_write for a writer that builds the payload in place.
 * The mailbox is unreadable between the two calls. The caller validates its
 * arguments as mr_bus_write does. */
static inline uint8_t* mr_bus_begin_write(mr_memory_bus* bus, unsigned channel) {
    mr_mailbox* slot = (mr_mailbox*)((uint8_t*)bus + mr_bus_offset(bus->capacity, channel));
    mr_config_store(&slot->sequence, mr_bus_next(mr_config_load(&slot->sequence)) - 1u);
    mr_config_fence();
    return (uint8_t*)(slot + 1);
}

static inline void mr_bus_end_write(mr_memory_bus* bus, unsigned channel, uint32_t peer,
                                    uint32_t kind, uint32_t size) {
    mr_mailbox* slot = (mr_mailbox*)((uint8_t*)bus + mr_bus_offset(bus->capacity, channel));
    slot->size = size;
    slot->peer = peer;
    slot->kind = kind;
    mr_config_store(&slot->sequence, mr_config_load(&slot->sequence) + 1u);
}

/* Each mailbox has one writer. This is a latest-value channel for continuous
 * snapshots. The payload format and kind values belong to the mod. A zero
 * length message on an inbox slot clears that peer. */
static inline bool mr_bus_write(mr_memory_bus* bus, unsigned channel, uint32_t peer,
                                uint32_t kind, const void* data, uint32_t size) {
    if (!bus || channel > MR_BUS_PEERS || size > bus->capacity ||
        (size && (!data || !kind || kind > MR_BUS_KIND_LIMIT)) || (!channel && (!size || peer)) ||
        (channel && size && !peer)) return false;
    uint8_t* target = mr_bus_begin_write(bus, channel);
    if (size) {
#if defined(MODRELAY_FREESTANDING_C)
        const uint8_t* source = (const uint8_t*)data;
        for (uint32_t i = 0; i < size; ++i) target[i] = source[i];
#else
        memcpy(target, data, size);
#endif
    }
    mr_bus_end_write(bus, channel, peer, kind, size);
    return true;
}

static inline bool mr_bus_read(const mr_memory_bus* bus, unsigned channel,
                               uint32_t last_sequence, mr_message* message,
                               void* data, uint32_t capacity) {
    if (!bus || !message || channel > MR_BUS_PEERS) return false;
    const mr_mailbox* slot = (const mr_mailbox*)((const uint8_t*)bus +
        mr_bus_offset(bus->capacity, channel));
    const uint32_t seq = mr_config_load(&slot->sequence);
    if (!seq || (seq & 1u) || seq == last_sequence) return false;
    const mr_message result = {seq, slot->size, slot->peer, slot->kind};
    if (result.size > bus->capacity || result.size > capacity ||
        (result.size && (!data || !result.kind))) return false;
    if (result.size) {
#if defined(MODRELAY_FREESTANDING_C)
        uint8_t* target = (uint8_t*)data;
        const uint8_t* source = (const uint8_t*)(slot + 1);
        for (uint32_t i = 0; i < result.size; ++i) target[i] = source[i];
#else
        memcpy(data, slot + 1, result.size);
#endif
    }
    mr_config_fence();
    if (mr_config_load(&slot->sequence) != seq) return false;
    *message = result;
    return true;
}

#endif
