#ifndef MODRELAY_PROFILE_H
#define MODRELAY_PROFILE_H
#include <stdint.h>

#define MR_PROFILE_MAGIC_0 0x4c52444du
#define MR_PROFILE_MAGIC_1 0x464f5250u
#define MR_PROFILE_ABI 1u
#define MR_PROFILE_LIMIT (64u * 1024u)

typedef struct mr_profile_header {
    uint32_t magic[2], abi, mod_id, json_bytes;
} mr_profile_header;
#endif
