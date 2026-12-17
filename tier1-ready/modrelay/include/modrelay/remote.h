#ifndef MODRELAY_REMOTE_H
#define MODRELAY_REMOTE_H

/* The remote Hub: the Hub DLL without its window (RemoteHub), driven from the
 * game's Hub (ui/game_hub.hpp). Both share this block in the game's memory:
 *   - the Hub publishes its state there (connection, Steam rooms, the server
 *     it remembers) and makes a beat advance while it runs;
 *   - the game queues the player's commands there (connect, join a room,
 *     change the server...), which the Hub carries out with its own links.
 * The game's Hub takes the Hub for gone once the beat stops, and goes back to
 * the native link.
 *
 * Threads: the Hub writes the state and takes the commands; one thread of the
 * game queues them (the game's Hub, drawing or on the game thread after its
 * keyboard); any thread reads the state. Only fixed-size words and bytes, so
 * that the layout is the same in 32 and 64-bit games and in the Hub. */
#include "config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MR_REMOTE_ABI 1u
#define MR_REMOTE_MAGIC_1 0x45544d52u /* "RMTE" after MR_CONFIG_MAGIC_0 */
/* The config slot that tells the Hub DLL to look for the block. */
#define MR_REMOTE_KEY "modrelay.remote"
#define MR_REMOTE_ROOMS 12u
#define MR_REMOTE_COMMANDS 4u
#define MR_REMOTE_NAME 40u
/* "255.255.255.255:65535", or a Steam room's 20 digits, and the terminator. */
#define MR_REMOTE_TEXT 24u
/* Checks of mr_remote_alive (once a frame) without a beat before the Hub is
 * taken for gone; the Hub beats about 20 times a second. */
#define MR_REMOTE_STALE_FRAMES 120u

/* The Hub's connection, as mr_hub_state reports it. */
enum {
    MR_REMOTE_STOPPED, MR_REMOTE_SEARCHING, MR_REMOTE_CONNECTING, MR_REMOTE_ONLINE, MR_REMOTE_FAILED
};
/* How the next connection is made. */
enum { MR_REMOTE_SERVER, MR_REMOTE_STEAM };
enum {
    /* The Hub was built with Steam. */
    MR_REMOTE_HAS_STEAM = 1u << 0,
    /* A created Steam room is private (MR_REMOTE_SET_PRIVATE). */
    MR_REMOTE_PRIVATE = 1u << 1,
    /* The last invitation found no Steam overlay to open. */
    MR_REMOTE_INVITE_FAILED = 1u << 2,
};
/* The search for Steam rooms. */
enum { MR_REMOTE_ROOMS_IDLE, MR_REMOTE_ROOMS_SEARCHING, MR_REMOTE_ROOMS_READY, MR_REMOTE_ROOMS_FAILED };

/* The game's commands. */
enum {
    MR_REMOTE_NONE,
    /* text: "a.b.c.d" or "a.b.c.d:port", kept for the next connections. */
    MR_REMOTE_SET_SERVER,
    /* value: the server's room, from 1. */
    MR_REMOTE_SET_ROOM,
    /* value: MR_REMOTE_SERVER or MR_REMOTE_STEAM. */
    MR_REMOTE_SET_MODE,
    /* value: 1 for a private Steam room. */
    MR_REMOTE_SET_PRIVATE,
    /* Joins the server, or creates a Steam room, after the mode. */
    MR_REMOTE_CONNECT,
    /* Joins a Steam room: lobby, or the decimal id in text when it is set. */
    MR_REMOTE_JOIN,
    /* Looks for Steam rooms again. */
    MR_REMOTE_REFRESH,
    /* Opens Steam's invitation to the room, where the overlay can show it. */
    MR_REMOTE_INVITE,
    MR_REMOTE_DISCONNECT,
    MR_REMOTE_COMMAND_LIMIT
};
/* What the Hub made of a command. */
enum { MR_REMOTE_DONE, MR_REMOTE_REFUSED };

typedef struct mr_remote_room {
    uint32_t lobby[2];   /* low word first */
    uint32_t players, limit;
    char name[MR_REMOTE_NAME];
} mr_remote_room;

typedef struct mr_remote_state {
    uint32_t status, mode, flags;
    /* The server the next connection joins. */
    uint32_t port, room;
    /* Players in the session, this one included, and how many it takes. */
    uint32_t players, limit;
    uint32_t rooms_status, rooms;
    /* The newest command the Hub carried out (its number, from 1), and how. */
    uint32_t handled, result;
    char address[MR_REMOTE_TEXT];
    /* The Steam room joined, in decimal; empty without one. */
    char lobby[MR_REMOTE_TEXT];
    mr_remote_room list[MR_REMOTE_ROOMS];
} mr_remote_state;

typedef struct mr_remote_command {
    uint32_t kind, value, lobby[2];
    char text[MR_REMOTE_TEXT];
} mr_remote_command;

typedef struct mr_remote {
    uint32_t magic[2], abi, bytes, mod_id;
    /* The Hub's: advances while it runs; the state's seqlock, odd while written. */
    uint32_t beat, sequence;
    /* Commands the game queued, and those the Hub took: commands[i % MR_REMOTE_COMMANDS]. */
    uint32_t queued, taken;
    uint32_t reserved[3];
    mr_remote_state state;
    mr_remote_command commands[MR_REMOTE_COMMANDS];
} mr_remote;

/* Zeroed storage. Defines MR_REMOTE_KEY in the bus, which is not sealed yet. */
bool mr_remote_init(mr_remote*, mr_config_bus*);

/* Whether the Hub runs, called once a frame. watch starts zeroed. */
typedef struct mr_remote_watch {
    uint32_t beat, frames;
} mr_remote_watch;
bool mr_remote_alive(const mr_remote*, mr_remote_watch* watch);

/* The Hub's state; false while it is being written. */
bool mr_remote_read(const mr_remote*, mr_remote_state* out);

/* Queues a command; returns its number (from 1), or 0 when the queue is
 * full or the command unknown. The text is cut to MR_REMOTE_TEXT. */
uint32_t mr_remote_send(mr_remote*, uint32_t kind, uint32_t value, const char* text);
uint32_t mr_remote_join(mr_remote*, const uint32_t lobby[2]);

#ifdef __cplusplus
}
#endif
#endif
