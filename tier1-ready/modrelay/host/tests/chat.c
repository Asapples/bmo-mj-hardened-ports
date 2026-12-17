/* chat.h: the game's chat block, and the native transport that fills it. */
#include <modrelay/chat.h>
#include <modrelay/nickname.h>
#include <modrelay/transport.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

enum { Capacity = 1024, LaneBytes = MR_BUS_BYTES(Capacity), Wire = 8192 };
enum { Hello = 1, Data, Welcome, Arrived, Left };
enum { Protocol = 2, Room = 3, Self = 5, Peer = 7 };
static uint32_t game;

typedef struct {
    uint8_t incoming[Wire], outgoing[Wire];
    unsigned incoming_size, incoming_read, outgoing_size;
} Socket;

static bool open_socket(void* context, const mr_endpoint* endpoint) { (void)context; return endpoint->port != 0; }
static void close_socket(void* context) { (void)context; }
static int read_socket(void* context, void* data, unsigned size) {
    Socket* socket = context;
    unsigned count = socket->incoming_size - socket->incoming_read;
    if (!count) return MR_IO_AGAIN;
    if (count > size) count = size;
    memcpy(data, socket->incoming + socket->incoming_read, count);
    socket->incoming_read += count;
    return (int)count;
}
static int write_socket(void* context, const void* data, unsigned size) {
    Socket* socket = context;
    if (size > Wire - socket->outgoing_size) return MR_IO_FAILED;
    memcpy(socket->outgoing + socket->outgoing_size, data, size);
    socket->outgoing_size += size;
    return (int)size;
}
static uint32_t clock_ms(void* context) { (void)context; return 0; }

static uint32_t word(const uint8_t* data, unsigned index) {
    data += index * 4;
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
}

static void feed(Socket* socket, uint32_t type, uint32_t peer, uint32_t kind, const void* payload, uint32_t size) {
    const uint32_t fields[] = {MR_RELAY_MAGIC, type, game, Protocol, Room, peer, kind, size};
    uint8_t* out = socket->incoming + socket->incoming_size;
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j) out[i * 4 + j] = (uint8_t)(fields[i] >> (24 - 8 * j));
    if (size) memcpy(out + MR_RELAY_HEADER_SIZE, payload, size);
    socket->incoming_size += MR_RELAY_HEADER_SIZE + size;
}

/* The payload of the first sent frame of this kind, or null. */
static const uint8_t* sent(const Socket* socket, uint32_t kind, uint32_t* size) {
    for (unsigned at = 0; at + MR_RELAY_HEADER_SIZE <= socket->outgoing_size;) {
        const uint8_t* frame = socket->outgoing + at;
        if (word(frame, 1) == Data && word(frame, 6) == kind) {
            *size = word(frame, 7);
            return frame + MR_RELAY_HEADER_SIZE;
        }
        at += MR_RELAY_HEADER_SIZE + word(frame, 7);
    }
    return NULL;
}

static int block(void) {
    static mr_config_bus bus;
    static mr_chat chat;
    mr_config_init(&bus, "chat-test");
    CHECK(mr_chat_init(&chat, &bus));
    mr_config_seal(&bus);
    CHECK(mr_config_find(&bus, MR_CHAT_KEY) && chat.magic[0] == MR_CONFIG_MAGIC_0 &&
          chat.magic[1] == MR_CHAT_MAGIC_1 && chat.bytes == sizeof(chat) && chat.mod_id == bus.mod_id);

    // The outbox keeps MR_CHAT_OUTBOX messages, in order; blank ones are refused.
    CHECK(!mr_chat_next(&chat) && !mr_chat_queue(&chat, "   ") && !mr_chat_queue(&chat, ""));
    char text[16];
    for (unsigned i = 0; i < MR_CHAT_OUTBOX; ++i) {
        snprintf(text, sizeof text, "m%u", i);
        CHECK(mr_chat_queue(&chat, text));
    }
    CHECK(!mr_chat_queue(&chat, "full"));
    CHECK(!strcmp(mr_chat_next(&chat), "m0"));
    mr_chat_sent(&chat);
    CHECK(!strcmp(mr_chat_next(&chat), "m1") && mr_chat_queue(&chat, "m4"));
    for (unsigned i = 1; i <= MR_CHAT_OUTBOX; ++i) {
        snprintf(text, sizeof text, "m%u", i);
        CHECK(!strcmp(mr_chat_next(&chat), text));
        mr_chat_sent(&chat);
    }
    CHECK(!mr_chat_next(&chat));

    // Lines: control characters become spaces, malformed bytes go, a long
    // text is cut on a whole character, a blank one is dropped.
    mr_chat_line line;
    mr_chat_add(&chat, 0, "Robin", "a\tb\xff" "c", 5);
    CHECK(mr_chat_written(&chat) == 1 && mr_chat_read(&chat, 1, &line));
    CHECK(!line.peer && !strcmp(line.name, "Robin") && !strcmp(line.text, "a bc"));
    mr_chat_add(&chat, 4, NULL, " \x01 ", 3);
    CHECK(mr_chat_written(&chat) == 1);
    static char long_text[MR_CHAT_TEXT + 8];
    memset(long_text, 'x', MR_CHAT_TEXT - 2);
    memcpy(long_text + MR_CHAT_TEXT - 2, "\xc3\xa9\xc3\xa9", 4);   // "éé" across the end
    mr_chat_add(&chat, 4, "", long_text, (unsigned)strlen(long_text));
    CHECK(mr_chat_read(&chat, 2, &line) && line.peer == 4 && !line.name[0]);
    CHECK(strlen(line.text) == MR_CHAT_TEXT - 2);
    // Old lines give way.
    for (unsigned i = 0; i < MR_CHAT_LINES; ++i) mr_chat_add(&chat, 1, "n", "t", 1);
    CHECK(mr_chat_written(&chat) == MR_CHAT_LINES + 2);
    CHECK(!mr_chat_read(&chat, 2, &line) && mr_chat_read(&chat, 3, &line) && !mr_chat_read(&chat, 0, &line));
    CHECK(!mr_chat_read(&chat, MR_CHAT_LINES + 3, &line));

    // Names of the peers.
    mr_chat_set_name(&chat, 9, "Alice", 5);
    mr_chat_set_name(&chat, 9, "Alice II", 8);
    CHECK(!strcmp(mr_chat_name_of(&chat, 9), "Alice II") && !mr_chat_name_of(&chat, 8));
    mr_chat_set_name(&chat, 9, NULL, 0);
    CHECK(!mr_chat_name_of(&chat, 9));
    return 0;
}

static int network(void) {
    static uint32_t memory[LaneBytes / 4], mailboxes[LaneBytes / 4];
    static uint8_t rx[Capacity + MR_RELAY_HEADER_SIZE], tx[Capacity + MR_RELAY_HEADER_SIZE];
    static Socket socket;
    static mr_transport session;
    static mr_config_bus bus;
    static mr_chat chat;
    mr_config_init(&bus, "chat-test");
    CHECK(mr_chat_init(&chat, &bus));
    mr_config_slot* nickname = mr_profile_define(&bus);
    CHECK(nickname);
    mr_config_seal(&bus);
    const mr_transport_driver driver = {&socket, NULL, open_socket, close_socket, read_socket,
                                        write_socket, clock_ms, false, 0};
    mr_memory_bus* lane = (mr_memory_bus*)memory;
    CHECK(mr_transport_init(&session, &driver, rx, tx, Capacity));
    CHECK(mr_bus_init_channel(lane, LaneBytes, "chat-test", Protocol, Capacity, 0, 0));
    CHECK(mr_transport_bind(&session, lane, mailboxes, LaneBytes));
    mr_transport_bind_chat(&session, &chat);
    mr_transport_bind_nickname(&session, nickname);
    game = session.game;
    const mr_endpoint endpoint = {{127, 0, 0, 1}, 8000};
    CHECK(mr_transport_connect(&session, &endpoint, Room) == MR_TRANSFER_PENDING);

    // A peer's name, then its line; a line from a stranger is not kept.
    feed(&socket, Welcome, Self, 0, NULL, 0);
    feed(&socket, Arrived, Peer, 0, NULL, 0);
    feed(&socket, Data, Peer, MR_RELAY_PROFILE_KIND, "Alice", 5);
    feed(&socket, Data, Peer, MR_RELAY_CHAT_KIND, "Bonjour\n", 8);
    feed(&socket, Data, 99, MR_RELAY_CHAT_KIND, "intrus", 6);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
    mr_chat_line line;
    CHECK(mr_chat_written(&chat) == 1 && mr_chat_read(&chat, 1, &line));
    CHECK(line.peer == Peer && !strcmp(line.name, "Alice") && !strcmp(line.text, "Bonjour "));

    // The game's message leaves as a chat frame, and shows as this player's line.
    socket.outgoing_size = 0;
    CHECK(mr_chat_queue(&chat, "Salut !"));
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
    uint32_t size = 0;
    const uint8_t* payload = sent(&socket, MR_RELAY_CHAT_KIND, &size);
    CHECK(payload && size == 7 && !memcmp(payload, "Salut !", 7));
    CHECK(!mr_chat_next(&chat) && mr_chat_written(&chat) == 2 && mr_chat_read(&chat, 2, &line));
    CHECK(!line.peer && !strcmp(line.name, MR_DEFAULT_NICKNAME) && !strcmp(line.text, "Salut !"));

    // Every game uses this profile path: edits during an existing session,
    // including a reset to the account/fallback, must be announced again.
    const char* names[] = {"Citra", "Navi", "\xc3\x89pona", MR_DEFAULT_NICKNAME};
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        mr_config_publish(nickname, mr_profile_utf8(names[i], strlen(names[i])));
        socket.outgoing_size = 0;
        CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
        payload = sent(&socket, MR_RELAY_PROFILE_KIND, &size);
        CHECK(payload && size == strlen(names[i]) && !memcmp(payload, names[i], size));
        socket.outgoing_size = 0;
        CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
        CHECK(!sent(&socket, MR_RELAY_PROFILE_KIND, &size));
    }

    // A peer that leaves loses its name.
    feed(&socket, Left, Peer, 0, NULL, 0);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
    CHECK(!mr_chat_name_of(&chat, Peer));
    return 0;
}

int main(void) {
    if (block() || network()) return 1;
    puts("CHAT_OK");
    return 0;
}
