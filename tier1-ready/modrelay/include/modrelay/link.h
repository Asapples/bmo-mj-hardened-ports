#ifndef MODRELAY_LINK_H
#define MODRELAY_LINK_H

/* A game's link to a ModRelay server, between its Connexion menu entry and
 * the transport: the keyboard that asks for the server address, connecting
 * and disconnecting, giving way to a Hub session, and repeating the pose
 * while the game is suspended so peers keep the player.
 *
 * The game thread calls mr_link_frame once per frame, and mr_link_keyboard
 * when mr_link_keyboard_due (the system keyboard needs the game thread). The
 * thread that owns the transport calls mr_link_poll repeatedly. Where socket
 * calls do not block, that is the game thread as well. */
#include "transport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Polls without game progress before the keepalive lane is sent again. */
#define MR_LINK_SUSPENDED_POLLS 15u

typedef struct mr_link {
    mr_transport* transport;
    /* The MR_SESSION_KEY slot, or null. A Hub session takes precedence. */
    const mr_config_slot* session;
    /* Lane sent again while the game is suspended, or null. */
    const mr_memory_bus* keepalive;
    /* Progress of the game, or null to count mr_link_frame calls. */
    const volatile uint32_t* activity;
    mr_endpoint endpoint;
    uint32_t room;
    /* Handle of the thread that polls the link, on a platform that runs one. */
    uint32_t thread;
    uint32_t keyboard_requested, request, exit_request, exited;
    uint32_t frames, seen_activity, idle_polls;
    /* Result of the latest connection attempt, and how many were made. */
    uint32_t connect_attempts;
    mr_transfer_status connect_status;
} mr_link;

/* Until this runs, a zeroed link reads as closed and ignores the button.
 * The keyboard starts from 127.0.0.1:8000; the session joins room 1. */
void mr_link_init(mr_link*, mr_transport*, const mr_config_slot* session, const mr_memory_bus* keepalive);
/* A Hub session runs for this game. */
bool mr_link_hub_session(const mr_link*);
/* Connected, connecting or waiting to reconnect. */
bool mr_link_open(const mr_link*);
/* Connected to the server. */
bool mr_link_connected(const mr_link*);
/* Disconnect a connected link. Otherwise ask for the keyboard, unless a Hub
 * session runs, and drop an attempt or a reconnection still under way. */
void mr_link_toggle(mr_link*);
/* Ask for the keyboard to change the server address only, without
 * connecting. Ignored while open or during a Hub session. */
void mr_link_edit_address(mr_link*);

/* Game thread. */
void mr_link_frame(mr_link*);
bool mr_link_keyboard_due(const mr_link*);
/* Runs the keyboard. With an address, the poll thread connects to it,
 * unless the keyboard only changes the address (mr_link_edit_address). */
mr_transfer_status mr_link_keyboard(mr_link*);

/* Transport owner thread. Returns false once the link closed for exit. */
bool mr_link_poll(mr_link*);
/* Before the process ends: close the session from the poll thread. */
void mr_link_request_exit(mr_link*);
bool mr_link_exited(const mr_link*);

#ifdef __cplusplus
}
#endif
#endif
