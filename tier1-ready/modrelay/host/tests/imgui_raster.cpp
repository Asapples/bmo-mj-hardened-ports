// The SDK's ImGui on the CPU renderer, as on 3DS: the test window drawn on a
// 320x240 screen. With a path argument, saves the first frames as a PPM image.
#include <imgui/context.hpp>
#include <imgui/memory.hpp>
#include <imgui/raster.hpp>
#include <modrelay/imgui.hpp>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

namespace imgui = modrelay::imgui;

// Writes the overlay over a grey background, as a PPM image.
static bool save(const char* path, const uint32_t* pixels, int width, int height) {
    FILE* file = fopen(path, "wb");
    if (!file) return false;
    fprintf(file, "P6\n%d %d\n255\n", width, height);
    for (int i = 0; i < width * height; ++i) {
        const uint32_t pixel = pixels[i], keep = 255 - (pixel >> 24);
        const unsigned char rgb[3] = {(unsigned char)((pixel & 0xff) + 0x40 * keep / 255),
                                      (unsigned char)(((pixel >> 8) & 0xff) + 0x40 * keep / 255),
                                      (unsigned char)(((pixel >> 16) & 0xff) + 0x40 * keep / 255)};
        fwrite(rgb, 1, 3, file);
    }
    fclose(file);
    return true;
}

int main(int argc, char** argv) {
    enum { Width = 320, Height = 240 };
    static uint32_t pixels[Width * Height];
    const imgui::raster::Target target{pixels, Width, Height, Width};

    CHECK(imgui::add_draw(imgui::show_test_window));
    CHECK(imgui::memory::acquire());
    imgui::context::create();
    imgui::raster::configure();

    imgui::raster::Area area{};
    imgui::input::Sample sample{};
    for (int frame = 0; frame < 4; ++frame) {
        ImDrawData* draw = imgui::context::frame(Width, Height, 1.f, 1.f / 60.f, sample);
        imgui::raster::update_textures(draw);
        imgui::raster::render(draw, target, &area);
    }
    if (argc > 1) CHECK(save(argv[1], pixels, Width, Height));
    // The window sits at its first-use position, two font sizes from the corner.
    CHECK(!area.empty() && area.x0 >= 20 && area.y0 >= 20 && area.x1 <= Width && area.y1 <= Height);
    int drawn = 0, outside = 0;
    for (int y = 0; y < Height; ++y)
        for (int x = 0; x < Width; ++x) {
            const uint32_t pixel = pixels[y * Width + x];
            if (pixel) ++drawn;
            const bool inside = x >= area.x0 && x < area.x1 && y >= area.y0 && y < area.y1;
            if (pixel && !inside) ++outside;
        }
    // The window fills the screen but for its margin.
    CHECK(drawn > 40000 && outside == 0);
    // Premultiplied: no channel above the alpha.
    for (uint32_t pixel : pixels) {
        const uint32_t a = pixel >> 24;
        CHECK((pixel & 0xff) <= a && ((pixel >> 8) & 0xff) <= a && ((pixel >> 16) & 0xff) <= a);
    }
    // Text draws: the title bar holds pixels much lighter than its background.
    int light = 0;
    for (int y = area.y0; y < area.y0 + 12; ++y)
        for (int x = area.x0; x < area.x1; ++x)
            if ((pixels[y * Width + x] & 0xff) > 0xc0) ++light;
    CHECK(light > 30);

    // Moving the window away clears the old area.
    ImGui::SetWindowPos("ModRelay ImGui", ImVec2(120, 100));
    ImDrawData* draw = imgui::context::frame(Width, Height, 1.f, 1.f / 60.f, sample);
    imgui::raster::update_textures(draw);
    imgui::raster::Area moved{};
    CHECK(imgui::raster::render(draw, target, &moved));
    // Its border's anti-aliasing reaches the pixel before its position.
    CHECK(moved.x0 >= 119 && moved.y0 >= 99);
    for (int y = 0; y < 99; ++y)
        for (int x = 0; x < Width; ++x) CHECK(pixels[y * Width + x] == 0);
    ImGui::SetWindowPos("ModRelay ImGui", ImVec2(20, 20));
    for (int frame = 0; frame < 2; ++frame) {
        draw = imgui::context::frame(Width, Height, 1.f, 1.f / 60.f, sample);
        imgui::raster::update_textures(draw);
        imgui::raster::Area ignored{};
        imgui::raster::render(draw, target, &ignored);
    }

    // The 3DS chord L+R+Select captures the pad without reaching ImGui, but L
    // and R alone reach it afterwards.
    imgui::set_toggle_buttons(imgui::ButtonL | imgui::ButtonR | imgui::ButtonMinus);
    const auto press = [&](uint32_t buttons) {
        sample.buttons = buttons;
        imgui::context::frame(Width, Height, 1.f, 1.f / 60.f, sample);
    };
    press(imgui::ButtonL | imgui::ButtonR | imgui::ButtonMinus);
    CHECK(imgui::pad_captured() && !ImGui::IsKeyDown(ImGuiKey_GamepadL1) && !ImGui::IsKeyDown(ImGuiKey_GamepadR1));
    // Still held after Select is let go: still hidden.
    press(imgui::ButtonL | imgui::ButtonR);
    CHECK(!ImGui::IsKeyDown(ImGuiKey_GamepadL1));
    press(0);
    press(imgui::ButtonL);
    CHECK(imgui::pad_captured() && ImGui::IsKeyDown(ImGuiKey_GamepadL1) && !ImGui::IsKeyDown(ImGuiKey_GamepadR1));
    press(imgui::ButtonR);
    CHECK(ImGui::IsKeyDown(ImGuiKey_GamepadR1) && !ImGui::IsKeyDown(ImGuiKey_GamepadL1));
    press(0);
    imgui::set_pad_captured(false);

    ImGui::DestroyContext();
    puts("imgui raster: ok");
    return 0;
}
