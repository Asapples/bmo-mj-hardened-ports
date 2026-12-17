// RemoteHub: the Hub without its window, driven from the game's Hub through
// modrelay/remote.h. It exports the Hub's own entry, OpenHubWindow, so that
// whoever loads a Hub (the Launcher, a recompiled game) starts either one:
// here it starts the remote Hub instead of a window.
#include "hub_api.h"
#include "hub_settings.hpp"
#include "remote_control.hpp"
#include "social.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include "process_linux.hpp"
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

namespace modrelay::host {
namespace {
using namespace std::chrono_literals;

class HubActions final : public RemoteActions {
public:
    uint32_t game{}, app{};
    mr_hub_status status() const override { return mr_hub_state(); }
    bool start_tcp(const char* ipv4, uint16_t port, uint32_t room) override {
        return mr_hub_start_tcp(ipv4, port, room, game);
    }
    bool start_steam(uint64_t lobby, bool private_room) override {
        return mr_hub_start_steam(app, lobby, private_room, game);
    }
    void stop() override { mr_hub_stop(); }
    bool refresh_rooms() override { return refresh_steam_rooms(app, game); }
    SteamBrowser rooms() const override { return steam_rooms(game); }
    void invite() override { request_steam_invite(); }
    int invite_result() const override { return steam_invite_result(); }
    uint64_t lobby() const override { return mr_hub_steam_lobby(); }
    unsigned players() const override { return 1u + static_cast<unsigned>(hub_social().view().members.size()); }
    bool steam() const override {
#if defined(MODRELAY_STEAM)
        return true;
#else
        return false;
#endif
    }
};

template<typename T>
T get(const nlohmann::json& json, const char* key, T fallback) {
    try { return json.value(key, fallback); }
    catch (const nlohmann::json::exception&) { return fallback; }
}

RemoteSettings load(const std::filesystem::path& path) {
    const auto settings = read_hub_settings(path);
    const auto host = get(settings, "host", nlohmann::json::object());
    RemoteSettings result;
    std::string address = get(host, "address", result.address);
    int port = std::clamp(get(host, "port", result.port), 1, 65535);
    if (parse_server(address, address, port)) result.address = address;
    result.port = port;
    result.room = std::max(get(host, "room", result.room), 1);
    result.mode = get(host, "mode", -1) == MR_REMOTE_STEAM ? MR_REMOTE_STEAM : MR_REMOTE_SERVER;
    result.private_room = get(host, "privateRoom", false);
    return result;
}

// The window's other settings stay as they are.
void save(const std::filesystem::path& path, const RemoteSettings& value) {
    auto settings = read_hub_settings(path);
    auto& host = settings["host"];
    if (!host.is_object()) host = nlohmann::json::object();
    host["address"] = value.address;
    host["port"] = value.port;
    host["room"] = value.room;
    host["mode"] = value.mode;
    host["privateRoom"] = value.private_room;
    write_hub_settings(path, settings);
}

uint32_t steam_app(const Locations& location) {
    if (!location.profile) return 480;
    const auto profile = nlohmann::json::parse(*location.profile, nullptr, false);
    const auto app = profile.is_object() ? get(profile, "steamAppId", 480) : 480;
    return app > 0 ? static_cast<uint32_t>(app) : 480;
}

bool running() {
#ifdef _WIN32
    return true;   // the process is the game's: it ends with it
#else
    return guest_alive();
#endif
}

void run(const std::filesystem::path& directory) {
    const auto path = hub_settings_path(directory);
    HubActions actions;
    RemoteControl control(actions, load(path));
    GuestMemory memory;
    const std::atomic<bool> cancel{false};
    // The game's own name (MR_SYSTEM_NICKNAME_KEY), chosen in its Hub.
    hub_social().set_name({});
    while (running()) {
        const auto game = mr_hub_game();
        if (!game) {
            const auto status = mr_hub_state();
            if (status == MR_HUB_STOPPED || status == MR_HUB_FAILED) probe_game(0, cancel);
            std::this_thread::sleep_for(250ms);
            continue;
        }
        const auto location = hub_location();
        if (!location || !location->remote) {
            // A mod without the remote Hub's block: nothing to drive the Hub with.
            std::this_thread::sleep_for(250ms);
            continue;
        }
        if (game != actions.game) {
            actions.game = game;
            actions.app = steam_app(*location);
            if (control.settings().mode == MR_REMOTE_STEAM && actions.steam() && mr_hub_state() == MR_HUB_STOPPED)
                actions.refresh_rooms();
        }
        mr_remote_command command{};
        uint32_t number{};
        bool changed = false;
        while (memory.remote_take(*location, command, number)) changed |= control.handle(command, number);
        if (changed) save(path, control.settings());
        memory.remote_publish(*location, control.state());
        std::this_thread::sleep_for(50ms);
    }
    mr_hub_stop();
}

std::filesystem::path module_directory() {
#ifdef _WIN32
    HMODULE module = nullptr;
    wchar_t path[32768]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&run), &module)) return {};
    const auto size = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return size && size < std::size(path) ? std::filesystem::path(path).parent_path() : std::filesystem::path{};
#else
    Dl_info info{};
    return dladdr(reinterpret_cast<void*>(&run), &info) && info.dli_fname ?
        std::filesystem::path(info.dli_fname).parent_path() : std::filesystem::path{};
#endif
}
}
}

#ifdef _WIN32
// Returns at once: the remote Hub runs on a thread of its own, until the game ends.
extern "C" __declspec(dllexport) DWORD WINAPI OpenHubWindow(void*) {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return 0;
    // The Hub's window (Hub) already runs in this process.
    if (!modrelay::host::claim_hub_process()) {
        started = false;
        return ERROR_ALREADY_EXISTS;
    }
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&OpenHubWindow), &module)) {
        started = false;
        return GetLastError();
    }
    try {
        std::thread([directory = modrelay::host::module_directory()] {
            try { modrelay::host::run(directory); } catch (...) {}
        }).detach();
    } catch (...) {
        started = false;
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}
#else
// In the Launcher's process, attached to the emulator (mr_hub_attach_process):
// runs until the emulator ends. In the game's own process (a recompiled game),
// as on Windows: returns at once, the remote Hub running on a thread of its own
// until the game ends.
extern "C" __attribute__((visibility("default"))) int OpenHubWindow(void*) {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return 0;
    if (!modrelay::host::guest_selected()) {
        try {
            std::thread([directory = modrelay::host::module_directory()] {
                try { modrelay::host::run(directory); } catch (...) {}
            }).detach();
        } catch (...) {
            started = false;
            return 1;
        }
        return 0;
    }
    try { modrelay::host::run(modrelay::host::module_directory()); }
    catch (...) { started = false; return 1; }
    started = false;
    return 0;
}
#endif
