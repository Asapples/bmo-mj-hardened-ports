#include "hub_settings.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include <unistd.h>
#endif
#include <fstream>
#include <string>

namespace modrelay::host {
std::filesystem::path hub_settings_path(const std::filesystem::path& hub_directory) {
#ifdef _WIN32
    wchar_t local[32768]{};
    const auto n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)));
    const auto config_dir = n && n < std::size(local) ? std::filesystem::path(local) / L"ModRelay" : hub_directory;
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    const char* home = std::getenv("HOME");
    const auto config_dir = xdg && *xdg ? std::filesystem::path(xdg) / "ModRelay" :
        home && *home ? std::filesystem::path(home) / ".config/ModRelay" : hub_directory;
#endif
    return config_dir / "Hub.settings.json";
}

nlohmann::json read_hub_settings(const std::filesystem::path& path) {
    std::error_code error;
    if (std::filesystem::file_size(path, error) > 2 * 1024 * 1024 || error) return nlohmann::json::object();
    std::ifstream file(path, std::ios::binary);
    auto result = nlohmann::json::parse(file, nullptr, false, true);
    return result.is_object() ? result : nlohmann::json::object();
}

bool write_hub_settings(const std::filesystem::path& path, const nlohmann::json& settings) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    auto temporary = path;
#ifdef _WIN32
    temporary += "." + std::to_string(GetCurrentProcessId()) + ".tmp";
#else
    temporary += "." + std::to_string(getpid()) + ".tmp";
#endif
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!(file << settings.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n')) return false;
    }
#ifdef _WIN32
    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
    std::filesystem::rename(temporary, path, error);
    return !error;
#endif
}
}
