#pragma once
// ImGui's context and frame, shared by the platform renderers: the renderer
// only supplies memory, screen size, timing and input, then draws the result.
#include "input.hpp"
#include <imgui.h>

namespace modrelay::imgui::context {

bool has_callbacks();
// Once memory::acquire succeeded: context, configuration and style.
void create();
// The font atlas grows with the glyphs and sizes drawn, and ImGui cannot
// survive running out of memory (it would build the new texture on a null
// block). After create, once the atlas's format is set: the atlas grows no
// further than the SDK's memory allows, given the copies of a texture the
// renderer keeps in it (its pixels, and its GPU copy when that comes from the
// same memory). A full atlas then makes room by dropping the sizes no longer
// drawn. Nothing with the mod's own allocator, whose limits are its own.
void limit_atlas(unsigned copies);
// Changes the style the scale applies to, for a platform's own look.
void adjust_style(void (*adjust)(ImGuiStyle& style));
// NewFrame, the mod's callbacks, Render. scale: the platform's size for
// ImGui's defaults on this screen, before the mod's set_scale.
ImDrawData* frame(float width, float height, float scale, float delta, const input::Sample& sample);

}
