#pragma once
// Hub.settings.json, shared by the Hub's window and the remote Hub: in
// %LOCALAPPDATA%\ModRelay (Windows) or the XDG configuration folder (Linux),
// else next to the Hub.
#include "json.hpp"
#include <filesystem>

namespace modrelay::host {
std::filesystem::path hub_settings_path(const std::filesystem::path& hub_directory);
// An object; empty when the file is missing or unreadable.
nlohmann::json read_hub_settings(const std::filesystem::path& path);
// Replaces the file whole, or leaves it as it was.
bool write_hub_settings(const std::filesystem::path& path, const nlohmann::json& settings);
}
