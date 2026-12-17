#ifndef MODRELAY_RELAY_PROTOCOL_H
#define MODRELAY_RELAY_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MR_RELAY_MAGIC UINT32_C(0x4d524c31)
#define MR_RELAY_HEADER_SIZE 32u
#define MR_RELAY_SOURCE_KIND UINT32_C(0xfe000003)
#define MR_RELAY_PROFILE_KIND UINT32_C(0xfe000001)
/* A chat line: UTF-8 text, up to 512 bytes. */
#define MR_RELAY_CHAT_KIND UINT32_C(0xfe000002)
#define MR_RELAY_SOURCE_TITLE_MAX 47u

/* A lane payload may travel packed. Snapshots are mostly zero words, so the
 * packed form drops them: a big-endian original size, then for every eight
 * 4-byte chunks one mask byte followed by the chunks that hold a nonzero
 * byte. Bit i of the mask marks chunk i as present. The final chunk holds the
 * one to four trailing bytes. A sender packs only when it saves bytes. */
#define MR_RELAY_PACKED UINT32_C(0x80000000)
#define MR_RELAY_PACKED_PREFIX 4u

/* Lanes stay below 16, so a packed kind never collides with a reserved one. */
static inline bool mr_relay_packed(uint32_t kind) { return (kind >> 28) == 8u; }

/* One 4-byte chunk at any alignment, as a single load or store. Console
 * builds disable the built-in memcpy, so GCC is asked for it by name. */
#if defined(__GNUC__)
#define MR_RELAY_COPY4(to, from) __builtin_memcpy(to, from, 4)
#else
#define MR_RELAY_COPY4(to, from) memcpy(to, from, 4)
#endif
static inline uint32_t mr_relay_load(const uint8_t* p) { uint32_t w; MR_RELAY_COPY4(&w, p); return w; }
static inline void mr_relay_store(uint8_t* p, uint32_t w) { MR_RELAY_COPY4(p, &w); }

/* Returns the packed size, or zero when it exceeds limit. A whole group of
 * eight chunks with room for all of it skips the per-byte bounds checks:
 * snapshots are tens of kilobytes and a console packs one every frame. */
static inline uint32_t mr_relay_pack(const uint8_t* data, uint32_t size, uint8_t* out, uint32_t limit) {
    if (limit < MR_RELAY_PACKED_PREFIX) return 0;
    for (unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(size >> (24 - 8 * i));
    uint32_t used = MR_RELAY_PACKED_PREFIX, offset = 0;
    while (offset < size) {
        if (used == limit) return 0;
        uint8_t* mask = &out[used++];
        uint8_t bits = 0;
        if (size - offset >= 32 && limit - used >= 32) {
            for (unsigned bit = 0; bit < 8; ++bit, offset += 4) {
                const uint32_t w = mr_relay_load(data + offset);
                if (!w) continue;
                mr_relay_store(out + used, w);
                used += 4;
                bits |= (uint8_t)(1u << bit);
            }
            *mask = bits;
            continue;
        }
        for (unsigned bit = 0; bit < 8 && offset < size; ++bit) {
            const uint32_t chunk = size - offset < 4 ? size - offset : 4;
            uint8_t present = 0;
            for (uint32_t i = 0; i < chunk; ++i) present |= data[offset + i];
            if (present) {
                if (limit - used < chunk) return 0;
                for (uint32_t i = 0; i < chunk; ++i) out[used++] = data[offset + i];
                bits |= (uint8_t)(1u << bit);
            }
            offset += chunk;
        }
        *mask = bits;
    }
    return used;
}

/* Returns the original size of a well-formed packed payload, otherwise zero. */
static inline uint32_t mr_relay_unpacked_size(const uint8_t* data, uint32_t size) {
    if (size < MR_RELAY_PACKED_PREFIX) return 0;
    const uint32_t total = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
                           ((uint32_t)data[2] << 8) | data[3];
    uint32_t used = MR_RELAY_PACKED_PREFIX, offset = 0;
    while (offset < total) {
        if (used == size) return 0;
        const uint8_t mask = data[used++];
        for (unsigned bit = 0; bit < 8; ++bit) {
            const bool present = (mask >> bit) & 1u;
            if (offset == total) {
                if (present) return 0;
                continue;
            }
            const uint32_t chunk = total - offset < 4 ? total - offset : 4;
            if (present) {
                if (size - used < chunk) return 0;
                used += chunk;
            }
            offset += chunk;
        }
    }
    return used == size ? total : 0;
}

/* Expands a payload accepted by mr_relay_unpacked_size into total bytes. */
static inline void mr_relay_unpack(const uint8_t* data, uint8_t* out, uint32_t total) {
    uint32_t used = MR_RELAY_PACKED_PREFIX, offset = 0;
    while (offset < total) {
        const uint8_t mask = data[used++];
        if (total - offset >= 32) {
            for (unsigned bit = 0; bit < 8; ++bit, offset += 4) {
                if ((mask >> bit) & 1u) {
                    mr_relay_store(out + offset, mr_relay_load(data + used));
                    used += 4;
                } else {
                    mr_relay_store(out + offset, 0);
                }
            }
            continue;
        }
        for (unsigned bit = 0; bit < 8 && offset < total; ++bit) {
            const uint32_t chunk = total - offset < 4 ? total - offset : 4;
            const bool present = (mask >> bit) & 1u;
            for (uint32_t i = 0; i < chunk; ++i) out[offset + i] = present ? data[used + i] : 0;
            if (present) used += chunk;
            offset += chunk;
        }
    }
}

#endif
