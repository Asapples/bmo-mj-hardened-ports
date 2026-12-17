#ifndef MODRELAY_SETTINGS_H
#define MODRELAY_SETTINGS_H

/* Keeps a mod's settings across game sessions, in one file of the game's
 * save data: the last server address entered in the keyboard, the room the
 * link joins, and every setting the mod accepted from a command (Hub or
 * restored file) or from the game's Hub (options.h), except MR_SESSION_KEY
 * and actions. Diagnostics never receive commands, so they
 * are never saved. Restored values go through the mod's usual command
 * handling, which validates them.
 *
 * Any version of a mod reads a file written by any other: a setting the mod
 * no longer defines, or whose type changed, is skipped, and a setting missing
 * from the file keeps its default. A damaged file leaves every default. */
#include "config.h"
#include "link.h"
#include "storage.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MR_SETTINGS_BYTES 2048u
/* Frames without change before the file is written, so a slider or a burst
 * of Hub commands writes once. */
#define MR_SETTINGS_QUIET_FRAMES 60u

typedef struct mr_settings {
    mr_storage_driver storage;
    /* File name in the save data, e.g. "modrelay.bin". */
    const char* name;
    /* The mod's bus; commands restore its values. Null for none. */
    mr_config_bus* config;
    /* Set with mr_settings_bind_link; null until the mod creates its link. */
    mr_link* link;

    uint32_t loaded, retry_frames, quiet_frames, pending_frames, generation, written_hash;
    uint32_t has_endpoint, has_room;
    mr_endpoint endpoint;
    uint32_t room;
    uint8_t record[MR_SETTINGS_BYTES];
} mr_settings;

/* Zero the structure, then set storage, name and config before the first
 * mr_settings_update. */

/* Gives the link the saved address and room, now or once the file is read.
 * Call it after mr_link_init. */
void mr_settings_bind_link(mr_settings*, mr_link*);
/* Game thread, once per frame. Reads the file on the first call where the
 * save data is reachable, then writes it after a change has settled. Nothing
 * is written before the file was read. */
void mr_settings_update(mr_settings*);

#ifdef __cplusplus
}
#endif
#endif
