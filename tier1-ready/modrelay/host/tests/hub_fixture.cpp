#include "hub_api.h"
#include <modrelay/memory_bus.hpp>
#include <modrelay/nickname.h>
#include <modrelay/profile.h>
#include <cstring>
#include <array>
#include <chrono>
#include <cstdlib>
#include <thread>
#include "platform_memory.hpp"

int main(int argc, char** argv) {
    if (argc != 3) return 1;
    const auto port = static_cast<uint16_t>(std::atoi(argv[1]));
    const auto role = static_cast<uint8_t>(std::atoi(argv[2]));
    constexpr char mod_id[] = "relay-integration-fixture";
    constexpr char json[] = R"({"schema":1,"id":"relay-integration-fixture"})";
    struct Fixture {
        modrelay::SharedBus<128> bus, auxiliary;
        mr_config_bus config;
        mr_profile_header profile;
        char payload[sizeof(json)];
    };
    auto* allocation = VirtualAlloc(nullptr, sizeof(Fixture), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!allocation) return 2;
    auto& game = *new (allocation) Fixture{};
    game.profile = {{MR_PROFILE_MAGIC_0, MR_PROFILE_MAGIC_1}, MR_PROFILE_ABI,
                    mr_config_hash(mod_id), sizeof(json)};
    std::memcpy(game.payload, json, sizeof(json));
    mr_config_init(&game.config, mod_id);
    auto* option = mr_config_define(&game.config, "example.toggle", MR_CONFIG_BOOL, mr_config_bool(false));
    auto* nickname = mr_config_define(&game.config, MR_NICKNAME_KEY, MR_CONFIG_STRING, {});
    auto* system_name = mr_profile_define(&game.config);
    constexpr char fixture_name[] = "Link \xc3\xa9";
    mr_config_publish(system_name, mr_profile_utf8(fixture_name, sizeof(fixture_name)));
    if (!option || !nickname || !system_name || !game.bus.initialize(mod_id, 1, 0, 1 << 5) ||
        !game.auxiliary.initialize(mod_id, 1, 5)) return 3;
    mr_config_seal(&game.config);
    if (!mr_hub_start_tcp("127.0.0.1", port, 5, mr_config_hash(mod_id))) return 4;
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 6s;
    const std::array<uint8_t, 5> outgoing{0, role, 0xff, 0x44, 0};
    game.bus.send(42, outgoing.data(), outgoing.size());
    game.auxiliary.send(77, outgoing.data(), outgoing.size());
    const auto expected = static_cast<uint8_t>(3 - role);
    bool received = false, received_aux = false, configured = false, named = false;
    uint32_t sequence = 0, aux_sequence = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        if (mr_hub_state() == MR_HUB_FAILED) break;
        if (mr_hub_state() == MR_HUB_CONNECTED) {
            std::array<uint8_t, 128> incoming{};
            mr_message frame{};
            if (game.bus.receive(0, sequence, frame, incoming.data(), incoming.size()) ==
                modrelay::TransferStatus::ok) {
                sequence = frame.sequence;
                received |= frame.size == outgoing.size() && frame.kind == 42 && frame.peer &&
                    incoming[0] == 0 && incoming[1] == expected && incoming[2] == 0xff &&
                    incoming[3] == 0x44 && incoming[4] == 0;
            }
            if (game.auxiliary.receive(0, aux_sequence, frame, incoming.data(), incoming.size()) ==
                modrelay::TransferStatus::ok) {
                aux_sequence = frame.sequence;
                received_aux |= frame.size == outgoing.size() && frame.kind == 77 && frame.peer &&
                    incoming[1] == expected && incoming[2] == 0xff;
            }
            if (!configured) {
                char profile[sizeof(json)]{};
                if (mr_hub_profile(profile, sizeof(profile)) != sizeof(json) ||
                    std::strcmp(profile, json) != 0) break;
                const auto key = mr_config_hash("example.toggle");
                const auto desired = mr_config_bool(true);
                mr_hub_request(key, MR_CONFIG_BOOL, &desired);
                mr_config_value value{};
                if (mr_config_take(option, &value)) mr_config_publish(option, value);
                configured = mr_hub_applied(key, MR_CONFIG_BOOL, &value) && value.boolean == 1;
            }
            mr_config_value name{};
            if (mr_config_take(nickname, &name)) named = std::strcmp(name.text, fixture_name) == 0;
            if (received && received_aux && configured && named) {
                std::this_thread::sleep_for(350ms);
                break;
            }
        }
        std::this_thread::sleep_for(15ms);
    }
    mr_hub_stop();
    VirtualFree(allocation, 0, MEM_RELEASE);
    return received && received_aux && configured && named ? 0 : 5;
}
