#ifndef MODRELAY_UI_GAME_HUB_H
#define MODRELAY_UI_GAME_HUB_H
/* The Hub drawn in the game (ui/game_hub.hpp), for a mod written in C: the
 * same Hub, started with ImGui's drawing. The style stays C++ (a
 * modrelay::ui::Style, given here as a pointer). */
#include <modrelay/chat.h>
#include <modrelay/link.h>
#include <modrelay/native.h>
#include <modrelay/remote.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* game_hub::Setup, field for field. */
typedef struct mr_game_hub_setup {
    const void *profile;
    mr_config_bus *config;
    mr_link *link;
    void *style; /* a modrelay::ui::Style */
    const char *language;
    mr_chat *chat;
    mr_transfer_status (*keyboard)(const mr_text_prompt *prompt, char *out, unsigned capacity);
    mr_remote *remote;
} mr_game_hub_setup;

/* Once the configuration bus is sealed: the Hub, drawn by ImGui from now on.
 * False when it cannot be shown (its profile unreadable). */
bool mr_game_hub_start(const mr_game_hub_setup *setup);
/* Whether mr_game_hub_start succeeded. */
bool mr_game_hub_ready(void);
void mr_game_hub_open(void);
/* Ready and open. */
bool mr_game_hub_is_open(void);
/* Game thread: the system keyboard the Hub asks for (game_hub::keyboard_due
 * and update). */
bool mr_game_hub_keyboard_due(void);
void mr_game_hub_update(void);

#ifdef __cplusplus
}
#endif
#endif
