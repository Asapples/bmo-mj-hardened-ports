#ifndef MODRELAY_STORAGE_H
#define MODRELAY_STORAGE_H

/* Small files in the game's own save data, through the platform's file API.
 * Console, emulator and recompilation run the same code, so the files land
 * wherever that platform keeps the game's saves. Call from the game thread:
 * each call waits for the file system. */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Results of mr_storage_driver.read besides a byte count. */
#define MR_STORAGE_MISSING (-1)
/* The save data is not reachable yet (not mounted) or the read failed. */
#define MR_STORAGE_UNAVAILABLE (-2)

typedef struct mr_storage_driver {
    void* context;
    /* Bytes read (at most capacity), or one of the codes above. */
    int (*read)(void*, const char* name, void* data, unsigned capacity);
    /* Replaces the whole file, creating it if needed, then commits the save
     * data. Names are plain file names at the root of the save data. */
    bool (*write)(void*, const char* name, const void* data, unsigned size);
} mr_storage_driver;

#ifdef __cplusplus
}
#endif
#endif
