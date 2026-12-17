// The Hub drawn in the game (ui/game_hub.hpp) against a style that records
// what it is asked to draw: the Connexion page ends with the mod's version.
#include <modrelay/ui/game_hub.hpp>
#include <modrelay/imgui.hpp>
#include <imgui/input.hpp>
#include <modrelay/options.h>
#include <modrelay/profile.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
    std::printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

namespace ui = modrelay::ui;

// No native link here (link stays null); its functions only need to exist.
extern "C" {
bool mr_link_hub_session(const mr_link*) { return false; }
bool mr_link_open(const mr_link*) { return false; }
bool mr_link_connected(const mr_link*) { return false; }
bool mr_link_keyboard_due(const mr_link*) { return false; }
void mr_link_edit_address(mr_link*) {}
void mr_link_toggle(mr_link*) {}
void mr_format_endpoint(const mr_endpoint*, char text[MR_ENDPOINT_TEXT_SIZE]) { text[0] = 0; }
}

struct Recorder final : ui::Style {
    std::vector<std::string> calls;
    ImGuiWindow* page_window = nullptr;
    std::string active;  // the page shown
    // As the games' styles: the screen, and in it a page shorter than its
    // rows, which scroll.
    void frame(ui::Frame& f) override {
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({f.width, f.height});
        ImGui::Begin("hub", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        active = f.active;
        const bool appearing = ImGui::IsWindowAppearing();
        // Its tab, which the pad does not choose (L and R turn the pages).
        ImGui::InvisibleButton("tab", {100, 40});
        if (appearing) ImGui::SetNextWindowFocus();
        ImGui::BeginChild("page", {400, 150});
        if (appearing) ImGui::SetKeyboardFocusHere();
        page_window = ImGui::GetCurrentWindow();
        f.content(f, f.pages[0]);
        ImGui::EndChild();
        ImGui::End();
    }
    void section(const char* title) override { calls.push_back(std::string("section ") + title); }
    void end_section() override { calls.push_back("end_section"); }
    void separator() override {}
    bool begin_pages() override { return false; }
    bool page(const char*) override { return false; }
    void end_page() override {}
    void end_pages() override {}
    bool begin_checklist(const char*, int, char*, size_t) override { return false; }
    void checklist_item() override {}
    bool check_tile(const char*, bool*) override { return false; }
    void end_checklist_item() override {}
    void end_checklist() override {}
    bool toggle(const char*, bool*) override { return false; }
    ui::SliderResult slider(const ui::Slider&, mr_config_value*) override { return ui::SliderResult::None; }
    bool select(const char*, const ui::SelectOption*, unsigned, int32_t*) override { return false; }
    bool input(const char*, char*, size_t) override { return false; }
    bool button(const char* title) override {
        calls.push_back(std::string("button ") + title);
        return ImGui::Button(title, {300, 60});
    }
    void readout(const char* title, mr_config_type type, const mr_config_value& value) override {
        calls.push_back(std::string("readout ") + title + (type == MR_CONFIG_STRING ? std::string(" ") + value.text : ""));
        ImGui::Dummy({300, 60});
    }
    void description(const char*) override {}
};

// The profile block, as tools/embed_profile.py writes it.
std::vector<unsigned char> block(const std::string& json) {
    std::vector<unsigned char> data(sizeof(mr_profile_header) + json.size() + 1);
    const mr_profile_header header{{MR_PROFILE_MAGIC_0, MR_PROFILE_MAGIC_1}, MR_PROFILE_ABI, mr_config_hash("test.mod"),
                                   uint32_t(json.size() + 1)};
    std::memcpy(data.data(), &header, sizeof header);
    std::memcpy(data.data() + sizeof header, json.c_str(), json.size() + 1);
    return data;
}

// One frame of the open Hub: what its Connexion page drew.
std::vector<std::string> draw(Recorder& style, const std::vector<unsigned char>& profile, mr_config_bus* bus) {
    namespace hub = ui::game_hub;
    const hub::Setup setup{profile.data(), bus, nullptr, &style, "fr", nullptr, nullptr, nullptr};
    if (!hub::initialize(setup)) return {"initialize failed"};
    hub::open();
    style.calls.clear();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = {1280, 720};
    io.DeltaTime = 1.f / 60.f;
    ImGui::NewFrame();
    hub::draw();
    ImGui::Render();
    hub::close();
    return style.calls;
}

int main() {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    unsigned char* pixels;
    int width, height;
    ImGui::GetIO().Fonts->GetTexDataAsAlpha8(&pixels, &width, &height);
    static mr_config_bus bus{};
    mr_config_init(&bus, "test.mod");
    mr_config_seal(&bus);
    Recorder style;

    // The version last, after the connection's rows.
    auto calls = draw(style, block(R"({"schema":1,"id":"test.mod","title":"Test","version":"0.1.1"})"), &bus);
    CHECK(calls.size() >= 3);
    CHECK(calls[calls.size() - 3] == "section Mod");
    CHECK(calls[calls.size() - 2] == "readout Version 0.1.1");
    CHECK(calls.back() == "end_section");
    CHECK(calls.front() == "section Partie en ligne");

    // A profile without one: no version section.
    calls = draw(style, block(R"({"schema":1,"id":"test.mod","title":"Test"})"), &bus);
    CHECK(!calls.empty() && calls.front() != "initialize failed");
    for (const auto& call : calls) CHECK(call != "section Mod" && call.rfind("readout Version", 0) != 0);

    // The pad past the page's only button (a mod's row) shows the rows below
    // it, which take no focus; up past it, the rows above.
    namespace hub = ui::game_hub;
    const auto profile = block(R"({"schema":1,"id":"test.mod","title":"Test","version":"0.1.1",)"
                               R"("tabs":[{"id":"extra","label":"Extra"}]})");
    CHECK(hub::initialize({profile.data(), &bus, nullptr, &style, "fr", nullptr, nullptr, nullptr}));
    hub::set_connection_rows([](ui::Style& rows) { rows.button("Row"); });
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    // A on the right face button, as the SDK's ImGui has it.
    io.ConfigNavSwapGamepadButtons = true;
    hub::open();
    auto frame = [&] {
        ImGui::NewFrame();
        hub::draw();
        ImGui::Render();
    };
    auto press = [&](ImGuiKey key) {
        io.AddKeyEvent(key, true);
        frame();
        io.AddKeyEvent(key, false);
        frame();
    };
    frame();
    ImGuiWindow* page = style.page_window;
    CHECK(page);
    for (int i = 0; i < 3; ++i) press(ImGuiKey_GamepadDpadDown);
    frame();
    CHECK(ImGui::GetFocusID() == page->GetID("Row"));
    CHECK(page->ScrollMax.y > 0 && page->Scroll.y == page->ScrollMax.y);
    for (int i = 0; i < 3; ++i) press(ImGuiKey_GamepadDpadUp);
    frame();
    CHECK(page->Scroll.y == 0);

    // A touch on nothing the pad can choose (in the page, a tab, beside the
    // page, beside the Hub) drops the choice; the pad then brings it back.
    for (const ImVec2 at : {ImVec2{390, 180}, ImVec2{50, 20}, ImVec2{900, 600}, ImVec2{1500, 900}}) {
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(at.x, at.y);
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        frame();
        press(ImGuiKey_GamepadDpadDown);
        frame();
        CHECK(ImGui::GetFocusID() == page->GetID("Row"));
    }

    // The left stick up or down scrolls the page, the choice staying put.
    for (int i = 0; i < 3; ++i) press(ImGuiKey_GamepadDpadUp);
    frame();
    CHECK(page->Scroll.y == 0);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, true, 1.f);
    for (int i = 0; i < 10; ++i) frame();
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, false, 0.f);
    frame();
    CHECK(page->Scroll.y > 0 && ImGui::GetFocusID() == page->GetID("Row"));

    // Pushed well to a side, it turns the page once, until it comes back; a
    // stick pushed mostly down turns nothing.
    CHECK(style.active == "connection");
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, true, 1.f);
    for (int i = 0; i < 6; ++i) frame();
    CHECK(style.active == "extra");
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, false, 0.f);
    frame();
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, true, .45f);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, true, .9f);
    for (int i = 0; i < 6; ++i) frame();
    CHECK(style.active == "extra");
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, false, 0.f);
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, false, 0.f);
    frame();
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, true, 1.f);
    frame();
    io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, false, 0.f);
    frame();
    CHECK(style.active == "connection");

    // L pressed as the right stick moves, however little (a recompiled game's
    // free camera adds L to the mouse), turns no page until released; L alone
    // turns it.
    namespace input = modrelay::imgui::input;
    auto feed = [&](uint32_t buttons, float right) {
        input::Sample sample{};
        sample.buttons = buttons;
        sample.stickR[0] = right;
        input::feed(sample);
        frame();
    };
    CHECK(modrelay::imgui::pad_captured());
    feed(modrelay::imgui::ButtonL, .0002f);
    feed(modrelay::imgui::ButtonL, 0.f);
    feed(0, .0002f);
    feed(0, 0.f);
    CHECK(style.active == "connection");
    feed(modrelay::imgui::ButtonL, 0.f);
    feed(0, 0.f);
    CHECK(style.active == "extra");
    feed(modrelay::imgui::ButtonR, 0.f);
    feed(0, 0.f);
    CHECK(style.active == "connection");

    // A stick held is no button: closed while the right stick moves (the mouse,
    // in a recompiled game), the Hub gives the pad back to the game at once.
    io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickLeft, true, 1.f);
    frame();
    hub::close();
    frame();
    frame();
    CHECK(!modrelay::imgui::pad_captured());
    io.AddKeyAnalogEvent(ImGuiKey_GamepadRStickLeft, false, 0.f);

    ImGui::DestroyContext();
    std::printf("GAME_HUB_OK\n");
    return 0;
}
