#ifndef MODRELAY_TRANSPORT_H
#define MODRELAY_TRANSPORT_H

#include "memory_bus.h"
#include "relay_protocol.h"

typedef struct mr_chat mr_chat;

#ifdef __cplusplus
extern "C" {
#endif

typedef enum mr_transport_mode { MR_TRANSPORT_MEMORY, MR_TRANSPORT_NETWORK } mr_transport_mode;
typedef enum mr_transfer_status {
    MR_TRANSFER_OK, MR_TRANSFER_UNAVAILABLE, MR_TRANSFER_INVALID_ARGUMENT,
    MR_TRANSFER_PENDING, MR_TRANSFER_CANCELLED, MR_TRANSFER_DISCONNECTED
} mr_transfer_status;

typedef struct mr_endpoint { uint8_t address[4]; uint16_t port; } mr_endpoint;

#define MR_ENDPOINT_TEXT_SIZE 22
#define MR_IO_AGAIN (-1)
#define MR_IO_FAILED (-2)

/* I/O callbacks return a positive byte count, MR_IO_AGAIN, or MR_IO_FAILED (EOF included).
 * open starts a nonblocking connection. now_ms uses a monotonic clock.
 * keyboard runs on a thread allowed to interact with the platform applet.
 * send_interval_ms is the shortest delay between two snapshots of one lane on
 * a platform whose link is costly. Zero sends every published snapshot. */
typedef struct mr_transport_driver {
    void* context;
    mr_transfer_status (*keyboard)(void*, const char* initial, mr_endpoint*);
    bool (*open)(void*, const mr_endpoint*);
    void (*close)(void*);
    int (*read)(void*, void*, unsigned);
    int (*write)(void*, const void*, unsigned);
    uint32_t (*now_ms)(void*);
    bool reconnect_after_loss;
    uint32_t send_interval_ms;
} mr_transport_driver;

typedef struct mr_transport_lane {
    mr_memory_bus *memory, *network;
    uint32_t sent_sequence, stale_sequence, sent_at;
} mr_transport_lane;

/* Caller owns this state and all buffers. One thread owns the session: it
 * connects, polls and changes the mode. Another thread may run the keyboard
 * before passing its endpoint to the owner, and one other thread may call
 * mr_transport_send and mr_transport_receive and read mode, self and peers. */
typedef struct mr_transport {
    mr_transport_driver driver;
    mr_transport_lane lanes[MR_BUS_LANES];
    uint8_t *rx, *tx;
    uint32_t capacity, game, protocol, room, self, peers[MR_BUS_PEERS], started;
    uint32_t rx_used, rx_skip, tx_used, tx_size, next_lane;
    mr_transfer_status status;
    mr_transport_mode mode;
    bool opened, announce_source;
    uint8_t source_title_size;
    char source_title[MR_RELAY_SOURCE_TITLE_MAX];
    mr_endpoint endpoint;
    uint32_t retry_at;
    uint8_t retries;
    bool retry_pending;
    const mr_config_slot* nickname_slot;
    char announced_nickname[MR_CONFIG_TEXT_SIZE];
#if MODRELAY_CHAT
    mr_chat* chat;
#endif
} mr_transport;

bool mr_parse_endpoint(const char*, mr_endpoint*);
void mr_format_endpoint(const mr_endpoint*, char text[MR_ENDPOINT_TEXT_SIZE]);
mr_transfer_status mr_open_connection_keyboard(const mr_transport_driver*, const mr_endpoint* initial, mr_endpoint*);
bool mr_transport_init(mr_transport*, const mr_transport_driver*, void* rx, void* tx, uint32_t capacity);
/* network_mailboxes needs MR_BUS_BYTES(capacity) bytes, even for a buffered
 * lane: its history stays in shared memory. */
bool mr_transport_bind(mr_transport*, mr_memory_bus*, void* network_mailboxes, size_t bytes);
/* Binds each lane in turn, carving its mailboxes out of one reserve. */
bool mr_transport_bind_lanes(mr_transport*, mr_memory_bus* const* lanes, unsigned count,
                             void* network_mailboxes, size_t bytes);
/* Optional catalogue label for games that support pose replay. Set before connecting. */
bool mr_transport_set_source_title(mr_transport*, const char* title);
void mr_transport_bind_nickname(mr_transport*, const mr_config_slot*);
#if MODRELAY_CHAT
/* Sends the chat's queued messages and adds the lines sent and received
 * (chat.h). Set before connecting. */
void mr_transport_bind_chat(mr_transport*, mr_chat*);
#endif
mr_transfer_status mr_transport_connect(mr_transport*, const mr_endpoint*, uint32_t room);
mr_transfer_status mr_transport_set_mode(mr_transport*, mr_transport_mode);
mr_transfer_status mr_transport_poll(mr_transport*);
/* Sends the lane's last snapshot again. The owner thread calls it while the
 * publisher is paused, so peers that drop silent players keep this one. */
void mr_transport_refresh(mr_transport*, const mr_memory_bus*);
mr_transfer_status mr_transport_send(mr_transport*, mr_memory_bus*, uint32_t kind, const void*, uint32_t size);
mr_transfer_status mr_transport_receive(const mr_transport*, const mr_memory_bus*, unsigned slot,
                                        uint32_t after, mr_message*, void*, uint32_t capacity);

#ifdef __cplusplus
}
#endif
#endif
