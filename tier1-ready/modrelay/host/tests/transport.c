#include <modrelay/transport.h>
#include <stdio.h>

enum { Capacity = 512, LaneBytes = MR_BUS_BYTES(Capacity), Wire = 4096 };
enum { Hello = 1, Data, Welcome, Arrived };
enum { Protocol = 2, Room = 9, Self = 5, Peer = 7 };
static uint32_t game;

typedef struct {
    uint8_t incoming[Wire], outgoing[Wire];
    unsigned incoming_size, incoming_read, outgoing_size, reads, writes;
    uint32_t now;
} Socket;

static bool open_socket(void* context, const mr_endpoint* endpoint) {
    (void)context;
    return endpoint->port == 8000;
}
static void close_socket(void* context) { (void)context; }
static int read_socket(void* context, void* data, unsigned size) {
    Socket* socket = context;
    ++socket->reads;
    unsigned count = socket->incoming_size - socket->incoming_read;
    if (!count) return MR_IO_AGAIN;
    if (count > size) count = size;
    memcpy(data, socket->incoming + socket->incoming_read, count);
    socket->incoming_read += count;
    return (int)count;
}
static int write_socket(void* context, const void* data, unsigned size) {
    Socket* socket = context;
    ++socket->writes;
    if (size > Wire - socket->outgoing_size) return MR_IO_FAILED;
    memcpy(socket->outgoing + socket->outgoing_size, data, size);
    socket->outgoing_size += size;
    return (int)size;
}
static uint32_t clock_ms(void* context) { return ((Socket*)context)->now; }

static uint32_t word(const uint8_t* data, unsigned index) {
    data += index * 4;
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
}

static void feed(Socket* socket, uint32_t type, uint32_t peer, uint32_t kind,
                 const void* payload, uint32_t size) {
    const uint32_t fields[] = {MR_RELAY_MAGIC, type, game, Protocol, Room, peer, kind, size};
    uint8_t* out = socket->incoming + socket->incoming_size;
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j) out[i * 4 + j] = (uint8_t)(fields[i] >> (24 - 8 * j));
    if (size) memcpy(out + MR_RELAY_HEADER_SIZE, payload, size);
    socket->incoming_size += MR_RELAY_HEADER_SIZE + size;
}

/* Finds the next frame of the given lane in the bytes the session wrote. */
static const uint8_t* sent_frame(const Socket* socket, unsigned* cursor, unsigned lane) {
    while (*cursor < socket->outgoing_size) {
        const uint8_t* frame = socket->outgoing + *cursor;
        *cursor += MR_RELAY_HEADER_SIZE + word(frame, 7);
        if (word(frame, 1) == Data && ((word(frame, 6) & ~MR_RELAY_PACKED) >> 24) == lane) return frame;
    }
    return NULL;
}

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

/* The format as documented, one byte at a time: the fast paths must match it. */
static uint32_t reference_pack(const uint8_t* data, uint32_t size, uint8_t* out, uint32_t limit) {
    if (limit < MR_RELAY_PACKED_PREFIX) return 0;
    for (unsigned i = 0; i < 4; ++i) out[i] = (uint8_t)(size >> (24 - 8 * i));
    uint32_t used = MR_RELAY_PACKED_PREFIX, offset = 0;
    while (offset < size) {
        if (used == limit) return 0;
        uint8_t* mask = &out[used++];
        *mask = 0;
        for (unsigned bit = 0; bit < 8 && offset < size; ++bit) {
            const uint32_t chunk = size - offset < 4 ? size - offset : 4;
            uint8_t present = 0;
            for (uint32_t i = 0; i < chunk; ++i) present |= data[offset + i];
            if (present) {
                if (limit - used < chunk) return 0;
                for (uint32_t i = 0; i < chunk; ++i) out[used++] = data[offset + i];
                *mask |= (uint8_t)(1u << bit);
            }
            offset += chunk;
        }
    }
    return used;
}

static int packing(void) {
    uint8_t data[61] = {0}, packed[80], restored[61];
    data[5] = 1; data[40] = 2; data[60] = 3;
    for (uint32_t size = 1; size <= sizeof(data); ++size) {
        const uint32_t used = mr_relay_pack(data, size, packed, sizeof(packed));
        CHECK(used && mr_relay_unpacked_size(packed, used) == size);
        memset(restored, 0xff, sizeof(restored));
        mr_relay_unpack(packed, restored, size);
        CHECK(!memcmp(data, restored, size));
        CHECK(!mr_relay_unpacked_size(packed, used - 1));
        CHECK(!mr_relay_pack(data, size, packed, used - 1));
    }
    // Sparse snapshots long enough for whole groups, against every limit.
    static uint8_t big[333], expected[400], actual[400], back[333];
    uint32_t seed = 1;
    for (unsigned round = 0; round < 40; ++round) {
        for (uint32_t i = 0; i < sizeof(big); ++i) {
            seed = seed * 1103515245u + 12345u;
            big[i] = (seed >> 16) % (round % 4 + 2) ? 0 : (uint8_t)(seed >> 8);
        }
        const uint32_t size = sizeof(big) - round * 7;
        for (uint32_t limit = 0; limit <= sizeof(actual); ++limit) {
            const uint32_t want = reference_pack(big, size, expected, limit);
            CHECK(mr_relay_pack(big, size, actual, limit) == want);
            CHECK(!want || !memcmp(expected, actual, want));
        }
        const uint32_t used = mr_relay_pack(big, size, actual, sizeof(actual));
        CHECK(used && mr_relay_unpacked_size(actual, used) == size);
        memset(back, 0xff, sizeof(back));
        mr_relay_unpack(actual, back, size);
        CHECK(!memcmp(big, back, size));
    }
    const uint8_t stray_bit[] = {0, 0, 0, 4, 3, 1, 1, 1, 1};
    CHECK(!mr_relay_unpacked_size(stray_bit, sizeof(stray_bit)));
    const uint8_t empty[] = {0, 0, 0, 0};
    CHECK(!mr_relay_unpacked_size(empty, sizeof(empty)));
    CHECK(mr_relay_packed(MR_RELAY_PACKED | 0x0f000001u) && !mr_relay_packed(MR_RELAY_PROFILE_KIND));
    return 0;
}

int main(void) {
    if (packing()) return 1;

    // Lane zero keeps a history for the Hub. Its network copy has none.
    static uint32_t buffered[MR_BUS_BUFFERED_BYTES(Capacity) / 4], memory[LaneBytes / 4];
    static uint32_t network[2][LaneBytes / 4];
    static uint8_t rx[Capacity + MR_RELAY_HEADER_SIZE], tx[Capacity + MR_RELAY_HEADER_SIZE];
    static Socket socket;
    static mr_transport session;
    mr_memory_bus* lanes[2] = {(mr_memory_bus*)buffered, (mr_memory_bus*)memory};
    const mr_transport_driver driver = {&socket, NULL, open_socket, close_socket, read_socket,
                                        write_socket, clock_ms, false, 50};
    CHECK(mr_transport_init(&session, &driver, rx, tx, Capacity));
    CHECK(mr_bus_init_channel(lanes[0], sizeof(buffered), "transport-test", Protocol, Capacity, 0, 1u << 1));
    CHECK(mr_bus_init_channel(lanes[1], LaneBytes, "transport-test", Protocol, Capacity, 1, 0));
    CHECK(lanes[0]->bytes == sizeof(buffered));
    CHECK(!mr_transport_bind(&session, lanes[0], network[0], LaneBytes - 4));
    for (unsigned i = 0; i < 2; ++i)
        CHECK(mr_transport_bind(&session, lanes[i], network[i], LaneBytes));
    game = session.game;
    const mr_endpoint endpoint = {{127, 0, 0, 1}, 8000};
    CHECK(mr_transport_connect(&session, &endpoint, Room) == MR_TRANSFER_PENDING);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_PENDING);
    CHECK(socket.outgoing_size == MR_RELAY_HEADER_SIZE && word(socket.outgoing, 1) == Hello);

    // One read delivers the handshake, a plain frame, a packed one and the
    // start of a third. The partial frame waits for the rest.
    uint8_t dense[64], sparse[200] = {0}, packed[200];
    for (unsigned i = 0; i < sizeof(dense); ++i) dense[i] = (uint8_t)(i + 1);
    sparse[0] = 9; sparse[199] = 8;
    const uint32_t packed_size = mr_relay_pack(sparse, sizeof(sparse), packed, sizeof(packed));
    CHECK(packed_size && packed_size < 20);
    feed(&socket, Welcome, Self, 0, NULL, 0);
    feed(&socket, Arrived, Peer, 0, NULL, 0);
    feed(&socket, Data, Peer, 3, dense, sizeof(dense));
    feed(&socket, Data, Peer, MR_RELAY_PACKED | (1u << 24) | 4, packed, packed_size);
    feed(&socket, Data, Peer, 5, dense, sizeof(dense));
    const unsigned complete = socket.incoming_size;
    socket.incoming_size -= 10;
    socket.reads = 0;
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK && socket.reads == 1);
    CHECK(session.mode == MR_TRANSPORT_NETWORK && session.peers[0] == Peer);
    mr_message message;
    uint8_t received[Capacity];
    CHECK(mr_transport_receive(&session, lanes[0], 0, 0, &message, received, Capacity) == MR_TRANSFER_OK);
    CHECK(message.kind == 3 && message.size == sizeof(dense) && !memcmp(received, dense, sizeof(dense)));
    CHECK(mr_transport_receive(&session, lanes[1], 0, 0, &message, received, Capacity) == MR_TRANSFER_OK);
    CHECK(message.kind == 4 && message.size == sizeof(sparse) && !memcmp(received, sparse, sizeof(sparse)));
    socket.incoming_size = complete;
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
    CHECK(mr_transport_receive(&session, lanes[0], 0, message.sequence, &message, received, Capacity) ==
          MR_TRANSFER_OK && message.kind == 5);

    // Both lanes leave in one write. Only the sparse snapshot is packed.
    socket.outgoing_size = socket.writes = 0;
    socket.now = 1000;
    CHECK(mr_transport_send(&session, lanes[0], 1, dense, sizeof(dense)) == MR_TRANSFER_OK);
    CHECK(mr_transport_send(&session, lanes[1], 2, sparse, sizeof(sparse)) == MR_TRANSFER_OK);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK && socket.writes == 1);
    unsigned cursor = 0;
    const uint8_t* frame = sent_frame(&socket, &cursor, 0);
    CHECK(frame && word(frame, 6) == 1 && word(frame, 7) == sizeof(dense) &&
          !memcmp(frame + MR_RELAY_HEADER_SIZE, dense, sizeof(dense)));
    cursor = 0;
    frame = sent_frame(&socket, &cursor, 1);
    CHECK(frame && word(frame, 6) == (MR_RELAY_PACKED | (1u << 24) | 2));
    CHECK(mr_relay_unpacked_size(frame + MR_RELAY_HEADER_SIZE, word(frame, 7)) == sizeof(sparse));
    mr_relay_unpack(frame + MR_RELAY_HEADER_SIZE, received, sizeof(sparse));
    CHECK(!memcmp(received, sparse, sizeof(sparse)));

    // A lane waits for the platform's send interval and then sends the latest.
    socket.outgoing_size = socket.writes = 0;
    socket.now = 1020;
    dense[0] = 100;
    CHECK(mr_transport_send(&session, lanes[0], 1, dense, sizeof(dense)) == MR_TRANSFER_OK);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK && !socket.writes);
    dense[0] = 101;
    CHECK(mr_transport_send(&session, lanes[0], 1, dense, sizeof(dense)) == MR_TRANSFER_OK);
    socket.now = 1050;
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK && socket.writes == 1);
    cursor = 0;
    frame = sent_frame(&socket, &cursor, 0);
    CHECK(frame && frame[MR_RELAY_HEADER_SIZE] == 101 && !sent_frame(&socket, &cursor, 0));

    // A refresh repeats the last snapshot for a publisher that paused.
    socket.outgoing_size = socket.writes = 0;
    socket.now = 2000;
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK && !socket.writes);
    mr_transport_refresh(&session, lanes[0]);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK && socket.writes == 1);
    cursor = 0;
    frame = sent_frame(&socket, &cursor, 0);
    CHECK(frame && frame[MR_RELAY_HEADER_SIZE] == 101 && !sent_frame(&socket, &cursor, 0));

    // Leaving the network drops what the game published meanwhile.
    CHECK(mr_transport_send(&session, lanes[0], 1, dense, sizeof(dense)) == MR_TRANSFER_OK);
    CHECK(mr_transport_set_mode(&session, MR_TRANSPORT_MEMORY) == MR_TRANSFER_OK);
    socket.incoming_size = socket.incoming_read = socket.outgoing_size = 0;
    socket.now = 5000;
    CHECK(mr_transport_connect(&session, &endpoint, Room) == MR_TRANSFER_PENDING);
    feed(&socket, Welcome, Self, 0, NULL, 0);
    feed(&socket, Arrived, Peer, 0, NULL, 0);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
    CHECK(mr_transport_poll(&session) == MR_TRANSFER_OK);
    cursor = 0;
    CHECK(!sent_frame(&socket, &cursor, 0));

    // A mod binds all its lanes from one reserve, each taking only its live mailboxes.
    static mr_transport other;
    static uint32_t reserve[2 * LaneBytes / 4];
    CHECK(mr_transport_init(&other, &driver, rx, tx, Capacity));
    CHECK(!mr_transport_bind_lanes(&other, lanes, 2, reserve, sizeof(reserve) - 4));
    CHECK(mr_transport_init(&other, &driver, rx, tx, Capacity));
    CHECK(mr_transport_bind_lanes(&other, lanes, 2, reserve, sizeof(reserve)));
    CHECK(other.lanes[mr_bus_lane(lanes[0])].network == (mr_memory_bus*)reserve);
    CHECK(other.lanes[mr_bus_lane(lanes[1])].network == (mr_memory_bus*)(reserve + LaneBytes / 4));
    puts("TRANSPORT_OK");
    return 0;
}
