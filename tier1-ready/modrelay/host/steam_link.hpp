#pragma once
#include "session.hpp"
#include <filesystem>
#include <memory>

namespace modrelay::host {
struct SteamRoom { uint64_t id{}; uint32_t players{}, limit{}; std::string name; };
enum class BrowseStatus { idle, searching, ready, failed };
struct SteamBrowser { BrowseStatus status{}; std::vector<SteamRoom> rooms; };
bool refresh_steam_rooms(uint32_t app, uint32_t game);
SteamBrowser steam_rooms(uint32_t game);
void request_steam_invite();
int steam_invite_result();
std::unique_ptr<Link> connect_steam(const std::filesystem::path& directory, uint32_t app,
    uint32_t game, uint32_t protocol, uint64_t lobby, bool private_room);
std::optional<std::vector<SteamRoom>> list_steam(const std::filesystem::path& directory,
    uint32_t app, uint32_t game, uint32_t protocol, const std::atomic<bool>& cancel);
}
