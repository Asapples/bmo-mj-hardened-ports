#ifndef MODRELAY_OPTIONS_H
#define MODRELAY_OPTIONS_H

/* Changes made by the Hub drawn in the game. They do not go through the
 * configuration bus, which belongs to the Hub DLL: mr_option_set keeps them
 * here, and the mod takes them with mr_option_take where it takes the Hub's
 * requests, so both are checked, applied, published and saved by the same
 * code. Any thread may call mr_option_set (the game's Hub draws on the render
 * thread); mr_option_take runs where the mod applies its settings. */
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Up to this many changes wait at once (one per setting: a newer change of a
 * setting replaces the one still waiting). */
#define MR_OPTION_PENDING 32u

/* False when the value does not fit the setting, or too many wait. */
bool mr_option_set(mr_config_slot* slot, mr_config_value value);
/* The game's change of this setting, else the Hub's request (mr_config_take). */
bool mr_option_take(mr_config_slot* slot, mr_config_value* value);
/* The mod took a change of this setting from the game's Hub since it started:
 * the settings file keeps it, as it keeps the Hub DLL's (settings.h). Read
 * on the thread that calls mr_option_take. */
bool mr_option_changed(const mr_config_slot* slot);

#ifdef __cplusplus
}
#endif
#endif
