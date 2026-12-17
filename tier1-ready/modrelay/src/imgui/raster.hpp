#pragma once
// Software renderer for ImGui, for platforms that draw it with the CPU (3DS).
// It draws ImGui's frame into an overlay of premultiplied RGBA pixels
// (0xAABBGGRR), which the platform then blends over the game's screen.
//
// Most of ImGui is axis-aligned rectangles (text, frames, fills): they take a
// span filler; the rest (rounded corners, anti-aliased edges, circles) goes
// through a triangle rasterizer with interpolated colour and texture.
#include <imgui.h>
#include <stdint.h>

namespace modrelay::imgui::raster {

struct Target {
    uint32_t* pixels;
    int width, height;
    int stride;  // pixels per row
};

// Pixel rectangle, max exclusive.
struct Area {
    int x0, y0, x1, y1;
    bool empty() const { return x1 <= x0 || y1 <= y0; }
};

// After context::create: the renderer's flags, and a one-byte font atlas.
void configure();
// Answers ImGui's texture requests; the textures stay in ImGui's memory.
void update_textures(ImDrawData* draw);
// Draws the frame into the target, after clearing the area drawn last time,
// and gives the area now covered, which the platform blends. Returns false
// when the frame is the same as last time: the target already holds it.
bool render(ImDrawData* draw, const Target& target, Area* covered);

}
