#ifndef MODRELAY_NAMEPLATE_H
#define MODRELAY_NAMEPLATE_H

/* Player names shown above remote players. The mod turns a UTF-8 name into
 * a triangle mesh from the baked Manrope atlas (assets/nameplate_font.S),
 * then draws that mesh with the game's own renderer. Coordinates are fixed
 * point, MR_NAME_COORD_SCALE units per pixel. */
#include <stddef.h>
#include <stdint.h>
#include "config.h"
#include "players.h"

#define MR_NAMES_MAGIC 0x314d414eu
#define MR_NAMES_VERSION 2u
#define MR_NAME_WIDTH 320u
#define MR_NAME_COORD_SCALE 64u
#define MR_NAME_MAX_Y (32u*MR_NAME_COORD_SCALE)
#define MR_NAME_VERTICES 4096u
#define MR_NAME_INDICES 12288u
typedef struct mr_nameplate_vertex { int16_t x,y; } mr_nameplate_vertex;
typedef struct mr_nameplate_frame {
    uint32_t seq,peer_lo,peer_hi,source_epoch,width,vertex_count,index_count;
    char name[52];
    mr_nameplate_vertex vertices[MR_NAME_VERTICES];
    uint16_t indices[MR_NAME_INDICES];
} mr_nameplate_frame;
typedef struct mr_nameplate_bus {
    uint32_t magic,version,size,control_seq,enabled,scale_percent;
    mr_nameplate_frame players[MR_BUS_PEERS];
} mr_nameplate_bus;
#ifdef __cplusplus
static_assert(sizeof(mr_nameplate_frame)==41040 && sizeof(mr_nameplate_bus)==123144,"Nameplate mesh ABI changed");
#else
_Static_assert(sizeof(mr_nameplate_frame)==41040 && sizeof(mr_nameplate_bus)==123144,"Nameplate mesh ABI changed");
#endif
/* Settings the renderer reads under control_seq. The mod writes them, from
 * its configuration bus, on the thread that renders. */
static inline void mr_nameplate_set(volatile mr_nameplate_bus *bus, uint32_t enabled, uint32_t scale_percent) {
    uint32_t sequence = (bus->control_seq & ~1u) + 2;
    bus->control_seq = sequence - 1;
    mr_config_fence();
    bus->enabled = enabled;
    bus->scale_percent = scale_percent;
    mr_config_fence();
    bus->control_seq = sequence;
}
static inline int mr_nameplate_mesh_valid(const mr_nameplate_frame *f) {
    if(!f->width || f->width>MR_NAME_WIDTH || f->vertex_count<3 || f->vertex_count>MR_NAME_VERTICES ||
       f->index_count<3 || f->index_count>MR_NAME_INDICES || f->index_count%3)return 0;
    for(uint32_t i=0;i<f->vertex_count;i++)
        if(f->vertices[i].x<0 || (uint32_t)f->vertices[i].x>f->width*MR_NAME_COORD_SCALE ||
           f->vertices[i].y<0 || (uint32_t)f->vertices[i].y>MR_NAME_MAX_Y)return 0;
    for(uint32_t i=0;i<f->index_count;i++)if(f->indices[i]>=f->vertex_count)return 0;
    return 1;
}

/* The baked Manrope outlines contain font geometry only. Received names never
 * supply coordinates or indices to the renderer. */
typedef struct {
    uint16_t codepoint, advance, vertex_count, index_count;
    uint32_t vertices, indices;
} mr_glyph;
typedef struct {
    uint32_t count;
    mr_glyph glyphs[];
} mr_glyph_atlas;
extern const mr_glyph_atlas mr_nameplate_atlas;

static inline const mr_glyph *mr_find_glyph(uint32_t codepoint) {
    unsigned first = 0, end = mr_nameplate_atlas.count;
    while (first < end) {
        unsigned mid = first + (end - first) / 2u;
        const mr_glyph *glyph = &mr_nameplate_atlas.glyphs[mid];
        if (codepoint < glyph->codepoint) end = mid;
        else if (codepoint > glyph->codepoint) first = mid + 1u;
        else return glyph;
    }
    return NULL;
}

static inline uint32_t mr_read_codepoint(const unsigned char **source, unsigned *left) {
    const unsigned char *p = *source;
    uint32_t first = *p++, value = first;
    --*left;
    unsigned more = 0;
    if (first < 0x80) { *source = p; return first; }
    if (first >= 0xc2 && first <= 0xdf) { more = 1; value &= 0x1f; }
    else if (first >= 0xe0 && first <= 0xef) { more = 2; value &= 0x0f; }
    else if (first >= 0xf0 && first <= 0xf4) { more = 3; value &= 0x07; }
    if (!more || more > *left) { *source = p; return '?'; }
    for (unsigned i = 0; i < more; ++i) {
        uint32_t byte = p[i];
        if ((byte & 0xc0) != 0x80) { *source = p; return '?'; }
        value = (value << 6) | (byte & 0x3f);
    }
    *source = p + more;
    *left -= more;
    const uint32_t minimum[] = {0, 0x80, 0x800, 0x10000};
    if (value < minimum[more] || value > 0x10ffff ||
        (value >= 0xd800 && value <= 0xdfff)) return '?';
    return value;
}

static inline int mr_nameplate_mesh(const char *utf8, mr_nameplate_frame *out) {
    const uint8_t *atlas = (const uint8_t *)&mr_nameplate_atlas;
    const unsigned char *next = (const unsigned char *)utf8;
    const mr_glyph *glyphs[47];
    const mr_glyph *fallback = mr_find_glyph('?');
    unsigned left = sizeof(glyphs) / sizeof(glyphs[0]);
    unsigned glyph_count = 0, vertices = 0, indices = 0;
    int x0 = 0, x1 = 0, y0 = 0, y1 = 0, pen = 0;
    if (!fallback) return 0;
    while (left && *next) {
        const mr_glyph *glyph = mr_find_glyph(mr_read_codepoint(&next, &left));
        if (!glyph) glyph = fallback;
        if (vertices + glyph->vertex_count > MR_NAME_VERTICES || indices + glyph->index_count > MR_NAME_INDICES)
            break;
        glyphs[glyph_count++] = glyph;
        const mr_nameplate_vertex *points = (const mr_nameplate_vertex *)(atlas + glyph->vertices);
        for (unsigned i = 0; i < glyph->vertex_count; ++i) {
            int x = pen + points[i].x, y = points[i].y;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        vertices += glyph->vertex_count;
        indices += glyph->index_count;
        pen += glyph->advance;
    }
    if (!indices) return 0;

    const int margin = MR_NAME_COORD_SCALE;
    const int max_width = (MR_NAME_WIDTH - 2u) * MR_NAME_COORD_SCALE;
    const int max_height = MR_NAME_MAX_Y - 2 * margin;
    float fit = 1.0f;
    if (x1 - x0 > max_width) fit = (float)max_width / (float)(x1 - x0);
    if (y1 - y0 > max_height) {
        float vertical = (float)max_height / (float)(y1 - y0);
        if (vertical < fit) fit = vertical;
    }
    int width = (int)((float)(x1 - x0) * fit) + 2 * margin;
    out->width = (uint32_t)(width + margin - 1) / MR_NAME_COORD_SCALE;
    out->vertex_count = vertices;
    out->index_count = indices;
    vertices = indices = 0;
    pen = 0;
    for (unsigned i = 0; i < glyph_count; ++i) {
        const mr_glyph *glyph = glyphs[i];
        const mr_nameplate_vertex *points = (const mr_nameplate_vertex *)(atlas + glyph->vertices);
        const uint8_t *elements = atlas + glyph->indices;
        for (unsigned j = 0; j < glyph->vertex_count; ++j) {
            out->vertices[vertices + j].x = (int16_t)((float)(pen + points[j].x - x0) * fit + margin);
            out->vertices[vertices + j].y = (int16_t)((float)(points[j].y - y0) * fit + margin);
        }
        for (unsigned j = 0; j < glyph->index_count; ++j)
            out->indices[indices + j] = (uint16_t)(vertices + elements[j]);
        vertices += glyph->vertex_count;
        indices += glyph->index_count;
        pen += glyph->advance;
    }
    return 1;
}

#endif
