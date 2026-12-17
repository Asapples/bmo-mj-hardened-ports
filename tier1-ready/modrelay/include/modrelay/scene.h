#ifndef MODRELAY_SCENE_H
#define MODRELAY_SCENE_H

/* Scenes and resources named by text in the game's data, as on the Switch. */
#include <stdint.h>

/* A non-empty, NUL-terminated resource name within `capacity` bytes, made of
 * letters, digits, '_', '-' and '.'. */
static inline int mr_resource_name(const char* text,unsigned capacity) {
    if(!text[0])return 0;
    for(unsigned i=0;i<capacity;i++) {
        unsigned char c=(unsigned char)text[i];
        if(!c)return 1;
        if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return 0;
    }
    return 0;
}
/* One identifier for a stage name (at most `capacity` bytes), room and layer. */
static inline uint32_t mr_scene_id(const char* stage,unsigned capacity,uint32_t room,uint32_t layer) {
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<capacity&&stage[i];i++)hash=(hash^(uint8_t)stage[i])*16777619u;
    hash=(hash^room)*16777619u;return (hash^layer)*16777619u;
}

#endif
