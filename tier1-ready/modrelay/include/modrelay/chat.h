#ifndef MODRELAY_CHAT_H
#define MODRELAY_CHAT_H

/* The chat of a game's session, kept in the game's memory so that every way
 * of playing shares it. Whoever carries the session fills it:
 *   - the native transport, when the game connects to the server itself
 *     (mr_transport_bind_chat): it sends what the game queued and adds the
 *     lines it sends and receives;
 *   - the Hub DLL, during its session: it finds the block in memory, sends
 *     what the game queued through its own link, and adds its lines.
 * On the wire, a line is a MR_RELAY_CHAT_KIND frame of UTF-8 text, the same
 * for consoles and Hubs; names come from MR_RELAY_PROFILE_KIND frames.
 *
 * Threads: one writer of lines at a time (the transport's owner, or the Hub
 * through memory), one thread that queues (the game, after its keyboard), any
 * thread that reads (the game's Hub draws on the render thread).
 * Builds opt in with MODRELAY_CHAT (the transport's part), the same in every
 * object that includes transport.h. */
#include "config.h"
#include "memory_bus.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MR_CHAT_ABI 1u
#define MR_CHAT_MAGIC_1 0x54414843u /* "CHAT" after MR_CONFIG_MAGIC_0 */
/* The config slot that tells the Hub DLL to look for the block. */
#define MR_CHAT_KEY "modrelay.chat"
/* Lines kept; older ones give way. */
#define MR_CHAT_LINES 32u
/* Messages waiting to be sent. */
#define MR_CHAT_OUTBOX 4u
/* Bytes of a message, terminator included (the Hub's limit is 512 bytes). */
#define MR_CHAT_TEXT 512u
#define MR_CHAT_NAME 48u

typedef struct mr_chat_line {
    /* Line n of the session (from 1), or 0 while it is written. */
    uint32_t number;
    /* Who wrote it: a peer number, or 0 for this player. */
    uint32_t peer;
    /* UTF-8; an empty name is shown as the peer's number. */
    char name[MR_CHAT_NAME];
    char text[MR_CHAT_TEXT];
} mr_chat_line;

typedef struct mr_chat_name {
    uint32_t peer;
    char name[MR_CHAT_NAME];
} mr_chat_name;

typedef struct mr_chat {
    uint32_t magic[2], abi, bytes, mod_id;
    /* Lines written: line n is lines[(n - 1) % MR_CHAT_LINES]. */
    uint32_t written;
    /* Messages the game queued, and those sent: outbox[i % MR_CHAT_OUTBOX]. */
    uint32_t queued, sent;
    uint32_t reserved[4];
    char outbox[MR_CHAT_OUTBOX][MR_CHAT_TEXT];
    mr_chat_line lines[MR_CHAT_LINES];
    /* The native transport's names of its peers. */
    mr_chat_name names[MR_BUS_PEERS];
} mr_chat;

/* Zeroed storage. Defines MR_CHAT_KEY in the bus, which is not sealed yet. */
bool mr_chat_init(mr_chat*, mr_config_bus*);

/* Game thread: a message for the session; false when it is empty or the
 * outbox is full. */
bool mr_chat_queue(mr_chat*, const char* text);

/* Sender: the oldest queued message, or null; mr_chat_sent drops it. */
const char* mr_chat_next(const mr_chat*);
void mr_chat_sent(mr_chat*);

/* Writer: adds a line. The text is cut to MR_CHAT_TEXT on a whole
 * character, and characters that are not shown become spaces; a text with
 * nothing to show is dropped. */
void mr_chat_add(mr_chat*, uint32_t peer, const char* name, const char* text, unsigned size);
/* Native transport: a peer's name, or a peer that left (null name). */
void mr_chat_set_name(mr_chat*, uint32_t peer, const char* name, unsigned size);
const char* mr_chat_name_of(const mr_chat*, uint32_t peer);

/* Reader: line number (1 to written), false when it was replaced or is
 * being written. */
bool mr_chat_read(const mr_chat*, uint32_t number, mr_chat_line* out);
static inline uint32_t mr_chat_written(const mr_chat* chat) {
    return chat ? mr_config_load(&chat->written) : 0;
}

#ifdef __cplusplus
}
#endif
#endif
