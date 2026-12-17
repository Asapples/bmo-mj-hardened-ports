// The game's Hub for a mod written in C (ui/game_hub.h).
#include <modrelay/ui/game_hub.h>
#include <modrelay/ui/game_hub.hpp>
#include <modrelay/imgui.hpp>

namespace {
bool g_started;
}

extern "C" bool mr_game_hub_start(const mr_game_hub_setup* setup) {
    namespace hub = modrelay::ui::game_hub;
    const hub::Setup cpp{setup->profile, setup->config, setup->link, static_cast<modrelay::ui::Style*>(setup->style),
                         setup->language, setup->chat, setup->keyboard, setup->remote};
    g_started = hub::initialize(cpp) && modrelay::imgui::add_draw(hub::draw);
    return g_started;
}
extern "C" bool mr_game_hub_ready(void) { return g_started; }
extern "C" void mr_game_hub_open(void) { modrelay::ui::game_hub::open(); }
extern "C" bool mr_game_hub_is_open(void) { return g_started && modrelay::ui::game_hub::is_open(); }
extern "C" bool mr_game_hub_keyboard_due(void) { return g_started && modrelay::ui::game_hub::keyboard_due(); }
extern "C" void mr_game_hub_update(void) { modrelay::ui::game_hub::update(); }
