#pragma once
#include "guest_memory.hpp"
#include "relay_wire.hpp"
#include "social.hpp"
#include <array>
#include <chrono>
#include <functional>

namespace modrelay::host {
/* Generic transport envelope. The backend verifies the session identity
 * before invoking the callback. */
struct Delivery {
    relay::Type type;
    uint32_t peer, kind;
    std::span<const uint8_t> bytes;
};

/* Transport state of one remote player, for the Hub's diagnostics. */
struct LinkPeer {
    uint32_t peer{};
    int ping_ms = -1;
    uint32_t send_rate{}, pending_bytes{}, waiting_frames{};
};

class Link {
public:
    virtual ~Link() = default;
    virtual bool tick(const std::function<void(const Delivery&)>&) = 0;
    virtual bool ready() const = 0;
    virtual uint64_t room_id() const { return 0; }
    virtual std::string nickname() const { return {}; }
    virtual bool invite() { return false; }
    virtual bool send(uint32_t kind, std::span<const uint8_t>) = 0;
    virtual std::vector<LinkPeer> peer_stats() const { return {}; }
};
/* Latest statistics of the Hub's link, refreshed ten times per second. */
std::vector<LinkPeer> hub_link_peers();

class Session {
public:
    Session(GuestMemory& memory, Locations location, Social* social = nullptr,
            std::atomic<uint64_t>* sent = nullptr, std::atomic<uint64_t>* received = nullptr)
        : memory_(memory), location_(std::move(location)), social_(social), sent_(sent), received_(received) {}
    bool tick(Link&);
    void clear();
    unsigned peers() const;
private:
    void deliver(const Delivery&);
    void chat(Link&);
    GuestMemory& memory_;
    Locations location_;
    std::array<uint32_t, MR_BUS_PEERS> peers_{};
    std::array<uint32_t, MR_BUS_LANES> outgoing_sequence_{};
    unsigned next_lane_ = 0;
    Frame frame_;
    bool healthy_ = true;
    Social* social_{};
    std::string announced_;
    // The game's chat: lines given to it, and when it was last looked at.
    uint64_t chat_given_ = 0;
    std::chrono::steady_clock::time_point chat_at_{};
    std::atomic<uint64_t>* sent_{}, *received_{};
};
}

