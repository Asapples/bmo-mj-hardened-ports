// The game keeps its options and its player's name: the Hub keeps no copy
// that it would send over the game's at the next start.
#include "ui/game_owned.hpp"
#include <cstdio>
#include <cstdlib>

using modrelay::host::drop_game_options;
using modrelay::host::hub_custom_name;

static void check(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    std::exit(1);
}

int main() {
    // A file from an older Hub: its options per game go, the Hub's own stay.
    auto settings = nlohmann::json::parse(R"({
        "games": {"zelda-oot-3ds": {"comfort.sprint": {"type": "bool", "value": false}}},
        "host": {"customNickname": "Léo", "port": 8000}})");
    check(drop_game_options(settings), "the copy of the options is dropped");
    check(!settings.contains("games"), "no option is sent again");
    check(settings["host"]["customNickname"] == "Léo" && settings["host"]["port"] == 8000,
          "the Hub's own settings stay");
    check(!drop_game_options(settings), "nothing more to drop");
    auto not_object = nlohmann::json::array();
    check(!drop_game_options(not_object), "a damaged file is left as it is");

    // The name: the game's when it keeps one, else the Hub's own.
    check(hub_custom_name(true, "Léo").empty(), "the game's name is announced");
    check(hub_custom_name(false, "Léo") == "Léo", "the Hub's name for a game without one");
    std::puts("GAME_OWNED_OK");
    return 0;
}
