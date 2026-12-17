// The SDK's ImGui in a 4 MB heap, as SS HD's and TotK's, the way the Switch
// renderer keeps its font atlas: Alpha8, its GPU copy in the same memory.
// Text drawn at many sizes keeps adding glyphs; the atlas must stay small
// enough to be rebuilt inside the heap. Out of memory, ImGui would build its
// new texture on a null block.
#include <imgui/context.hpp>
#include <imgui/memory.hpp>
#include <modrelay/imgui.hpp>
#include <stdio.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

namespace imgui = modrelay::imgui;

namespace {
int g_frame;
bool g_failed;

void draw() {
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({1280, 720});
    ImGui::Begin("text");
    // Four new sizes a frame, each with the whole Latin set.
    for (int i = 0; i < 4; ++i) {
        ImGui::PushFont(nullptr, 10.f + float((g_frame * 4 + i) % 90));
        ImGui::TextUnformatted("ABCDEFGHIJKLMNOPQRSTUVWXYZ abcdefghijklmnopqrstuvwxyz 0123456789 !?.,;:'\"()[]{}<>+-*/=@#&%$");
        ImGui::TextUnformatted("\xc3\xa0\xc3\xa2\xc3\xa7\xc3\xa9\xc3\xa8\xc3\xaa\xc3\xab\xc3\xae\xc3\xaf\xc3\xb4\xc3\xb9\xc3\xbb\xc3\xbc");
        ImGui::PopFont();
    }
    ImGui::End();
}

// What the Switch renderer does with the textures ImGui asks for: a GPU copy
// of each, from ImGui's memory.
void update_textures(ImDrawData* data) {
    if (!data->Textures) return;
    for (ImTextureData* texture : *data->Textures) {
        if (texture->Status == ImTextureStatus_WantCreate) {
            void* copy = imgui::memory::allocate(size_t(texture->Width) * texture->Height * texture->BytesPerPixel, 0x1000);
            if (!copy) g_failed = true;
            texture->BackendUserData = copy;
            texture->SetTexID(ImTextureID(texture->UniqueID + 1));
            texture->SetStatus(ImTextureStatus_OK);
        } else if (texture->Status == ImTextureStatus_WantUpdates) {
            texture->SetStatus(ImTextureStatus_OK);
        } else if (texture->Status == ImTextureStatus_WantDestroy && texture->UnusedFrames > 0) {
            imgui::memory::release(texture->BackendUserData);
            texture->BackendUserData = nullptr;
            texture->SetTexID(ImTextureID_Invalid);
            texture->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}
}

int main() {
    CHECK(imgui::add_draw(draw));
    CHECK(imgui::memory::acquire());
    size_t used = 0, capacity = 0;
    imgui::memory::usage(&used, &capacity);
    CHECK(capacity > 0x3f0000 && capacity <= 0x400000);
    imgui::context::create();
    ImGuiIO& io = ImGui::GetIO();
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    imgui::context::limit_atlas(2);
    io.Fonts->AddFontDefault();
    // Half of 4 MB for the old and the new texture, two copies each: 1024 x 512.
    CHECK(io.Fonts->TexMaxWidth == 1024 && io.Fonts->TexMaxHeight == 512);

    imgui::input::Sample sample{};
    int widest = 0, tallest = 0;
    size_t peak = 0;
    for (g_frame = 0; g_frame < 300 && !g_failed; ++g_frame) {
        ImDrawData* data = imgui::context::frame(1280, 720, 1.f, 1.f / 60.f, sample);
        update_textures(data);
        widest = widest > io.Fonts->TexData->Width ? widest : io.Fonts->TexData->Width;
        tallest = tallest > io.Fonts->TexData->Height ? tallest : io.Fonts->TexData->Height;
        imgui::memory::usage(&used, &capacity);
        peak = peak > used ? peak : used;
    }
    CHECK(!g_failed);
    CHECK(widest <= 1024 && tallest <= 512);
    CHECK(peak < capacity);
    printf("IMGUI_ATLAS_OK (atlas %dx%d, peak %zu of %zu bytes)\n", widest, tallest, peak, capacity);
    return 0;
}
