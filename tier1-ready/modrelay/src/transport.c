#include <modrelay/transport.h>
#include <modrelay/nickname.h>
#if MODRELAY_CHAT
#include <modrelay/chat.h>
#endif

enum { Hello = 1, Data, Welcome, Arrived, Left };
enum { ConnectTimeout = 5000, PollOperations = 8, RetryDelay = 1000, RetryLimit = 3 };

static bool number(const char** input, unsigned max, unsigned digits, unsigned* value) {
    const char* text = *input;
    unsigned result = 0;
    if (*text < '0' || *text > '9') return false;
    do {
        if (!digits--) return false;
        result = result * 10 + (unsigned)(*text++ - '0');
        if (result > max) return false;
    } while (*text >= '0' && *text <= '9');
    *input = text;
    *value = result;
    return true;
}

bool mr_parse_endpoint(const char* text, mr_endpoint* endpoint) {
    if (!text || !endpoint) return false;
    mr_endpoint parsed;
    unsigned value;
    for (unsigned i = 0; i < 4; ++i) {
        if (!number(&text, 255, 3, &value) || *text++ != (i == 3 ? ':' : '.')) return false;
        parsed.address[i] = (uint8_t)value;
    }
    if (!number(&text, 65535, 5, &value) || !value || *text) return false;
    parsed.port = (uint16_t)value;
    *endpoint = parsed;
    return true;
}

static char* format_number(char* out, unsigned value) {
    char digits[5];
    unsigned count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (count) *out++ = digits[--count];
    return out;
}

void mr_format_endpoint(const mr_endpoint* endpoint, char text[MR_ENDPOINT_TEXT_SIZE]) {
    const mr_endpoint fallback = {{127, 0, 0, 1}, 8000};
    if (!endpoint || !endpoint->port) endpoint = &fallback;
    for (unsigned i = 0; i < 4; ++i) {
        text = format_number(text, endpoint->address[i]);
        *text++ = i == 3 ? ':' : '.';
    }
    *format_number(text, endpoint->port) = 0;
}

mr_transfer_status mr_open_connection_keyboard(const mr_transport_driver* driver,
                                               const mr_endpoint* initial, mr_endpoint* endpoint) {
    if (!endpoint) return MR_TRANSFER_INVALID_ARGUMENT;
    if (!driver || !driver->keyboard) return MR_TRANSFER_UNAVAILABLE;
    char text[MR_ENDPOINT_TEXT_SIZE];
    mr_format_endpoint(initial, text);
    return driver->keyboard(driver->context, text, endpoint);
}

bool mr_transport_init(mr_transport* session, const mr_transport_driver* driver,
                       void* rx, void* tx, uint32_t capacity) {
    if (!session || !driver || !driver->open || !driver->close || !driver->read ||
        !driver->write || !driver->now_ms || !rx || !tx || rx == tx ||
        !capacity || capacity > MR_BUS_LIMIT) return false;
    memset(session, 0, sizeof(*session));
    session->driver = *driver;
    session->rx = rx;
    session->tx = tx;
    session->capacity = capacity;
    return true;
}

bool mr_transport_bind(mr_transport* session, mr_memory_bus* memory, void* network, size_t bytes) {
    // Only the Hub fills the history of a buffered lane. The network copy
    // needs the live mailboxes alone.
    if (!session || session->opened || !memory || !mr_bus_valid(memory) || !network ||
        network == memory || ((uintptr_t)network & 3u) || bytes < MR_BUS_BYTES(memory->capacity) ||
        memory->capacity > session->capacity ||
        (session->game && (memory->mod_id != session->game || memory->protocol != session->protocol)))
        return false;
    mr_transport_lane* lane = &session->lanes[mr_bus_lane(memory)];
    if (lane->memory) return lane->memory == memory && lane->network == network;
    for (unsigned i = 0; i < MR_BUS_LANES; ++i)
        if (session->lanes[i].network == network) return false;

    memset(network, 0, sizeof(mr_memory_bus));
    mr_memory_bus* bus = network;
    bus->capacity = memory->capacity;
    // The guest-only mailboxes have no Hub signature. Their sequences are
    // distinct from the shared-memory sequences across a transport switch.
    for (unsigned i = 0; i <= MR_BUS_PEERS; ++i) {
        mr_mailbox* slot = (mr_mailbox*)((uint8_t*)bus + mr_bus_offset(bus->capacity, i));
        memset(slot, 0, sizeof(*slot));
        slot->sequence = 0x80000001u;
    }
    lane->memory = memory;
    lane->network = bus;
    lane->sent_sequence = 0x80000001u;
    lane->stale_sequence = 0;
    lane->sent_at = 0;
    session->game = memory->mod_id;
    session->protocol = memory->protocol;
    return true;
}

static uint32_t word(const uint8_t* data, unsigned index) {
    data += index * 4;
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
}

/* Bytes a payload may take behind the frames already queued in tx. */
static uint32_t tx_space(const mr_transport* session) {
    const uint32_t free = MR_RELAY_HEADER_SIZE + session->capacity - session->tx_size;
    return free < MR_RELAY_HEADER_SIZE ? 0 : free - MR_RELAY_HEADER_SIZE;
}

static uint8_t* tx_payload(mr_transport* session) {
    return session->tx + session->tx_size + MR_RELAY_HEADER_SIZE;
}

/* Appends a frame whose payload is already in place behind the queued ones. */
static void header(mr_transport* session, uint32_t type, uint32_t kind, uint32_t size) {
    const uint32_t fields[] = {MR_RELAY_MAGIC, type, session->game, session->protocol,
                               session->room, 0, kind, size};
    uint8_t* out = session->tx + session->tx_size;
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j)
            out[i * 4 + j] = (uint8_t)(fields[i] >> (24 - 8 * j));
    session->tx_size += MR_RELAY_HEADER_SIZE + size;
}

static void clear_peer(mr_transport* session, unsigned slot) {
#if MODRELAY_CHAT
    mr_chat_set_name(session->chat, session->peers[slot], 0, 0);
#endif
    session->peers[slot] = 0;
    for (unsigned i = 0; i < MR_BUS_LANES; ++i) {
        mr_memory_bus* bus = session->lanes[i].network;
        if (bus) mr_bus_write(bus, slot + 1, 0, 0, NULL, 0);
    }
}

static mr_transfer_status stop(mr_transport* session, mr_transfer_status status) {
    if (session->opened) session->driver.close(session->driver.context);
    session->opened = false;
    session->retry_pending = false;
    session->mode = MR_TRANSPORT_MEMORY;
    session->self = 0;
    for (unsigned i = 0; i < MR_BUS_PEERS; ++i)
        if (session->peers[i]) clear_peer(session, i);
    // Discard unsent snapshots from the previous network session. The game
    // thread owns the outgoing mailbox, so remember its sequence instead of
    // changing it. A write in flight completes with the next sequence.
    for (unsigned i = 0; i < MR_BUS_LANES; ++i) {
        mr_transport_lane* lane = &session->lanes[i];
        if (!lane->network) continue;
        const mr_mailbox* outgoing = (const mr_mailbox*)(lane->network + 1);
        lane->sent_sequence = lane->stale_sequence = mr_config_load(&outgoing->sequence);
    }
    return session->status = status;
}

static mr_transfer_status retry(mr_transport* session) {
    const bool reconnect = session->driver.reconnect_after_loss &&
        (session->self || session->retries) && session->retries < RetryLimit;
    stop(session, MR_TRANSFER_DISCONNECTED);
    if (reconnect) {
        session->retry_pending = true;
        session->retry_at = session->driver.now_ms(session->driver.context) + RetryDelay;
        session->status = MR_TRANSFER_PENDING;
    }
    return session->status;
}

bool mr_transport_bind_lanes(mr_transport* session, mr_memory_bus* const* lanes, unsigned count,
                             void* network, size_t bytes) {
    uint8_t* mailboxes = network;
    for (unsigned i = 0; i < count; ++i) {
        if (!lanes[i]) return false;
        const size_t size = MR_BUS_BYTES(lanes[i]->capacity);
        if (size > bytes || !mr_transport_bind(session, lanes[i], mailboxes, bytes)) return false;
        mailboxes += size;
        bytes -= size;
    }
    return true;
}

bool mr_transport_set_source_title(mr_transport* session, const char* title) {
    if (!session || !title || session->opened) return false;
    unsigned size = 0;
    while (size <= MR_RELAY_SOURCE_TITLE_MAX && title[size]) ++size;
    if (size > MR_RELAY_SOURCE_TITLE_MAX || size > session->capacity) return false;
    for (unsigned i = 0; i < size; ++i) session->source_title[i] = title[i];
    session->source_title_size = (uint8_t)size;
    return true;
}

static mr_transfer_status start(mr_transport* session) {
    if (!session->driver.open(session->driver.context, &session->endpoint))
        return session->status = MR_TRANSFER_DISCONNECTED;
    session->opened = true;
    session->started = session->driver.now_ms(session->driver.context);
    session->rx_used = 0;
    session->rx_skip = 0;
    session->tx_used = session->tx_size = 0;
    session->next_lane = 0;
    session->announce_source = session->source_title_size != 0;
    session->announced_nickname[0] = 0;
    header(session, Hello, 0, 0);
    return session->status = MR_TRANSFER_PENDING;
}

mr_transfer_status mr_transport_connect(mr_transport* session, const mr_endpoint* endpoint, uint32_t room) {
    if (!session || !endpoint || !endpoint->port || !room || !session->lanes[0].memory)
        return MR_TRANSFER_INVALID_ARGUMENT;
    if (session->opened || session->retry_pending) return MR_TRANSFER_UNAVAILABLE;
    session->endpoint = *endpoint;
    session->room = room;
    session->retries = 0;
    return start(session);
}

void mr_transport_bind_nickname(mr_transport* session, const mr_config_slot* slot) {
    if (session) session->nickname_slot = slot;
}

#if MODRELAY_CHAT
void mr_transport_bind_chat(mr_transport* session, mr_chat* chat) {
    if (session && !session->opened) session->chat = chat;
}
#endif

mr_transfer_status mr_transport_set_mode(mr_transport* session, mr_transport_mode mode) {
    if (!session) return MR_TRANSFER_INVALID_ARGUMENT;
    if (mode == MR_TRANSPORT_MEMORY) return stop(session, MR_TRANSFER_OK);
    if (mode != MR_TRANSPORT_NETWORK) return MR_TRANSFER_INVALID_ARGUMENT;
    return session->opened || session->retry_pending ? session->status : MR_TRANSFER_UNAVAILABLE;
}

void mr_transport_refresh(mr_transport* session, const mr_memory_bus* memory) {
    if (!session || !memory) return;
    const uint32_t lane = mr_bus_lane(memory);
    if (lane < MR_BUS_LANES && session->lanes[lane].memory == memory)
        session->lanes[lane].sent_sequence = 0;
}

static bool dispatch(mr_transport* session, const uint8_t* frame) {
    const uint32_t type = word(frame, 1), peer = word(frame, 5);
    const uint32_t size = word(frame, 7);
    uint32_t kind = word(frame, 6);
    if (type == Welcome) {
        if (session->self || kind || size) return false;
        session->self = peer;
        session->retries = 0;
        session->mode = MR_TRANSPORT_NETWORK;
        session->status = MR_TRANSFER_OK;
        return true;
    }
    if (!session->self || peer == session->self) return false;
    unsigned slot = 0;
    while (slot < MR_BUS_PEERS && session->peers[slot] != peer) ++slot;
    if (type == Arrived) {
        if (kind || size) return false;
        if (slot < MR_BUS_PEERS) return true;
        for (slot = 0; slot < MR_BUS_PEERS; ++slot) {
            if (session->peers[slot]) continue;
            session->peers[slot] = peer;
            session->announced_nickname[0] = 0;
            // A newly joined peer also needs infrequently published lanes.
            for (unsigned i = 0; i < MR_BUS_LANES; ++i)
                if (session->lanes[i].network)
                    session->lanes[i].sent_sequence = 0;
            return true;
        }
        return false;
    }
    if (type == Left) {
        if (kind || size) return false;
        if (slot < MR_BUS_PEERS) clear_peer(session, slot);
        return true;
    }
    if (type != Data || !kind || !size) return false;
#if MODRELAY_CHAT
    // Names and chat lines, sent alike by consoles and Hubs.
    if (kind == MR_RELAY_PROFILE_KIND || kind == MR_RELAY_CHAT_KIND) {
        const char* text = (const char*)frame + MR_RELAY_HEADER_SIZE;
        if (slot >= MR_BUS_PEERS || !session->chat) return true;
        if (kind == MR_RELAY_PROFILE_KIND) mr_chat_set_name(session->chat, peer, text, size);
        else mr_chat_add(session->chat, peer, mr_chat_name_of(session->chat, peer), text, size);
        return true;
    }
#endif
    const bool packed = mr_relay_packed(kind);
    if (packed) kind &= ~MR_RELAY_PACKED;
    const unsigned lane = kind >> 24;
    if (slot >= MR_BUS_PEERS || lane >= MR_BUS_LANES) return true;
    mr_memory_bus* bus = session->lanes[lane].network;
    const uint32_t message_kind = kind & MR_BUS_KIND_LIMIT;
    const uint8_t* payload = frame + MR_RELAY_HEADER_SIZE;
    if (!bus || !message_kind) return true;
    if (!packed) {
        if (size <= bus->capacity) mr_bus_write(bus, slot + 1, peer, message_kind, payload, size);
        return true;
    }
    const uint32_t total = mr_relay_unpacked_size(payload, size);
    if (!total || total > bus->capacity) return true;
    mr_relay_unpack(payload, mr_bus_begin_write(bus, slot + 1), total);
    mr_bus_end_write(bus, slot + 1, peer, message_kind, total);
    return true;
}

typedef enum { LaneIdle, LaneQueued, LaneFull } lane_result;

/* Copies the lane's unsent snapshot behind the queued frames, packed when
 * that saves bytes. The game thread may be publishing the next snapshot, so
 * the copy counts only if the mailbox sequence did not move meanwhile. */
static lane_result queue_lane(mr_transport* session, unsigned index, uint32_t now) {
    mr_transport_lane* lane = &session->lanes[index];
    if (!lane->network) return LaneIdle;
    const mr_mailbox* slot = (const mr_mailbox*)(lane->network + 1);
    const uint32_t sequence = mr_config_load(&slot->sequence);
    if (!sequence || (sequence & 1u) || sequence == lane->sent_sequence ||
        sequence - lane->stale_sequence <= 1u) return LaneIdle;
    // A lane reset for a newly joined peer is sent without waiting.
    const uint32_t interval = session->driver.send_interval_ms;
    if (interval && lane->sent_sequence && now - lane->sent_at < interval) return LaneIdle;
    const uint32_t size = slot->size, kind = slot->kind;
    if (!size || size > lane->network->capacity || !kind || kind > MR_BUS_KIND_LIMIT) return LaneIdle;
    const uint32_t space = tx_space(session);
    const uint8_t* source = (const uint8_t*)(slot + 1);
    uint8_t* out = tx_payload(session);
    uint32_t wire_kind = (index << 24) | kind;
    uint32_t wire_size = mr_relay_pack(source, size, out, space < size ? space : size - 1u);
    if (wire_size) {
        wire_kind |= MR_RELAY_PACKED;
    } else {
        if (size > space) return LaneFull;
        for (uint32_t i = 0; i < size; ++i) out[i] = source[i];
        wire_size = size;
    }
    mr_config_fence();
    if (mr_config_load(&slot->sequence) != sequence) return LaneIdle;
    lane->sent_sequence = sequence;
    lane->sent_at = now;
    header(session, Data, wire_kind, wire_size);
    return LaneQueued;
}

/* Queues every frame that is due and fits, so one write carries them all.
 * Returns true when a snapshot had to wait for the next write. */
static bool queue_frames(mr_transport* session) {
    if (session->announce_source && session->source_title_size <= tx_space(session)) {
        session->announce_source = false;
        uint8_t* out = tx_payload(session);
        for (unsigned i = 0; i < session->source_title_size; ++i)
            out[i] = (uint8_t)session->source_title[i];
        header(session, Data, MR_RELAY_SOURCE_KIND, session->source_title_size);
    }
    const char* nickname = session->nickname_slot ?
        session->nickname_slot->applied.text : MR_DEFAULT_NICKNAME;
    unsigned length = 0;
    while (length < MR_CONFIG_TEXT_SIZE && nickname[length]) ++length;
    if (length && length < MR_CONFIG_TEXT_SIZE && length <= tx_space(session)) {
        unsigned common = 0;
        while (common < length && nickname[common] == session->announced_nickname[common]) ++common;
        if (common != length || session->announced_nickname[length]) {
            uint8_t* out = tx_payload(session);
            for (unsigned i = 0; i < length; ++i)
                out[i] = session->announced_nickname[i] = nickname[i];
            session->announced_nickname[length] = 0;
            header(session, Data, MR_RELAY_PROFILE_KIND, length);
        }
    }
#if MODRELAY_CHAT
    // A message the game queued, then its line in the chat.
    const char* message = mr_chat_next(session->chat);
    if (message) {
        unsigned size = 0;
        while (size < MR_CHAT_TEXT && message[size]) ++size;
        if (size && size <= tx_space(session)) {
            uint8_t* out = tx_payload(session);
            for (unsigned i = 0; i < size; ++i) out[i] = (uint8_t)message[i];
            header(session, Data, MR_RELAY_CHAT_KIND, size);
            mr_chat_add(session->chat, 0, length ? nickname : MR_DEFAULT_NICKNAME, message, size);
            mr_chat_sent(session->chat);
        } else if (!size) {
            mr_chat_sent(session->chat);
        }
    }
#endif
    const uint32_t now = session->driver.now_ms(session->driver.context);
    const unsigned first = session->next_lane;
    for (unsigned i = 0; i < MR_BUS_LANES; ++i) {
        const unsigned index = (first + i) % MR_BUS_LANES;
        const lane_result result = queue_lane(session, index, now);
        if (result == LaneFull) {
            session->next_lane = index;
            return true;
        }
        if (result == LaneQueued) session->next_lane = (index + 1) % MR_BUS_LANES;
    }
    return false;
}

/* Consumes the complete frames in rx and keeps a trailing partial one. */
static bool parse(mr_transport* session) {
    uint32_t cursor = 0;
    while (session->rx_used - cursor >= MR_RELAY_HEADER_SIZE) {
        const uint8_t* frame = session->rx + cursor;
        const uint32_t size = word(frame, 7);
        if (word(frame, 0) != MR_RELAY_MAGIC || word(frame, 2) != session->game ||
            word(frame, 3) != session->protocol || word(frame, 4) != session->room ||
            !word(frame, 5) || size > MR_BUS_LIMIT) return false;
        const uint32_t available = session->rx_used - cursor - MR_RELAY_HEADER_SIZE;
        if (size > session->capacity) {
            // No lane of this session can hold the payload. Drop it.
            if (!session->self || word(frame, 1) != Data || !word(frame, 6)) return false;
            if (size > available) {
                session->rx_skip = size - available;
                cursor = session->rx_used;
                break;
            }
        } else {
            if (size > available) break;
            if (!dispatch(session, frame)) return false;
        }
        cursor += MR_RELAY_HEADER_SIZE + size;
    }
    session->rx_used -= cursor;
    // Without a consumed frame there is nothing to move.
    if (cursor)
        for (uint32_t i = 0; i < session->rx_used; ++i) session->rx[i] = session->rx[cursor + i];
    return true;
}

mr_transfer_status mr_transport_poll(mr_transport* session) {
    if (!session) return MR_TRANSFER_INVALID_ARGUMENT;
    if (session->retry_pending) {
        const uint32_t now = session->driver.now_ms(session->driver.context);
        if ((uint32_t)(now - session->retry_at) >= UINT32_C(0x80000000)) return session->status;
        session->retry_pending = false;
        ++session->retries;
        if (start(session) != MR_TRANSFER_PENDING) return retry(session);
    }
    if (!session->opened) return session->status;
    mr_transport_driver* driver = &session->driver;
    if (!session->self && driver->now_ms(driver->context) - session->started >= ConnectTimeout)
        return retry(session);

    // One write and one read usually move everything. Each is a system call,
    // so repeat only while a buffer was filled completely.
    for (unsigned i = 0; i < PollOperations; ++i) {
        bool more = false;
        if (session->self && session->tx_used == session->tx_size) {
            session->tx_used = session->tx_size = 0;
            more = queue_frames(session);
        }
        if (session->tx_used < session->tx_size) {
            const uint32_t remaining = session->tx_size - session->tx_used;
            const int count = driver->write(driver->context, session->tx + session->tx_used, remaining);
            if (count == MR_IO_AGAIN) {
                more = false;
            } else {
                if (count <= 0 || (uint32_t)count > remaining) return retry(session);
                session->tx_used += (uint32_t)count;
                more = more && (uint32_t)count == remaining;
            }
        }
        const uint32_t limit = MR_RELAY_HEADER_SIZE + session->capacity;
        const uint32_t space = session->rx_skip
            ? (session->rx_skip < limit ? session->rx_skip : limit) : limit - session->rx_used;
        const int count = driver->read(driver->context, session->rx + session->rx_used, space);
        if (count != MR_IO_AGAIN) {
            if (count <= 0 || (uint32_t)count > space) return retry(session);
            if (session->rx_skip) {
                session->rx_skip -= (uint32_t)count;
            } else {
                session->rx_used += (uint32_t)count;
                if (!parse(session)) return stop(session, MR_TRANSFER_DISCONNECTED);
            }
            more = more || (uint32_t)count == space;
        }
        if (!more) break;
    }
    return session->status;
}

static mr_memory_bus* selected_bus(const mr_transport* session, const mr_memory_bus* memory) {
    if (!memory) return NULL;
    if (!session || session->mode == MR_TRANSPORT_MEMORY) return (mr_memory_bus*)memory;
    const uint32_t lane = mr_bus_lane(memory);
    if (lane >= MR_BUS_LANES || session->lanes[lane].memory != memory) return NULL;
    return session->lanes[lane].network;
}

mr_transfer_status mr_transport_send(mr_transport* session, mr_memory_bus* memory,
                                    uint32_t kind, const void* data, uint32_t size) {
    if (!memory || !kind || kind > MR_BUS_KIND_LIMIT || !data || !size || size > memory->capacity)
        return MR_TRANSFER_INVALID_ARGUMENT;
    mr_memory_bus* bus = selected_bus(session, memory);
    return bus && mr_bus_write(bus, 0, 0, kind, data, size) ? MR_TRANSFER_OK : MR_TRANSFER_UNAVAILABLE;
}

mr_transfer_status mr_transport_receive(const mr_transport* session, const mr_memory_bus* memory,
                                       unsigned slot, uint32_t after, mr_message* message,
                                       void* data, uint32_t capacity) {
    if (!memory || slot >= MR_BUS_PEERS || !message) return MR_TRANSFER_INVALID_ARGUMENT;
    const mr_memory_bus* bus = selected_bus(session, memory);
    return bus && mr_bus_read(bus, slot + 1, after, message, data, capacity)
        ? MR_TRANSFER_OK : MR_TRANSFER_UNAVAILABLE;
}
