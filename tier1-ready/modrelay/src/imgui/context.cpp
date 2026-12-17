#include "context.hpp"
#include "memory.hpp"
#include <modrelay/imgui.hpp>

namespace modrelay::imgui {
namespace {

constexpr int MaxCallbacks = 8;
DrawCallback g_callbacks[MaxCallbacks];
int g_callbackCount;
bool g_ready;
float g_scale = 1.f;
// The style the scale applies to, and the scale applied.
ImGuiStyle g_baseStyle;
float g_applied;

void apply_scale(float base) {
    const float scale = g_scale * base;
    if (scale == g_applied) return;
    g_applied = scale;
    ImGuiStyle& style = ImGui::GetStyle();
    style = g_baseStyle;
    style.ScaleAllSizes(scale);
    style.FontScaleMain = scale;
}

}

bool add_draw(DrawCallback callback) {
    if (!callback || g_callbackCount == MaxCallbacks) return false;
    g_callbacks[g_callbackCount++] = callback;
    return true;
}

bool ready() { return g_ready; }

void set_scale(float scale) {
    if (scale > 0.f) g_scale = scale;
}

namespace context {

bool has_callbacks() { return g_callbackCount != 0; }

void create() {
    IMGUI_CHECKVERSION();
    ImGui::SetAllocatorFunctions([](size_t size, void*) { return memory::allocate(size, 16); },
                                 [](void* pointer, void*) { memory::release(pointer); });
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavSwapGamepadButtons = true;
    ImGui::StyleColorsDark();
    g_baseStyle = ImGui::GetStyle();
}

void limit_atlas(unsigned copies) {
    size_t used = 0, capacity = 0;
    memory::usage(&used, &capacity);
    if (!capacity || !copies) return;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    // While the atlas is rebuilt the old texture lives on beside the new one:
    // both, in every copy, take at most half the memory.
    const size_t pixels = capacity / 2 / (2 * copies) / (atlas->TexDesiredFormat == ImTextureFormat_Alpha8 ? 1 : 4);
    // ImGui grows the height up to the width, then the width.
    size_t width = 64;
    while ((width * 2) * (width * 2) / 2 <= pixels) width *= 2;
    const size_t height = width * width <= pixels ? width : width / 2;
    atlas->TexMaxWidth = int(width);
    atlas->TexMaxHeight = int(height);
    if (atlas->TexMinWidth > atlas->TexMaxWidth) atlas->TexMinWidth = atlas->TexMaxWidth;
    if (atlas->TexMinHeight > atlas->TexMaxHeight) atlas->TexMinHeight = atlas->TexMaxHeight;
}

void adjust_style(void (*adjust)(ImGuiStyle& style)) {
    adjust(g_baseStyle);
    g_applied = 0.f;
}

ImDrawData* frame(float width, float height, float scale, float delta, const input::Sample& sample) {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(width, height);
    io.DeltaTime = delta > 0.f ? delta : 1.f / 1000.f;
    apply_scale(scale);
    input::feed(sample);
    ImGui::NewFrame();
    input::after_new_frame();
    for (int i = 0; i < g_callbackCount; ++i) g_callbacks[i]();
    ImGui::Render();
    g_ready = true;
    return ImGui::GetDrawData();
}

}
}
