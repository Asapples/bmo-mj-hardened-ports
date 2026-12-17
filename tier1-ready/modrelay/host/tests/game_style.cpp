// What the game Hub's styles share (ui/game_style.hpp): the pad and touch
// answers of their controls, the nested pages' state and the Hub's words.
#include <modrelay/ui/game_style.hpp>
#include <modrelay/ui/game_hub.hpp>
#include <imgui.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#define CHECK(condition) do { if (!(condition)) { \
    std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

namespace ui = modrelay::ui;
namespace kit = modrelay::ui::game_style;

// No native link here; the Hub only needs its functions to exist.
extern "C" {
bool mr_link_hub_session(const mr_link*) { return false; }
bool mr_link_open(const mr_link*) { return false; }
bool mr_link_connected(const mr_link*) { return false; }
bool mr_link_keyboard_due(const mr_link*) { return false; }
void mr_link_edit_address(mr_link*) {}
void mr_link_toggle(mr_link*) {}
void mr_format_endpoint(const mr_endpoint*, char text[MR_ENDPOINT_TEXT_SIZE]) { text[0] = 0; }
}

namespace {
bool on = true, on_left = true;
bool toggled;
int direction;

// One frame with a chosen row, as a style draws it.
void frame() {
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {640, 480};
    io.DeltaTime = 1.f / 60.f;
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("page");
    ImGui::SetNavCursorVisible(true);
    ImGui::SetKeyboardFocusHere();
    toggled = kit::toggle(ImGui::Button("row"), &on, on_left);
    ImGui::Button("other");
    direction = kit::pad_direction();
    ImGui::End();
    ImGui::Render();
}
void press(ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(key, true);
    frame();
}
void release(ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(key, false);
    frame();
}
}  // namespace

int main() {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    unsigned char* pixels;
    int width, height;
    io.Fonts->GetTexDataAsAlpha8(&pixels, &width, &height);
    frame();
    frame();

    // A switch: right turns it off, left on, a side already picked is no change.
    press(ImGuiKey_GamepadDpadRight);
    CHECK(toggled && !on);
    release(ImGuiKey_GamepadDpadRight);
    press(ImGuiKey_GamepadDpadRight);
    CHECK(!toggled && !on);
    release(ImGuiKey_GamepadDpadRight);
    // The sticks change no value: the left one turns the Hub's pages.
    for (ImGuiKey stick : {ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadRStickLeft}) {
        press(stick);
        CHECK(!toggled && !on && direction == 0);
        release(stick);
    }
    press(ImGuiKey_GamepadDpadLeft);
    CHECK(toggled && on);
    release(ImGuiKey_GamepadDpadLeft);
    // Only the chosen row reads the pad.
    press(ImGuiKey_GamepadDpadLeft);
    CHECK(direction == 0);
    release(ImGuiKey_GamepadDpadLeft);
    CHECK(kit::toggle(true, &on) && !on);
    // A switch whose knob goes right when on: right turns it on, left off.
    on_left = false;
    press(ImGuiKey_GamepadDpadRight);
    CHECK(toggled && on);
    release(ImGuiKey_GamepadDpadRight);
    press(ImGuiKey_GamepadDpadLeft);
    CHECK(toggled && !on);
    release(ImGuiKey_GamepadDpadLeft);

    // A slider, by steps and by touch, within its bounds.
    const ui::Slider scale{"Scale", MR_CONFIG_FLOAT, 0.5f, 2.f, 0, 0, 0.25f, "×", false, true};
    mr_config_value value = mr_config_float(1.f);
    CHECK(kit::slider(scale, &value, 1) == ui::SliderResult::Changed && value.number == 1.25f);
    CHECK(kit::slider(scale, &value, 0, 1.f) == ui::SliderResult::Changed && value.number == 2.f);
    CHECK(kit::slider(scale, &value, 0, 1.f) == ui::SliderResult::None);
    CHECK(kit::slider(scale, &value, 0, .4f) == ui::SliderResult::Changed && value.number == 1.f);
    auto shown = kit::slider_value(scale, value);
    CHECK(!std::strcmp(shown.text, "1.00 ×") && shown.fill > .33f && shown.fill < .34f && !shown.low && !shown.high);
    const ui::Slider count{"Count", MR_CONFIG_INT, 0, 0, 1, 4, 0, "", false, true};
    value = mr_config_int(4);
    CHECK(kit::slider(count, &value, 1) == ui::SliderResult::Changed && value.integer == 4);
    CHECK(kit::slider(count, &value, 0, 0.f) == ui::SliderResult::Changed && value.integer == 1);
    shown = kit::slider_value(count, value);
    CHECK(!std::strcmp(shown.text, "1") && shown.low && !shown.high && shown.fill == 0);

    // A choice goes round its options.
    static const ui::SelectOption options[] = {{10, "A"}, {20, "B"}, {30, "C"}};
    int32_t chosen = 30;
    unsigned at = 9;
    CHECK(!kit::select(false, options, 3, &chosen, &at) && at == 2);
    CHECK(kit::select(true, options, 3, &chosen, &at) && chosen == 10 && at == 0);

    // Nested pages: the chosen one and the count are kept between frames, in
    // the window's storage.
    ImGui::NewFrame();
    ImGui::Begin("page");
    kit::Pages pages;
    const ImGuiID id = 0x1234;
    pages.begin(id, 0);
    CHECK(pages.next(false) && !pages.next(false) && !pages.next(false));
    pages.end();
    pages.begin(id, 1);
    CHECK(pages.count == 3 && pages.selected == 1);
    CHECK(!pages.next(false) && pages.next(false) && !pages.next(false));
    pages.end();
    pages.begin(id, 1);
    pages.begin(id, 1);
    CHECK(pages.selected == 2);
    // A touched tab is chosen at once.
    pages.begin(id, 0);
    CHECK(!pages.next(false) && pages.next(false) && pages.next(true));
    pages.end();
    CHECK(ImGui::GetStateStorage()->GetInt(id, -1) == 2);
    ImGui::End();
    ImGui::Render();

    // The Hub's words, in English before the Hub has a language.
    char text[16];
    kit::value_text(MR_CONFIG_BOOL, mr_config_bool(true), text, sizeof text);
    CHECK(!std::strcmp(text, "Yes") && !std::strcmp(kit::on_text(), "On"));
    ui::Page chat{"chat", "Chat", "chat", false, {}, false, 0};
    ui::Page connection{"connection", "Connection", "portal", false, {}, false, 0};
    CHECK(kit::page_about(chat) && !kit::page_about(connection));

    ImGui::DestroyContext();
    std::printf("GAME_STYLE_OK\n");
    return 0;
}
