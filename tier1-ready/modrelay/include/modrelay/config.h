#ifndef MODRELAY_CONFIG_H
#define MODRELAY_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

#define MR_CONFIG_CAPACITY 192
#define MR_CONFIG_TEXT_SIZE 48
#define MR_CONFIG_ABI 2u
#define MR_CONFIG_MAGIC_0 0x4c52444du
#define MR_CONFIG_MAGIC_1 0x47464359u

/* Keys shared by the Hub and every mod. The mod defines these slots; the Hub
 * applies the profile values and reads the diagnostic ones. */
#define MR_NICKNAME_KEY "profile.nickname"
/* Nonzero while the Hub runs a session for this game. */
#define MR_SESSION_KEY "profile.session"
/* False when the running game version is not the one the mod supports. */
#define MR_GAME_COMPATIBLE_KEY "diagnostic.game_compatible"
/* True while the local player's pose is published. */
#define MR_POSE_VALID_KEY "diagnostic.pose_valid"

typedef enum mr_config_type {
    MR_CONFIG_BOOL = 1, MR_CONFIG_INT, MR_CONFIG_FLOAT, MR_CONFIG_STRING,
    MR_CONFIG_ENUM, MR_CONFIG_ACTION
} mr_config_type;

typedef union mr_config_value {
    uint32_t boolean;
    int32_t integer;
    float number;
    uint32_t action;
    char text[MR_CONFIG_TEXT_SIZE];
} mr_config_value;

/* Readback is published by the game. Requests occupy a distinct, write-only
 * range for the Hub. command_delta is relative to the corresponding slot. */
typedef struct mr_config_slot {
    uint32_t key, type, command_delta, consumed_revision, applied_sequence;
    mr_config_value applied;
} mr_config_slot;

typedef struct mr_config_command {
    uint32_t sequence;
    mr_config_value value;
} mr_config_command;

typedef struct mr_config_bus {
    uint32_t magic[2], abi, bytes, count, mod_id, reserved[2];
    mr_config_slot slots[MR_CONFIG_CAPACITY];
    mr_config_command commands[MR_CONFIG_CAPACITY];
} mr_config_bus;

#if defined(__cplusplus)
static_assert(sizeof(mr_config_slot) == 68);
static_assert(sizeof(mr_config_command) == 52);
static_assert(offsetof(mr_config_bus, slots) == 32);
static_assert(sizeof(mr_config_bus) == 23072);
#else
_Static_assert(sizeof(mr_config_slot) == 68, "Readback slot ABI");
_Static_assert(sizeof(mr_config_command) == 52, "Command slot ABI");
_Static_assert(offsetof(mr_config_bus, slots) == 32, "Readback bus ABI");
_Static_assert(sizeof(mr_config_bus) == 23072, "Configuration allocation ABI");
#endif

static inline uint32_t mr_config_hash(const char* text) {
    uint32_t hash = 2166136261u;
    while (*text) hash = (hash ^ (unsigned char)*text++) * 16777619u;
    return hash;
}

static inline uint32_t mr_config_load(const uint32_t* address) {
#if defined(_MSC_VER)
    return (uint32_t)_InterlockedCompareExchange((volatile long*)address, 0, 0);
#else
    return __atomic_load_n(address, __ATOMIC_ACQUIRE);
#endif
}

static inline void mr_config_store(uint32_t* address, uint32_t value) {
#if defined(_MSC_VER)
    _InterlockedExchange((volatile long*)address, (long)value);
#else
    __atomic_store_n(address, value, __ATOMIC_RELEASE);
#endif
}

static inline void mr_config_fence(void) {
#if defined(_MSC_VER)
    _ReadWriteBarrier();
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

static inline mr_config_value mr_config_bool(bool value) {
    mr_config_value result = {0};
    result.boolean = value;
    return result;
}

static inline mr_config_value mr_config_int(int32_t value) {
    mr_config_value result = {0};
    result.integer = value;
    return result;
}

static inline mr_config_value mr_config_float(float value) {
    mr_config_value result = {0};
    result.number = value;
    return result;
}

static inline bool mr_config_valid(uint32_t type, const mr_config_value* value) {
    switch (type) {
    case MR_CONFIG_BOOL: return value->boolean <= 1;
    case MR_CONFIG_INT: case MR_CONFIG_ENUM: case MR_CONFIG_ACTION: return true;
    case MR_CONFIG_FLOAT:
        return value->number >= -3.402823466e38F && value->number <= 3.402823466e38F;
    case MR_CONFIG_STRING:
        for (size_t i = 0; i < MR_CONFIG_TEXT_SIZE; ++i)
            if (!value->text[i]) return true;
        return false;
    default: return false;
    }
}

/* Use zero-initialized storage. Define the slots before exposing the bus. */
static inline void mr_config_init(mr_config_bus* bus, const char* mod_id) {
    mr_config_store(&bus->magic[0], 0);
    bus->magic[1] = MR_CONFIG_MAGIC_1;
    bus->abi = MR_CONFIG_ABI;
    bus->bytes = sizeof(*bus);
    bus->mod_id = mr_config_hash(mod_id);
    bus->reserved[0] = bus->reserved[1] = 0;
    bus->count = 0;
}

static inline mr_config_slot* mr_config_define(mr_config_bus* bus, const char* key,
                                                mr_config_type type, mr_config_value value) {
    const uint32_t hash = mr_config_hash(key);
    if (!*key || !hash || bus->count >= MR_CONFIG_CAPACITY || !mr_config_valid(type, &value) ||
        mr_config_load(&bus->magic[0])) return NULL;
    for (uint32_t i = 0; i < bus->count; ++i)
        if (bus->slots[i].key == hash) return NULL;
    const uint32_t index = bus->count++;
    mr_config_slot* slot = &bus->slots[index];
    slot->key = hash;
    slot->type = type;
    mr_config_command* command = &bus->commands[index];
    slot->command_delta = (uint32_t)((uintptr_t)command - (uintptr_t)slot);
    mr_config_store(&command->sequence, 0);
    slot->consumed_revision = slot->applied_sequence = 0;
    slot->applied = value;
    return slot;
}

static inline const mr_config_slot* mr_config_find(const mr_config_bus* bus, const char* key) {
    const uint32_t hash = mr_config_hash(key);
    for (uint32_t i = 0; bus && i < bus->count && i < MR_CONFIG_CAPACITY; ++i)
        if (bus->slots[i].key == hash) return &bus->slots[i];
    return NULL;
}

/* An on/off choice with its bit in the mod's selection mask. */
typedef struct mr_config_choice { const char* key; unsigned char bit; unsigned char selected; } mr_config_choice;

static inline bool mr_config_define_choices(mr_config_bus* bus, const mr_config_choice* choices, unsigned count) {
    for (unsigned i = 0; i < count; ++i)
        if (!mr_config_define(bus, choices[i].key, MR_CONFIG_BOOL, mr_config_bool(choices[i].selected)))
            return false;
    return true;
}

/* The Hub's session for this game, read from the MR_SESSION_KEY slot, or 0. */
static inline uint32_t mr_config_session(const mr_config_slot* slot) {
    return slot && slot->applied.integer > 0 ? (uint32_t)slot->applied.integer : 0;
}

static inline void mr_config_seal(mr_config_bus* bus) {
    mr_config_store(&bus->magic[0], MR_CONFIG_MAGIC_0);
}

static inline bool mr_config_take(mr_config_slot* slot, mr_config_value* value) {
    if (!slot || !slot->command_delta) return false;
    const mr_config_command* command = (const mr_config_command*)((uintptr_t)slot + slot->command_delta);
    const uint32_t revision = mr_config_load(&command->sequence);
    if (!revision || (revision & 1u) || revision == mr_config_load(&slot->consumed_revision)) return false;
    *value = command->value;
    mr_config_fence();
    if (revision != mr_config_load(&command->sequence)) return false;
    mr_config_store(&slot->consumed_revision, revision);
    return mr_config_valid(slot->type, value);
}

static inline void mr_config_publish(mr_config_slot* slot, mr_config_value value) {
    if (!slot || !mr_config_valid(slot->type, &value)) return;
    const uint32_t sequence = mr_config_load(&slot->applied_sequence);
    mr_config_store(&slot->applied_sequence, sequence + 1);
    mr_config_fence();
    slot->applied = value;
    mr_config_store(&slot->applied_sequence, sequence + 2);
}

#endif
