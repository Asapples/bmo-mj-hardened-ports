#pragma once
#include <modrelay/chat.h>
#include <modrelay/memory_bus.h>
#include <modrelay/remote.h>
#include <atomic>
#include <array>
#include <optional>
#include <span>
#include <vector>
#include <unordered_map>
#include <memory>
#include <string>

namespace modrelay::host {
struct Locations {
    uintptr_t messages{}, configuration{};
    // The game's chat (modrelay/chat.h), when the mod has one.
    uintptr_t chat{};
    // The block the remote Hub shares with the game (modrelay/remote.h).
    uintptr_t remote{};
    mr_memory_bus layout{};
    struct Channel { uintptr_t address{}; uint32_t capacity{}; bool buffered{}; };
    std::array<Channel, MR_BUS_LANES> channels{};
    uint32_t found_mask{};
    struct ConfigSlot { uintptr_t readback{}, command{}; uint32_t pending{}; };
    std::shared_ptr<std::unordered_map<uint64_t, ConfigSlot>> config_slots;
    std::shared_ptr<const std::string> profile;
};

uint32_t probe_game(uint32_t mod_id, const std::atomic<bool>& cancel);
// The game the Hub found, while it is still there.
std::optional<Locations> hub_location();
// One Hub per process, whichever library it comes from (Hub or RemoteHub):
// false when another one runs.
bool claim_hub_process();

struct Frame {
    mr_message message{};
    std::vector<uint8_t> bytes;
};

class GuestMemory {
public:
    uint32_t sequence(const Locations&) const;
    std::optional<Locations> find(uint32_t mod_id, const std::atomic<bool>& cancel,
                                  bool include_rejected = false) const;
    bool attached(const Locations&) const;
    bool read(const Locations&, uint32_t after, Frame&, unsigned lane = 0) const;
    bool write(const Locations&, unsigned peer_slot, uint32_t peer, uint32_t kind,
               std::span<const uint8_t>, unsigned lane = 0) const;
    bool request(const Locations&, uint32_t key, mr_config_type, const mr_config_value&) const;
    bool applied(const Locations&, uint32_t key, mr_config_type, mr_config_value&) const;
    // The oldest message the game queued in its chat, taken out of it.
    bool chat_take(const Locations&, std::string& text) const;
    // A line in the game's chat; the text is cut to fit on a whole character.
    bool chat_add(const Locations&, uint32_t peer, std::string_view name, std::string_view text) const;
    // The oldest command the game queued for the remote Hub, taken out of it,
    // and its number (from 1).
    bool remote_take(const Locations&, mr_remote_command&, uint32_t& number) const;
    // The remote Hub's state, and a beat.
    bool remote_publish(const Locations&, const mr_remote_state&) const;
};
}
