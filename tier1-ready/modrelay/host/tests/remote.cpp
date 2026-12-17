// The remote Hub (modrelay/remote.h): the game's side of the block, the Hub
// finding it and reading and writing it, and what the Hub makes of the
// game's commands (RemoteControl).
#include "guest_memory.hpp"
#include "remote_control.hpp"
#include "platform_memory.hpp"
#include <modrelay/profile.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Remote Hub test failed at line %d: %s\n", __LINE__, #condition); return 1; } } while (0)

namespace {
using namespace modrelay::host;

// The Hub's API, as RemoteHub binds it, recorded.
struct Fake final : RemoteActions {
    mr_hub_status hub = MR_HUB_STOPPED;
    std::vector<std::string> calls;
    SteamBrowser browser;
    uint64_t room{};
    int invited{};
    bool with_steam = true;
    mr_hub_status status() const override { return hub; }
    bool start_tcp(const char* ipv4, uint16_t port, uint32_t number) override {
        calls.push_back("tcp " + std::string(ipv4) + ":" + std::to_string(port) + " " + std::to_string(number));
        hub = MR_HUB_CONNECTING;
        return true;
    }
    bool start_steam(uint64_t lobby, bool private_room) override {
        calls.push_back("steam " + std::to_string(lobby) + (private_room ? " private" : ""));
        hub = MR_HUB_CONNECTING;
        return true;
    }
    void stop() override { calls.push_back("stop"); hub = MR_HUB_STOPPED; room = 0; }
    bool refresh_rooms() override {
        calls.push_back("refresh");
        return hub == MR_HUB_STOPPED || hub == MR_HUB_FAILED;
    }
    SteamBrowser rooms() const override { return browser; }
    void invite() override { calls.push_back("invite"); invited = -1; }
    int invite_result() const override { return invited; }
    uint64_t lobby() const override { return room; }
    unsigned players() const override { return 3; }
    bool steam() const override { return with_steam; }
};

mr_remote_command command(uint32_t kind, uint32_t value = 0, const char* text = "") {
    mr_remote_command result{kind, value, {0, 0}, {}};
    std::snprintf(result.text, sizeof(result.text), "%s", text);
    return result;
}

int game_side() {
    static mr_config_bus config;
    static mr_remote remote;
    mr_config_init(&config, "remote-test");
    CHECK(mr_remote_init(&remote, &config));
    CHECK(mr_config_find(&config, MR_REMOTE_KEY) && remote.magic[0] == MR_CONFIG_MAGIC_0 &&
          remote.magic[1] == MR_REMOTE_MAGIC_1 && remote.bytes == sizeof(mr_remote) &&
          remote.mod_id == mr_config_hash("remote-test"));
    // Four commands wait at most; unknown ones are not sent.
    CHECK(!mr_remote_send(&remote, MR_REMOTE_NONE, 0, nullptr) &&
          !mr_remote_send(&remote, MR_REMOTE_COMMAND_LIMIT, 0, nullptr));
    for (uint32_t i = 1; i <= MR_REMOTE_COMMANDS; ++i) CHECK(mr_remote_send(&remote, MR_REMOTE_REFRESH, 0, nullptr) == i);
    CHECK(!mr_remote_send(&remote, MR_REMOTE_REFRESH, 0, nullptr));
    remote.taken = 2;
    // The text is cut inside its field.
    const std::string long_text(40, '7');
    CHECK(mr_remote_send(&remote, MR_REMOTE_JOIN, 0, long_text.c_str()) == 5 &&
          std::strlen(remote.commands[4 % MR_REMOTE_COMMANDS].text) == MR_REMOTE_TEXT - 1);
    const uint32_t lobby[2] = {0x89abcdef, 0x01234567}, none[2] = {0, 0};
    CHECK(mr_remote_join(&remote, lobby) == 6 && !mr_remote_join(&remote, none) &&
          remote.commands[5 % MR_REMOTE_COMMANDS].lobby[1] == 0x01234567);
    // Alive while the beat moves, gone once it stops long enough.
    mr_remote_watch watch{};
    mr_remote_state state{};
    CHECK(!mr_remote_alive(&remote, &watch) && !mr_remote_read(&remote, &state));
    remote.beat = 1;
    remote.sequence = 2;
    remote.state.rooms = 99;
    std::memset(remote.state.address, 'x', sizeof(remote.state.address));
    CHECK(mr_remote_alive(&remote, &watch) && mr_remote_read(&remote, &state) && state.rooms == MR_REMOTE_ROOMS &&
          std::strlen(state.address) == MR_REMOTE_TEXT - 1);
    for (unsigned i = 1; i < MR_REMOTE_STALE_FRAMES; ++i) CHECK(mr_remote_alive(&remote, &watch));
    CHECK(!mr_remote_alive(&remote, &watch));
    remote.beat = 2;
    CHECK(mr_remote_alive(&remote, &watch));
    // Being written: no state.
    remote.sequence = 3;
    CHECK(!mr_remote_read(&remote, &state));
    return 0;
}

int discovery() {
    constexpr uint32_t capacity = 128;
    constexpr char json[] = R"({"schema":1,"id":"remote-hub-test"})";
    const auto id = "remote-hub-test";
    constexpr size_t bytes = 4096 + MR_BUS_BYTES(capacity) + sizeof(mr_config_bus) + sizeof(mr_remote);
    auto* memory = static_cast<uint8_t*>(VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    CHECK(memory);
    auto* profile = reinterpret_cast<mr_profile_header*>(memory);
    *profile = {{MR_PROFILE_MAGIC_0, MR_PROFILE_MAGIC_1}, MR_PROFILE_ABI, mr_config_hash(id), sizeof(json)};
    std::memcpy(profile + 1, json, sizeof(json));
    auto* bus = reinterpret_cast<mr_memory_bus*>(memory + 4096);
    auto* config = reinterpret_cast<mr_config_bus*>(memory + 4096 + MR_BUS_BYTES(capacity));
    auto* remote = reinterpret_cast<mr_remote*>(memory + 4096 + MR_BUS_BYTES(capacity) + sizeof(mr_config_bus));
    mr_config_init(config, id);
    CHECK(mr_config_define(config, MR_GAME_COMPATIBLE_KEY, MR_CONFIG_BOOL, mr_config_bool(true)) &&
          mr_remote_init(remote, config) && mr_bus_init_channel(bus, MR_BUS_BYTES(capacity), id, 1, capacity, 0, 0));
    mr_config_seal(config);
    // The block hidden: the Hub waits for it.
    mr_config_store(&remote->magic[0], 0);
    GuestMemory guest;
    const std::atomic<bool> cancel{false};
    CHECK(!guest.find(mr_config_hash(id), cancel));
    mr_config_store(&remote->magic[0], MR_CONFIG_MAGIC_0);
    const auto location = guest.find(mr_config_hash(id), cancel);
    CHECK(location && location->remote == reinterpret_cast<uintptr_t>(remote));

    // Commands come out in order, numbered as the game numbered them.
    mr_remote_command taken{};
    uint32_t number{};
    CHECK(!guest.remote_take(*location, taken, number));
    CHECK(mr_remote_send(remote, MR_REMOTE_SET_SERVER, 0, "10.0.0.2:9000") == 1 &&
          mr_remote_send(remote, MR_REMOTE_CONNECT, 0, nullptr) == 2);
    CHECK(guest.remote_take(*location, taken, number) && number == 1 && taken.kind == MR_REMOTE_SET_SERVER &&
          !std::strcmp(taken.text, "10.0.0.2:9000"));
    CHECK(guest.remote_take(*location, taken, number) && number == 2 && taken.kind == MR_REMOTE_CONNECT);
    CHECK(!guest.remote_take(*location, taken, number) && remote->taken == 2);
    // A queue the Hub cannot trust is left alone.
    remote->queued = 50;
    CHECK(!guest.remote_take(*location, taken, number));
    remote->queued = 2;

    // The state reaches the game, with a beat each time.
    mr_remote_state state{};
    state.status = MR_REMOTE_ONLINE;
    state.limit = 4;
    std::snprintf(state.lobby, sizeof(state.lobby), "%s", "109775241234567890");
    mr_remote_watch watch{};
    mr_remote_state read{};
    CHECK(!mr_remote_alive(remote, &watch));
    CHECK(guest.remote_publish(*location, state) && mr_remote_alive(remote, &watch) &&
          mr_remote_read(remote, &read) && read.status == MR_REMOTE_ONLINE && !std::strcmp(read.lobby, state.lobby));
    const uint32_t beat = remote->beat;
    CHECK(guest.remote_publish(*location, state) && remote->beat == beat + 1 && !(remote->sequence & 1u));
    VirtualFree(memory, 0, MEM_RELEASE);
    return 0;
}

int control() {
    std::string address = "x";
    int port = 8000;
    CHECK(parse_server(" 192.168.001.20 ", address, port) && address == "192.168.1.20" && port == 8000);
    CHECK(parse_server("10.0.0.1:9001", address, port) && address == "10.0.0.1" && port == 9001);
    for (const char* wrong : {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.4:", "1.2.3.4:0", "1.2.3.4:65536",
                              "1.2.3.4:80x", "a.b.c.d", "1..3.4", "1234.1.1.1"})
        CHECK(!parse_server(wrong, address, port));
    CHECK(address == "10.0.0.1" && port == 9001);

    Fake hub;
    RemoteControl remote(hub);
    auto state = remote.state();
    CHECK(state.status == MR_REMOTE_STOPPED && state.mode == MR_REMOTE_SERVER && state.limit == 1 + MR_BUS_PEERS &&
          state.flags == MR_REMOTE_HAS_STEAM && !std::strcmp(state.address, "127.0.0.1") && state.port == 8000 &&
          state.room == 1 && !state.handled);
    // The server and its room are kept, and saved; a wrong one is refused.
    CHECK(remote.handle(command(MR_REMOTE_SET_SERVER, 0, "10.1.2.3:7000"), 1));
    CHECK(!remote.handle(command(MR_REMOTE_SET_SERVER, 0, "10.1.2"), 2) && remote.state().result == MR_REMOTE_REFUSED &&
          remote.state().handled == 2);
    CHECK(remote.handle(command(MR_REMOTE_SET_ROOM, 42), 3) && remote.state().result == MR_REMOTE_DONE);
    CHECK(!remote.handle(command(MR_REMOTE_SET_ROOM, 0), 4) && remote.state().result == MR_REMOTE_REFUSED);
    CHECK(!remote.handle(command(MR_REMOTE_SET_ROOM, 42), 5) && remote.state().result == MR_REMOTE_DONE);
    remote.handle(command(MR_REMOTE_CONNECT), 6);
    CHECK(hub.calls.back() == "tcp 10.1.2.3:7000 42");
    // Nothing changes while the Hub connects; a second connection waits for a disconnection.
    CHECK(!remote.handle(command(MR_REMOTE_SET_SERVER, 0, "1.1.1.1"), 7) && remote.state().result == MR_REMOTE_REFUSED);
    remote.handle(command(MR_REMOTE_CONNECT), 8);
    CHECK(remote.state().result == MR_REMOTE_REFUSED && hub.calls.size() == 1);
    hub.hub = MR_HUB_CONNECTED;
    state = remote.state();
    CHECK(state.status == MR_REMOTE_ONLINE && state.players == 3 && !state.lobby[0]);
    // An invitation needs a Steam room.
    remote.handle(command(MR_REMOTE_INVITE), 9);
    CHECK(remote.state().result == MR_REMOTE_REFUSED);
    remote.handle(command(MR_REMOTE_DISCONNECT), 10);
    CHECK(hub.calls.back() == "stop" && remote.state().status == MR_REMOTE_STOPPED);

    // Steam: the rooms are looked for as the mode turns to them.
    CHECK(remote.handle(command(MR_REMOTE_SET_MODE, MR_REMOTE_STEAM), 11) && hub.calls.back() == "refresh");
    CHECK(remote.handle(command(MR_REMOTE_SET_PRIVATE, 1), 12) && (remote.state().flags & MR_REMOTE_PRIVATE));
    hub.browser = {BrowseStatus::ready, {}};
    for (uint64_t i = 0; i < MR_REMOTE_ROOMS + 3; ++i)
        hub.browser.rooms.push_back({0x0123456789abcdefull + i, 2, 4, i ? "Salon" : std::string(60, 'n')});
    state = remote.state();
    CHECK(state.rooms_status == MR_REMOTE_ROOMS_READY && state.rooms == MR_REMOTE_ROOMS &&
          state.list[0].lobby[0] == 0x89abcdef && state.list[0].lobby[1] == 0x01234567 && state.list[1].players == 2 &&
          std::strlen(state.list[0].name) == MR_REMOTE_NAME - 1 && !std::strcmp(state.list[1].name, "Salon"));
    remote.handle(command(MR_REMOTE_CONNECT), 13);
    CHECK(hub.calls.back() == "steam 0 private");
    hub.hub = MR_HUB_CONNECTED;
    hub.room = 109775241234567890ull;
    state = remote.state();
    CHECK(!std::strcmp(state.lobby, "109775241234567890"));
    remote.handle(command(MR_REMOTE_INVITE), 14);
    CHECK(hub.calls.back() == "invite" && (remote.state().flags & MR_REMOTE_INVITE_FAILED));
    remote.handle(command(MR_REMOTE_DISCONNECT), 15);
    // Joining by the room's words, or by its number typed in the game.
    mr_remote_command join = command(MR_REMOTE_JOIN);
    join.lobby[0] = 0x89abcdef;
    join.lobby[1] = 0x01234567;
    remote.handle(join, 16);
    CHECK(hub.calls.back() == "steam 81985529216486895" && remote.state().result == MR_REMOTE_DONE);
    hub.hub = MR_HUB_STOPPED;
    remote.handle(command(MR_REMOTE_JOIN, 0, "109775241234567890"), 17);
    CHECK(hub.calls.back() == "steam 109775241234567890");
    hub.hub = MR_HUB_STOPPED;
    remote.handle(command(MR_REMOTE_JOIN, 0, "12a"), 18);
    CHECK(remote.state().result == MR_REMOTE_REFUSED);
    CHECK(!remote.handle(command(MR_REMOTE_COMMAND_LIMIT), 19) && remote.state().result == MR_REMOTE_REFUSED);

    // A Hub built without Steam stays on the server.
    Fake plain;
    plain.with_steam = false;
    RemoteControl server(plain);
    CHECK(!server.handle(command(MR_REMOTE_SET_MODE, MR_REMOTE_STEAM), 1) &&
          server.state().result == MR_REMOTE_REFUSED && server.state().flags == 0);
    server.handle(command(MR_REMOTE_REFRESH), 2);
    CHECK(server.state().result == MR_REMOTE_REFUSED && plain.calls.empty());
    return 0;
}
}

int main() {
    if (const int failed = game_side() ? 1 : discovery() ? 2 : control() ? 3 : 0) return failed;
    std::puts("REMOTE_HUB_OK");
    return 0;
}
