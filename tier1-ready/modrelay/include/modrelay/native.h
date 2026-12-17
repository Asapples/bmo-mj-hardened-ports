#ifndef MODRELAY_NATIVE_H
#define MODRELAY_NATIVE_H

#include "link.h"
#include "storage.h"
#include "transport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A line of text typed on the system keyboard, on the game thread. */
#define MR_TEXT_PROMPT_MAX 256u
typedef struct mr_text_prompt {
    /* UTF-8. The header on Switch, the hint on 3DS (64 characters at most). */
    const char* title;
    /* Help under the header on Switch; unused on 3DS. May be null. */
    const char* subtitle;
    /* Replaces the title once a text was refused. May be null. */
    const char* retry_title;
    /* Text shown when the keyboard opens. May be null. */
    const char* initial;
    /* Characters, from 1 to MR_TEXT_PROMPT_MAX. */
    unsigned max_length;
    /* Checks a submitted text: false shows the keyboard again with that
     * text and retry_title. Null accepts any text. */
    bool (*accept)(void* context, const char* text);
    void* context;
} mr_text_prompt;

/* Call the Switch SDK-backed driver from a game thread initialized by the SDK. */
mr_transport_driver mr_switch_transport_driver(void);
/* Upper nibble identifies the keyboard setup stage; remaining bits hold Result. */
uint32_t mr_switch_keyboard_error(void);
/* The accepted text, UTF-8, in out (capacity bytes, terminator included).
 * A text that does not fit is refused like one accept rejects. */
mr_transfer_status mr_switch_text_keyboard(const mr_text_prompt*, char* out, unsigned capacity);
/* Upper nibble identifies the failing network operation. */
uint32_t mr_switch_network_error(void);
/* Polls the link every 4 ms on a new thread, just below the calling game
 * thread's priority and on any of the game's cores. Call it from a game
 * thread; the keyboard stays on that thread. */
bool mr_switch_link_start(mr_link*);
/* Game thread, once per frame: runs the keyboard when due, starts the link
 * thread on the first call (or polls the link itself if it cannot), and
 * returns a keyboard or network error code when the keyboard failed or an
 * attempt failed since the previous call, else 0. A session that reached the
 * server and then ended reports nothing. */
uint32_t mr_switch_link_update(mr_link*);
/* Files in the save data the game mounted under this name ("save" for most
 * titles). Reads report MR_STORAGE_UNAVAILABLE until the game mounts it. */
mr_storage_driver mr_switch_storage_driver(const char* mount);

typedef struct mr_3ds_native {
    /* Target-specific settings. Pass zero event/flag to use network only. */
    uint32_t keyboard_address, socket_address, apt_parameter_event;
    volatile uint32_t* keyboard_active;

    uint32_t soc, soc_memory, soc_context;
    int socket;
    bool connecting;

    /* Address of the title's existing GSP session handle. */
    uintptr_t gsp_handle;
    /* Opening stage and raw result for platform diagnostics. */
    uint32_t keyboard_stage, keyboard_result;

    /* The title can reserve private heap memory before handing the rest to its
     * allocator. Keep these bytes reserved for the driver's lifetime. */
    bool use_reserved_memory;

    /* Sessions that keep the access point up while the socket is open. */
    uint32_t ndm, ac;
} mr_3ds_native;

/* Keep this state in writable game memory for an injected 3DS payload. */
mr_transport_driver mr_3ds_transport_driver(mr_3ds_native*);
/* As mr_switch_text_keyboard, with the keyboard settings of mr_3ds_native.
 * The title brackets the applet with its own graphics calls, as for the
 * address keyboard. */
mr_transfer_status mr_3ds_text_keyboard(mr_3ds_native*, const mr_text_prompt*, char* out, unsigned capacity);

/* The GPU reads textures from memory, behind the CPU's data cache. Write
 * bytes the mod painted back to memory, through the title's GSP session
 * (gsp_handle is the address of the title's handle, as in mr_3ds_native). */
void mr_3ds_flush_data_cache(uintptr_t gsp_handle, uint32_t address, uint32_t size);

/* Version check from the title's code cave (backends/3ds/startup.c), before
 * the game initializes. The fingerprint is FNV-1a over the words of each
 * {start, end} range, as backends/3ds/exheader.py computes it at build time.
 * On a mismatch, the mod publishes only "incompatible" on its configuration
 * bus (hashes of its mod id and MR_GAME_COMPATIBLE_KEY), then stays idle. */
uint32_t mr_3ds_fingerprint(const uint32_t (*ranges)[2], unsigned count);
void mr_3ds_reject_game(uintptr_t config_address, uint32_t mod_id, uint32_t compatible_key);

/* Polls the link every 10 ms on a new thread. Give it a priority just above
 * the game's, so a busy game frame does not delay the network. */
bool mr_3ds_link_start(mr_link*, void* stack_top, int priority);
/* The title ends its process right after telling the system it closes. Let
 * the link thread close the session first, so the socket service gives the
 * title's memory back; waits at most half a second. */
void mr_3ds_link_close(mr_link*);
/* Files in the title's save data archive. Some titles format it with no room
 * for another file; writes then fail and the file is not created. */
mr_storage_driver mr_3ds_storage_driver(void);

#ifdef __cplusplus
}
#endif
#endif
