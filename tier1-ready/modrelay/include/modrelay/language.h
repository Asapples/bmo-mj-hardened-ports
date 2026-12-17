#ifndef MODRELAY_LANGUAGE_H
#define MODRELAY_LANGUAGE_H

/* The language of the Hub drawn in the game (ui/game_hub.hpp), the player's
 * choice on its Connexion page. The mod defines the setting with its other
 * settings, then applies the game's Hub's changes once per frame where it
 * applies its settings: the settings file keeps the choice (settings.h). */
#include "config.h"
#include "options.h"

#define MR_HUB_LANGUAGE_KEY "profile.hub_language"

enum { MR_LANGUAGE_ENGLISH = 0, MR_LANGUAGE_FRENCH = 1, MR_LANGUAGE_COUNT };

static inline mr_config_slot* mr_language_define(mr_config_bus* bus, int32_t language) {
    return mr_config_define(bus, MR_HUB_LANGUAGE_KEY, MR_CONFIG_ENUM, mr_config_int(language));
}

/* Applies a change of the language (the game's Hub's, or a restored one). */
static inline void mr_language_update(mr_config_slot* slot) {
    mr_config_value value;
    if (slot && mr_option_take(slot, &value) && value.integer >= 0 && value.integer < MR_LANGUAGE_COUNT)
        mr_config_publish(slot, value);
}

#endif
