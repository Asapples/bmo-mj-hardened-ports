#pragma once
// The Hub's typefaces, Cinzel (titles) and Manrope (text), both SIL Open Font
// License: the build copies their licences next to the mod. Switch mods with
// ImGui hold them (backends/switch/imgui/fonts.s); 3DS mods hold Manrope only,
// cut down to Latin text (backends/3ds/imgui/fonts.S).
#include <stddef.h>

extern "C" const unsigned char modrelay_font_cinzel[], modrelay_font_cinzel_end[];
extern "C" const unsigned char modrelay_font_manrope[], modrelay_font_manrope_end[];

namespace modrelay::ui::fonts {

struct Data {
    const void* data;
    size_t size;
};
inline Data cinzel() { return {modrelay_font_cinzel, size_t(modrelay_font_cinzel_end - modrelay_font_cinzel)}; }
inline Data manrope() { return {modrelay_font_manrope, size_t(modrelay_font_manrope_end - modrelay_font_manrope)}; }

}
