#pragma once
// The Hub drawn in the game, over ImGui (modrelay/imgui.hpp). It shows the
// same profile as the Hub DLL (the mod's embedded mod.json), reads the values
// the mod publishes on its configuration bus and changes them through
// mr_option_set (modrelay/options.h). Its own page is Connexion: the native
// link (IP and port), as the game's menu entry did. The mod gives its style:
// each game's Hub looks its own.
//
// The game's menu entry calls open(); B (or the style's own close control)
// closes it. While it is open ImGui holds the pad: the D-pad chooses and
// changes the values, L and R (or the left stick, to a side) turn the pages,
// the left stick up or down scrolls them. The right stick does nothing here (a
// recompiled game moves it with the mouse).
//
// Its Tchat page shows the session's chat (modrelay/chat.h), whoever carries
// the session: the native link or the Hub DLL. The player's name, on the
// Connexion page, is the mod's MR_CUSTOM_NICKNAME_KEY (modrelay/nickname.h).
// Both are typed on the system keyboard, which update() runs on the game
// thread. Its language, chosen there too, is the mod's MR_HUB_LANGUAGE_KEY
// (modrelay/language.h). The page ends with the mod's version, the profile's
// "version".
//
// With a remote Hub (modrelay/remote.h, RemoteHub), the Connexion page drives
// it instead of the native link, as long as it beats: the Hub's server or its
// Steam rooms, which the Hub joins for the game.
#include <modrelay/chat.h>
#include <modrelay/link.h>
#include <modrelay/native.h>
#include <modrelay/remote.h>
#include <modrelay/ui/options.hpp>

namespace modrelay::ui::game_hub {

struct Setup {
    // The mod's profile block (tools/embed_profile.py); null: the one the
    // build embedded (Switch: modrelay_profile).
    const void* profile;
    mr_config_bus* config;
    // The native link, or null where only the Hub DLL connects (recompiled games).
    mr_link* link;
    Style* style;
    // "fr" or "en": the language until the player chooses one (MR_HUB_LANGUAGE_KEY).
    const char* language;
    // The session's chat, or null for no Tchat page.
    mr_chat* chat;
    // The system keyboard (mr_switch_text_keyboard), or null for none.
    mr_transfer_status (*keyboard)(const mr_text_prompt*, char* out, unsigned capacity);
    // The block a remote Hub drives the connection through, or null for none.
    mr_remote* remote;
};
// A mod's own rows below the connection's, drawn with the style.
using ConnectionRows = void (*)(Style& style);

// False when the profile cannot be read.
bool initialize(const Setup& setup);
void set_connection_rows(ConnectionRows rows);
void open();
void close();
bool is_open();
// The ImGui draw callback (modrelay::imgui::add_draw).
void draw();
// The Hub's language, "fr" or "en", and the text in it (for the style).
const char* language();
const char* tr(const char* en, const char* fr);
// Game thread, once per frame: the keyboard the Hub asked for.
void update();
// Whether update() opens the keyboard: a game that stops its drawing around
// the system keyboard (the 3DS) calls update() between.
bool keyboard_due();

}
