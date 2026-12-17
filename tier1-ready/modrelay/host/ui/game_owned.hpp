#pragma once
// What the game keeps itself: its options, in its settings file (settings.h),
// and the player's name, in MR_CUSTOM_NICKNAME_KEY when the mod defines it.
// The Hub shows and changes them; it keeps no copy that would differ.
#include "json.hpp"
#include <string_view>

namespace modrelay::host {

// Hub.settings.json's per-game options, which the Hub once sent again at each
// start, over the ones the player had since chosen in the game. True when
// there were any.
inline bool drop_game_options(nlohmann::json& settings) {
    return settings.is_object() && settings.erase("games") != 0;
}

// The name the Hub announces: its own (Hub.settings.json's customNickname),
// or none for the game's, when the game keeps one (empty: the game's).
inline std::string_view hub_custom_name(bool game_keeps_name, std::string_view own) {
    return game_keeps_name ? std::string_view{} : own;
}

}
