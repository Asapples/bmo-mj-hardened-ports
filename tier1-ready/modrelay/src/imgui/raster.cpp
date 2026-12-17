#include "raster.hpp"
#include <math.h>
#include <string.h>

namespace modrelay::imgui::raster {
namespace {

// ImGui keeps every texture's pixels in its ImTextureData: the renderer reads
// them there, and the texture's id is the ImTextureData itself.
struct Texture {
    const uint8_t* pixels;
    int width, height;
    bool alpha8;
};

Texture texture_of(ImTextureID id) {
    const auto* data = reinterpret_cast<const ImTextureData*>(static_cast<uintptr_t>(id));
    if (!data || !data->Pixels) return {nullptr, 1, 1, true};
    return {static_cast<const uint8_t*>(data->Pixels), data->Width, data->Height,
            data->Format == ImTextureFormat_Alpha8};
}

// x / 255 for x up to 255 * 255, without a division (the 3DS has none).
inline int div255(int x) {
    x += 128;
    return (x + (x >> 8)) >> 8;
}

// Colours as four 0..255 channels.
struct Colour {
    int r, g, b, a;
};

Colour unpack(ImU32 c) {
    return {int(c & 0xff), int((c >> 8) & 0xff), int((c >> 16) & 0xff), int(c >> 24)};
}

Colour texel(const Texture& t, float u, float v) {
    if (!t.pixels) return {255, 255, 255, 255};
    int x = int(u * t.width), y = int(v * t.height);
    x = x < 0 ? 0 : x >= t.width ? t.width - 1 : x;
    y = y < 0 ? 0 : y >= t.height ? t.height - 1 : y;
    if (t.alpha8) return {255, 255, 255, t.pixels[y * t.width + x]};
    const uint8_t* p = t.pixels + (y * t.width + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}

Colour modulate(Colour a, Colour b) {
    return {div255(a.r * b.r), div255(a.g * b.g), div255(a.b * b.b), div255(a.a * b.a)};
}

// Source over destination; the destination is premultiplied.
void blend(uint32_t& pixel, Colour c) {
    if (c.a <= 0) return;
    if (c.a >= 255) {
        pixel = uint32_t(c.r) | uint32_t(c.g) << 8 | uint32_t(c.b) << 16 | 0xff000000u;
        return;
    }
    const int keep = 255 - c.a;
    const int r = div255(c.r * c.a) + div255(int(pixel & 0xff) * keep);
    const int g = div255(c.g * c.a) + div255(int((pixel >> 8) & 0xff) * keep);
    const int b = div255(c.b * c.a) + div255(int((pixel >> 16) & 0xff) * keep);
    const int a = c.a + div255(int(pixel >> 24) * keep);
    pixel = uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | uint32_t(a) << 24;
}

struct Frame {
    const Target& target;
    Area clip;     // the command's clip rectangle, within the target
    Area covered;  // grows with everything drawn
    void cover(int x0, int y0, int x1, int y1) {
        if (x0 < covered.x0) covered.x0 = x0;
        if (y0 < covered.y0) covered.y0 = y0;
        if (x1 > covered.x1) covered.x1 = x1;
        if (y1 > covered.y1) covered.y1 = y1;
    }
};

// Pixel rows and columns whose centre lies in [from, to).
int first_pixel(float from) { return int(floorf(from + 0.5f)); }

// The two triangles of an axis-aligned quad (ImGui's PrimRect and PrimRectUV:
// corners a, b, c, d clockwise, indices a b c a c d), all one colour.
bool is_rectangle(const ImDrawVert* v, const ImDrawIdx* i) {
    if (i[3] != i[0] || i[4] != i[2]) return false;
    const ImDrawVert &a = v[i[0]], &b = v[i[1]], &c = v[i[2]], &d = v[i[5]];
    return a.col == b.col && a.col == c.col && a.col == d.col &&
           a.pos.y == b.pos.y && b.pos.x == c.pos.x && c.pos.y == d.pos.y && d.pos.x == a.pos.x &&
           a.uv.y == b.uv.y && b.uv.x == c.uv.x && c.uv.y == d.uv.y && d.uv.x == a.uv.x;
}

void fill_rectangle(Frame& frame, const Texture& texture, const ImDrawVert& a, const ImDrawVert& c,
                    ImVec2 offset) {
    const float x0 = a.pos.x - offset.x, y0 = a.pos.y - offset.y;
    const float x1 = c.pos.x - offset.x, y1 = c.pos.y - offset.y;
    const float left = x0 < x1 ? x0 : x1, right = x0 < x1 ? x1 : x0;
    const float top = y0 < y1 ? y0 : y1, bottom = y0 < y1 ? y1 : y0;
    int px0 = first_pixel(left), px1 = first_pixel(right), py0 = first_pixel(top), py1 = first_pixel(bottom);
    if (px0 < frame.clip.x0) px0 = frame.clip.x0;
    if (py0 < frame.clip.y0) py0 = frame.clip.y0;
    if (px1 > frame.clip.x1) px1 = frame.clip.x1;
    if (py1 > frame.clip.y1) py1 = frame.clip.y1;
    if (px1 <= px0 || py1 <= py0) return;
    frame.cover(px0, py0, px1, py1);
    const Colour colour = unpack(a.col);
    if (a.uv.x == c.uv.x && a.uv.y == c.uv.y) {
        // One colour: opaque fills are plain stores.
        const Colour plain = modulate(colour, texel(texture, a.uv.x, a.uv.y));
        const uint32_t opaque = uint32_t(plain.r) | uint32_t(plain.g) << 8 | uint32_t(plain.b) << 16 | 0xff000000u;
        for (int y = py0; y < py1; ++y) {
            uint32_t* row = frame.target.pixels + y * frame.target.stride;
            if (plain.a >= 255)
                for (int x = px0; x < px1; ++x) row[x] = opaque;
            else
                for (int x = px0; x < px1; ++x) blend(row[x], plain);
        }
        return;
    }
    // Textured (text): texel coordinates stepped in 16.16 fixed point.
    const float du = (c.uv.x - a.uv.x) / (x1 - x0) * texture.width;
    const float dv = (c.uv.y - a.uv.y) / (y1 - y0) * texture.height;
    const int32_t stepU = int32_t(du * 65536.f);
    const int32_t startU = int32_t((a.uv.x * texture.width + (px0 + 0.5f - x0) * du) * 65536.f);
    for (int y = py0; y < py1; ++y) {
        uint32_t* row = frame.target.pixels + y * frame.target.stride;
        int ty = int(a.uv.y * texture.height + (y + 0.5f - y0) * dv);
        ty = ty < 0 ? 0 : ty >= texture.height ? texture.height - 1 : ty;
        int32_t u = startU;
        for (int x = px0; x < px1; ++x, u += stepU) {
            int tx = u >> 16;
            tx = tx < 0 ? 0 : tx >= texture.width ? texture.width - 1 : tx;
            Colour sample{255, 255, 255, 255};
            if (!texture.pixels) {
            } else if (texture.alpha8) {
                sample.a = texture.pixels[ty * texture.width + tx];
                if (!sample.a) continue;
            } else {
                const uint8_t* p = texture.pixels + (ty * texture.width + tx) * 4;
                sample = {p[0], p[1], p[2], p[3]};
            }
            blend(row[x], modulate(colour, sample));
        }
    }
}

float edge(const ImVec2& a, const ImVec2& b, float x, float y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

void fill_triangle(Frame& frame, const Texture& texture, const ImDrawVert& va, const ImDrawVert& vb,
                   const ImDrawVert& vc, ImVec2 offset) {
    const ImVec2 a(va.pos.x - offset.x, va.pos.y - offset.y);
    const ImVec2 b(vb.pos.x - offset.x, vb.pos.y - offset.y);
    const ImVec2 c(vc.pos.x - offset.x, vc.pos.y - offset.y);
    const float area = edge(a, b, c.x, c.y);
    if (area == 0.f) return;
    const float minX = fminf(a.x, fminf(b.x, c.x)), maxX = fmaxf(a.x, fmaxf(b.x, c.x));
    const float minY = fminf(a.y, fminf(b.y, c.y)), maxY = fmaxf(a.y, fmaxf(b.y, c.y));
    int px0 = first_pixel(minX), px1 = first_pixel(maxX) + 1, py0 = first_pixel(minY), py1 = first_pixel(maxY) + 1;
    if (px0 < frame.clip.x0) px0 = frame.clip.x0;
    if (py0 < frame.clip.y0) py0 = frame.clip.y0;
    if (px1 > frame.clip.x1) px1 = frame.clip.x1;
    if (py1 > frame.clip.y1) py1 = frame.clip.y1;
    if (px1 <= px0 || py1 <= py0) return;
    const Colour ca = unpack(va.col), cb = unpack(vb.col), cc = unpack(vc.col);
    const bool flat = va.col == vb.col && va.col == vc.col && va.uv.x == vb.uv.x && va.uv.x == vc.uv.x &&
                      va.uv.y == vb.uv.y && va.uv.y == vc.uv.y;
    const Colour plain = modulate(ca, texel(texture, va.uv.x, va.uv.y));
    const float inverse = 1.f / area;
    bool drawn = false;
    for (int y = py0; y < py1; ++y) {
        uint32_t* row = frame.target.pixels + y * frame.target.stride;
        const float cy = y + 0.5f;
        for (int x = px0; x < px1; ++x) {
            const float cx = x + 0.5f;
            const float wa = edge(b, c, cx, cy) * inverse;
            const float wb = edge(c, a, cx, cy) * inverse;
            const float wc = 1.f - wa - wb;
            if (wa < 0.f || wb < 0.f || wc < 0.f) continue;
            drawn = true;
            if (flat) {
                blend(row[x], plain);
                continue;
            }
            const Colour vertex = {int(ca.r * wa + cb.r * wb + cc.r * wc), int(ca.g * wa + cb.g * wb + cc.g * wc),
                                   int(ca.b * wa + cb.b * wb + cc.b * wc), int(ca.a * wa + cb.a * wb + cc.a * wc)};
            const float u = va.uv.x * wa + vb.uv.x * wb + vc.uv.x * wc;
            const float v = va.uv.y * wa + vb.uv.y * wb + vc.uv.y * wc;
            blend(row[x], modulate(vertex, texel(texture, u, v)));
        }
    }
    if (drawn) frame.cover(px0, py0, px1, py1);
}

Area g_last{0, 0, 0, 0};
uint32_t g_lastHash;
// Bumped by every texture change, which the vertices do not show.
uint32_t g_textures;

// FNV-1a over what decides the pixels: vertices, indices, clips and textures.
uint32_t hash_bytes(uint32_t hash, const void* data, size_t size) {
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

uint32_t hash_frame(const ImDrawData* draw, const Target& target) {
    uint32_t hash = hash_bytes(2166136261u, &target, sizeof(target));
    hash = hash_bytes(hash, &g_textures, sizeof(g_textures));
    hash = hash_bytes(hash, &draw->DisplayPos, sizeof(draw->DisplayPos));
    for (const ImDrawList* list : draw->CmdLists) {
        hash = hash_bytes(hash, list->VtxBuffer.Data, size_t(list->VtxBuffer.Size) * sizeof(ImDrawVert));
        hash = hash_bytes(hash, list->IdxBuffer.Data, size_t(list->IdxBuffer.Size) * sizeof(ImDrawIdx));
        for (const ImDrawCmd& command : list->CmdBuffer) {
            hash = hash_bytes(hash, &command.ClipRect, sizeof(command.ClipRect));
            const ImTextureID texture = command.GetTexID();
            hash = hash_bytes(hash, &texture, sizeof(texture));
            hash = hash_bytes(hash, &command.ElemCount, sizeof(command.ElemCount));
        }
    }
    return hash;
}

}

void configure() {
    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "modrelay_raster";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
}

void update_textures(ImDrawData* draw) {
    if (!draw->Textures) return;
    for (ImTextureData* data : *draw->Textures) {
        if (data->Status == ImTextureStatus_WantCreate || data->Status == ImTextureStatus_WantUpdates) {
            ++g_textures;
            data->SetTexID(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(data)));
            data->SetStatus(ImTextureStatus_OK);
        } else if (data->Status == ImTextureStatus_WantDestroy && data->UnusedFrames > 0) {
            data->SetTexID(ImTextureID_Invalid);
            data->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

bool render(ImDrawData* draw, const Target& target, Area* covered) {
    const uint32_t hash = hash_frame(draw, target);
    *covered = g_last;
    if (hash == g_lastHash) return false;
    g_lastHash = hash;
    for (int y = g_last.y0; y < g_last.y1; ++y)
        memset(target.pixels + y * target.stride + g_last.x0, 0, size_t(g_last.x1 - g_last.x0) * 4);
    Frame frame{target, {0, 0, 0, 0}, {target.width, target.height, 0, 0}};
    const ImVec2 offset = draw->DisplayPos;
    for (const ImDrawList* list : draw->CmdLists) {
        const ImDrawVert* vertices = list->VtxBuffer.Data;
        const ImDrawIdx* indices = list->IdxBuffer.Data;
        for (const ImDrawCmd& command : list->CmdBuffer) {
            if (command.UserCallback) {
                if (command.UserCallback != ImDrawCallback_ResetRenderState) command.UserCallback(list, &command);
                continue;
            }
            Area clip{int(command.ClipRect.x - offset.x), int(command.ClipRect.y - offset.y),
                      int(ceilf(command.ClipRect.z - offset.x)), int(ceilf(command.ClipRect.w - offset.y))};
            if (clip.x0 < 0) clip.x0 = 0;
            if (clip.y0 < 0) clip.y0 = 0;
            if (clip.x1 > target.width) clip.x1 = target.width;
            if (clip.y1 > target.height) clip.y1 = target.height;
            if (clip.empty()) continue;
            frame.clip = clip;
            const Texture texture = texture_of(command.GetTexID());
            const ImDrawVert* v = vertices + command.VtxOffset;
            const ImDrawIdx* i = indices + command.IdxOffset;
            const ImDrawIdx* end = i + command.ElemCount;
            while (i + 3 <= end) {
                if (i + 6 <= end && is_rectangle(v, i)) {
                    fill_rectangle(frame, texture, v[i[0]], v[i[2]], offset);
                    i += 6;
                } else {
                    fill_triangle(frame, texture, v[i[0]], v[i[1]], v[i[2]], offset);
                    i += 3;
                }
            }
        }
    }
    g_last = frame.covered.empty() ? Area{0, 0, 0, 0} : frame.covered;
    *covered = g_last;
    return true;
}

}
