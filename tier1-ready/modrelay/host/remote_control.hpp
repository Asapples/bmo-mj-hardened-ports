#pragma once
// The remote Hub's side of modrelay/remote.h: it carries out the commands the
// game's Hub queues and makes the state the game's Hub shows. What it does
// goes through RemoteActions: the Hub's own API in RemoteHub, a fake in tests.
#include "hub_api.h"
#include "steam_link.hpp"
#include <modrelay/remote.h>
#include <string>
#include <string_view>

namespace modrelay::host {
class RemoteActions {
public:
    virtual ~RemoteActions() = default;
    virtual mr_hub_status status() const = 0;
    virtual bool start_tcp(const char* ipv4, uint16_t port, uint32_t room) = 0;
    virtual bool start_steam(uint64_t lobby, bool private_room) = 0;
    virtual void stop() = 0;
    // False while a session runs, or without Steam.
    virtual bool refresh_rooms() = 0;
    virtual SteamBrowser rooms() const = 0;
    virtual void invite() = 0;
    // Below zero: the last invitation found no overlay.
    virtual int invite_result() const = 0;
    virtual uint64_t lobby() const = 0;
    // Players in the session, this one included.
    virtual unsigned players() const = 0;
    virtual bool steam() const = 0;
};

// What the Hub keeps for the next connections (Hub.settings.json, "host").
struct RemoteSettings {
    std::string address = "127.0.0.1";
    int port = 8000, room = 1, mode = MR_REMOTE_SERVER;
    bool private_room = false;
};

class RemoteControl {
public:
    explicit RemoteControl(RemoteActions& actions, RemoteSettings settings = {})
        : actions_(actions), settings_(std::move(settings)) {}
    // A command the game queued, with its number; true when the settings changed.
    bool handle(const mr_remote_command& command, uint32_t number);
    mr_remote_state state() const;
    const RemoteSettings& settings() const { return settings_; }

private:
    bool busy() const;
    RemoteActions& actions_;
    RemoteSettings settings_;
    uint32_t handled_{}, result_{MR_REMOTE_DONE};
};

// "a.b.c.d" or "a.b.c.d:port", spaces around it allowed; port keeps its value
// without one.
bool parse_server(std::string_view text, std::string& address, int& port);
}
