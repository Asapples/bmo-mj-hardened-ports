#include <modrelay/link.h>
#include <stdio.h>

enum { Capacity = 256, LaneBytes = MR_BUS_BYTES(Capacity) };

#define CHECK(condition) do { if (!(condition)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } } while (0)

typedef struct {
    mr_transfer_status keyboard;
    unsigned keyboards, opens, closes;
    char initial[MR_ENDPOINT_TEXT_SIZE];
    /* Bytes the server sends next, then the connection's end. */
    uint8_t incoming[64];
    unsigned incoming_size;
    bool closed;
} Driver;

static mr_transfer_status keyboard(void* context, const char* initial, mr_endpoint* endpoint) {
    Driver* driver = context;
    ++driver->keyboards;
    for (unsigned i = 0; i < sizeof(driver->initial); ++i) driver->initial[i] = initial[i];
    if (driver->keyboard == MR_TRANSFER_OK) *endpoint = (mr_endpoint){{10, 0, 0, 2}, 9000};
    return driver->keyboard;
}
static bool open_socket(void* context, const mr_endpoint* endpoint) {
    ++((Driver*)context)->opens;
    return endpoint->port == 9000;
}
static void close_socket(void* context) { ++((Driver*)context)->closes; }
static int read_socket(void* context, void* data, unsigned size) {
    Driver* driver = context;
    if (driver->closed) return MR_IO_FAILED;
    if (!driver->incoming_size) return MR_IO_AGAIN;
    const unsigned count = driver->incoming_size < size ? driver->incoming_size : size;
    for (unsigned i = 0; i < count; ++i) ((uint8_t*)data)[i] = driver->incoming[i];
    driver->incoming_size = 0;
    return (int)count;
}

/* The server accepts the player as peer 5. */
static void welcome(Driver* driver, const mr_transport* transport) {
    const uint32_t words[] = {MR_RELAY_MAGIC, 3, transport->game, transport->protocol, transport->room, 5, 0, 0};
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j) driver->incoming[i * 4 + j] = (uint8_t)(words[i] >> (24 - 8 * j));
    driver->incoming_size = MR_RELAY_HEADER_SIZE;
}
static int write_socket(void* context, const void* data, unsigned size) {
    (void)context, (void)data;
    return (int)size;
}
static uint32_t clock_ms(void* context) { (void)context; return 0; }

int main(void) {
    static uint32_t memory[LaneBytes / 4], network[LaneBytes / 4];
    static uint8_t rx[Capacity + MR_RELAY_HEADER_SIZE], tx[Capacity + MR_RELAY_HEADER_SIZE];
    static mr_transport transport;
    static mr_link link;
    static Driver context;
    static mr_config_slot session;
    const mr_transport_driver driver = {&context, keyboard, open_socket, close_socket, read_socket,
                                        write_socket, clock_ms, false, 0};
    mr_memory_bus* pose = (mr_memory_bus*)memory;
    CHECK(mr_transport_init(&transport, &driver, rx, tx, Capacity));
    CHECK(mr_bus_init_channel(pose, LaneBytes, "link-test", 1, Capacity, 0, 0));
    CHECK(mr_transport_bind(&transport, pose, network, LaneBytes));
    // A zeroed link, before the game sets it up, is closed and inert.
    mr_link_frame(&link);
    mr_link_toggle(&link);
    CHECK(!mr_link_open(&link) && !mr_link_connected(&link) && !mr_link_keyboard_due(&link));
    mr_link_init(&link, &transport, &session, pose);
    CHECK(!link.frames && !mr_link_connected(&link));
    const unsigned lane = mr_bus_lane(pose);

    // The button asks for the keyboard; an address connects on the next poll.
    CHECK(!mr_link_open(&link) && !mr_link_keyboard_due(&link));
    mr_link_toggle(&link);
    CHECK(mr_link_keyboard_due(&link));
    context.keyboard = MR_TRANSFER_CANCELLED;
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_CANCELLED && !mr_link_keyboard_due(&link));
    CHECK(mr_link_poll(&link) && !link.connect_attempts && !context.opens);
    mr_link_toggle(&link);
    context.keyboard = MR_TRANSFER_OK;
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK && context.keyboards == 2);
    CHECK(!strcmp(context.initial, "127.0.0.1:8000"));
    CHECK(mr_link_poll(&link) && link.connect_attempts == 1 && link.connect_status == MR_TRANSFER_PENDING);
    CHECK(mr_link_open(&link) && transport.room == 1 && transport.endpoint.port == 9000);

    // A press while the attempt is under way drops it and asks for an address
    // at once; the keyboard starts from the last one.
    mr_link_toggle(&link);
    CHECK(mr_link_keyboard_due(&link));
    CHECK(mr_link_poll(&link) && !mr_link_open(&link) && context.closes == 1);
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK && !strcmp(context.initial, "10.0.0.2:9000"));
    CHECK(mr_link_poll(&link) && mr_link_open(&link) && link.connect_attempts == 2);
    // The keyboard may finish before the poll thread sees the press: the new
    // address still replaces the attempt.
    mr_link_toggle(&link);
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK);
    CHECK(mr_link_poll(&link) && mr_link_open(&link) && context.closes == 2 && link.connect_attempts == 3);

    // Once connected, a press disconnects without the keyboard.
    welcome(&context, &transport);
    CHECK(mr_link_poll(&link) && mr_link_connected(&link));
    mr_link_toggle(&link);
    CHECK(!mr_link_keyboard_due(&link));
    CHECK(mr_link_poll(&link) && !mr_link_open(&link) && !mr_link_connected(&link));

    // A server that goes away ends the session; the next press asks for an address.
    mr_link_toggle(&link);
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK && mr_link_poll(&link));
    welcome(&context, &transport);
    CHECK(mr_link_poll(&link) && mr_link_connected(&link));
    context.closed = true;
    CHECK(mr_link_poll(&link) && !mr_link_connected(&link) && !mr_link_open(&link));
    CHECK(transport.status == MR_TRANSFER_DISCONNECTED);
    context.closed = false;
    mr_link_toggle(&link);
    CHECK(mr_link_keyboard_due(&link));
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK);
    CHECK(mr_link_poll(&link) && mr_link_open(&link));

    // A Hub session closes the network session and takes the button.
    session.applied.integer = 7;
    CHECK(mr_link_hub_session(&link));
    CHECK(mr_link_poll(&link) && !mr_link_open(&link));
    mr_link_toggle(&link);
    CHECK(!mr_link_keyboard_due(&link));
    link.keyboard_requested = 1;
    const unsigned keyboards = context.keyboards;
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_CANCELLED && context.keyboards == keyboards);
    session.applied.integer = 0;

    // Without game frames, the pose lane is sent again every few polls.
    transport.lanes[lane].sent_sequence = 5;
    for (unsigned i = 0; i < MR_LINK_SUSPENDED_POLLS - 1; ++i) {
        mr_link_frame(&link);
        CHECK(mr_link_poll(&link));
    }
    CHECK(transport.lanes[lane].sent_sequence == 5);
    for (unsigned i = 0; i < MR_LINK_SUSPENDED_POLLS - 1; ++i) CHECK(mr_link_poll(&link));
    CHECK(transport.lanes[lane].sent_sequence == 5);
    CHECK(mr_link_poll(&link) && transport.lanes[lane].sent_sequence == 0);
    // An external progress counter replaces the frame count.
    volatile uint32_t activity = 1;
    link.activity = &activity;
    transport.lanes[lane].sent_sequence = 5;
    for (unsigned i = 0; i < 2 * MR_LINK_SUSPENDED_POLLS; ++i) {
        activity += 1;
        CHECK(mr_link_poll(&link));
    }
    CHECK(transport.lanes[lane].sent_sequence == 5);

    // The address box asks for the keyboard to change the address only: no
    // connection follows. A Hub session ignores it.
    CHECK(!mr_link_open(&link));
    const unsigned attempts = link.connect_attempts;
    link.endpoint = (mr_endpoint){{127, 0, 0, 1}, 8000};
    mr_link_edit_address(&link);
    CHECK(mr_link_keyboard_due(&link));
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK && !mr_link_keyboard_due(&link));
    CHECK(!strcmp(context.initial, "127.0.0.1:8000") && link.endpoint.port == 9000);
    CHECK(mr_link_poll(&link) && !mr_link_open(&link) && link.connect_attempts == attempts);
    session.applied.integer = 7;
    mr_link_edit_address(&link);
    CHECK(!mr_link_keyboard_due(&link));
    session.applied.integer = 0;

    // Closing the game ends an open session from the poll thread.
    mr_link_toggle(&link);
    CHECK(mr_link_keyboard(&link) == MR_TRANSFER_OK && mr_link_poll(&link) && mr_link_open(&link));
    // An open link keeps its address.
    mr_link_edit_address(&link);
    CHECK(!mr_link_keyboard_due(&link));
    mr_link_request_exit(&link);
    CHECK(!mr_link_exited(&link));
    CHECK(!mr_link_poll(&link) && mr_link_exited(&link) && !mr_link_open(&link));
    puts("LINK_OK");
    return 0;
}
