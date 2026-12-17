#ifndef MODRELAY_DRAW_DISTANCE_H
#define MODRELAY_DRAW_DISTANCE_H

/* Draw distance setting, from the mod's configuration to its render hooks:
 * a percentage applied to the distances the engine compares, read under seq. */
#include "config.h"

#define MR_DISTANCE_MAGIC 0x31545344u /* DST1 */
#define MR_DISTANCE_VERSION 1u
#define MR_DISTANCE_MIN 100u
#define MR_DISTANCE_MAX 500u

typedef struct mr_distance_bus { uint32_t magic, version, size, seq, scale_percent; } mr_distance_bus;

static inline int mr_distance_supported(const volatile mr_distance_bus *b) {
    return b->magic == MR_DISTANCE_MAGIC && b->version == MR_DISTANCE_VERSION && b->size == sizeof(*b);
}
static inline int mr_distance_valid(uint32_t percent) {
    return percent >= MR_DISTANCE_MIN && percent <= MR_DISTANCE_MAX;
}
/* Scaling only a consumed register preserves the engine's per-actor/per-scene defaults. */
static inline uint32_t mr_distance_scaled_bits(uint32_t bits, uint32_t percent) {
    if (percent == 100 || !mr_distance_valid(percent) || (bits & 0x80000000u) || !bits || bits >= 0x49742400u) return bits;
    union { uint32_t bits; float value; } v; v.bits = bits; v.value *= ((float)percent / 100.0f); return v.bits;
}
static inline void mr_distance_init(volatile mr_distance_bus *bus) {
    bus->magic = 0; bus->version = MR_DISTANCE_VERSION; bus->size = sizeof(*bus); bus->seq = 0; bus->scale_percent = 100;
    mr_config_fence(); bus->magic = MR_DISTANCE_MAGIC;
}
/* bits scaled by the current setting; unchanged before init or during a write. */
static inline uint32_t mr_distance_scale(const volatile mr_distance_bus *bus, uint32_t bits) {
    if (!mr_distance_supported(bus)) return bits;
    const uint32_t seq = bus->seq; mr_config_fence(); const uint32_t percent = bus->scale_percent; mr_config_fence();
    if ((seq & 1) || seq != bus->seq) return bits;
    return mr_distance_scaled_bits(bits, percent);
}
static inline void mr_distance_set(volatile mr_distance_bus *bus, uint32_t percent) {
    uint32_t sequence = (bus->seq & ~1u) + 2;
    bus->seq = sequence - 1;
    mr_config_fence();
    bus->scale_percent = percent;
    mr_config_fence();
    bus->seq = sequence;
}

#endif
