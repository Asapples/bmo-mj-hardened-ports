#include "hub_api.h"
#include <algorithm>
#include "tcp_link.hpp"
#include "steam_link.hpp"
#include "json.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include "process_linux.hpp"
#endif
#include <chrono>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>
#include <string>

namespace {
using namespace modrelay::host;
using LinkFactory = std::function<std::unique_ptr<Link>(const Locations&)>;
struct Hub {
    std::mutex lifecycle, memory_mutex;
    std::atomic<bool> cancel{false};
    std::atomic<mr_hub_status> status{MR_HUB_STOPPED};
    std::atomic<uint64_t> steam_lobby{0};
    std::atomic<bool> invite_requested{false};
    std::atomic<int> invite_result{0};
    GuestMemory memory;
    Social social;
    std::optional<Locations> location;
    std::thread worker, browser_worker;
    std::mutex browser_mutex;
    std::atomic<bool> cancel_browser{false};
    SteamBrowser browser;
    uint32_t browser_game{};
    std::atomic<uint64_t> sent{}, received{};
    std::mutex stats_mutex;
    std::vector<LinkPeer> link_peers;

    void stop_browser() {
        cancel_browser = true;
        if (browser_worker.joinable()) browser_worker.join();
    }

    void run(LinkFactory factory, uint32_t mod_id) {
        using namespace std::chrono_literals;
        try {
            while (!cancel) {
                status = MR_HUB_DISCOVERING;
                std::optional<Locations> game;
                {
                    std::lock_guard lock(memory_mutex);
                    if (location && location->messages && (!mod_id || location->layout.mod_id == mod_id) &&
                        memory.attached(*location)) game = location;
                }
                if (!game) game = memory.find(mod_id, cancel);
                if (cancel) break;
                if (!game) {
                    for (unsigned i = 0; i < 5 && !cancel; ++i) std::this_thread::sleep_for(100ms);
                    continue;
                }
                {
                    std::lock_guard lock(memory_mutex);
                    if (location && location->configuration == game->configuration &&
                        memory.attached(*location)) game->config_slots = location->config_slots;
                    location = game;
                }
                status = MR_HUB_CONNECTING;
                auto link = factory(*game);
                if (!link) break;
                const auto refresh_system_name = [&] {
                    mr_config_value value{};
                    std::lock_guard lock(memory_mutex);
                    memory.applied(*game, mr_config_hash(MR_SYSTEM_NICKNAME_KEY), MR_CONFIG_STRING, value);
                    social.set_system_name(value.text);
                };
                refresh_system_name();
                social.set_steam_name(link->nickname());
                sent = received = 0;
                Session session(memory, *game, &social, &sent, &received);
                const auto token = static_cast<int32_t>((std::random_device{}() & 0x7ffffffeu) + 1u);
                auto publish_token = [&](int32_t value) {
                    std::lock_guard lock(memory_mutex);
                    return memory.request(*game, mr_config_hash(MR_SESSION_KEY), MR_CONFIG_INT,
                                          mr_config_int(value));
                };
                bool token_applied = false;
                std::string nickname_sent;
                auto next_profile = std::chrono::steady_clock::now();
                while (!cancel && session.tick(*link)) {
                    status = link->ready() ? MR_HUB_CONNECTED : MR_HUB_CONNECTING;
                    steam_lobby = link->room_id();
                    if (invite_requested.exchange(false)) invite_result = link->invite() ? 1 : -1;
                    if (link->ready() && std::chrono::steady_clock::now() >= next_profile) {
                        next_profile = std::chrono::steady_clock::now() + 100ms;
                        {
                            auto stats = link->peer_stats();
                            std::lock_guard lock(stats_mutex);
                            link_peers = std::move(stats);
                        }
                        social.set_steam_name(link->nickname());
                        refresh_system_name();
                        if (!token_applied) token_applied = publish_token(token);
                        const auto name = social.name();
                        if (name != nickname_sent && name.size() < MR_CONFIG_TEXT_SIZE) {
                            mr_config_value value{};
                            std::memcpy(value.text, name.data(), name.size());
                            std::lock_guard lock(memory_mutex);
                            if (memory.request(*game, mr_config_hash(MR_NICKNAME_KEY),
                                               MR_CONFIG_STRING, value)) nickname_sent = name;
                        }
                    }
                    std::this_thread::sleep_for(2ms);
                }
                session.clear();
                {
                    std::lock_guard lock(stats_mutex);
                    link_peers.clear();
                }
                if (token_applied && memory.attached(*game))
                    for (unsigned i = 0; i < 20 && !publish_token(0); ++i)
                        std::this_thread::sleep_for(5ms);
                {
                    std::lock_guard lock(memory_mutex);
                    if (!location || !memory.attached(*location)) location.reset();
                }
                if (memory.attached(*game)) break; // Server disconnected or rejected the room.
            }
        } catch (...) {
            // Keep a failure on the Hub worker from crossing the DLL boundary.
        }
        std::lock_guard lock(memory_mutex);
        if (!location || !memory.attached(*location)) location.reset();
        social.set_steam_name({});
        steam_lobby = 0;
        status = cancel ? MR_HUB_STOPPED : MR_HUB_FAILED;
    }
};

// The worker pins the module until process exit. Lifecycle is explicit, so
// the loader lock never waits on this worker.
Hub& hub() { static auto* instance = new Hub; return *instance; }

std::filesystem::path hub_directory() {
#ifdef _WIN32
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&mr_hub_start_steam),
        &module)) return {};
    wchar_t path[32768]{};
    const DWORD size = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return size && size < std::size(path) ? std::filesystem::path(path).parent_path() : std::filesystem::path{};
}
#else
    Dl_info info{};
    return dladdr(reinterpret_cast<void*>(&mr_hub_start_tcp),&info) && info.dli_fname ?
        std::filesystem::path(info.dli_fname).parent_path() : std::filesystem::path{};
}
#endif
#ifdef _WIN32

void pin_module() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&mr_hub_start_tcp), &module);
}
#else
void pin_module() {}
#endif

bool start(LinkFactory factory, uint32_t mod_id) {
    auto& state = hub();
    std::lock_guard lock(state.lifecycle);
    if (state.status != MR_HUB_STOPPED && state.status != MR_HUB_FAILED) return false;
    state.stop_browser();
    if (state.worker.joinable()) state.worker.join();
    state.cancel = false;
    state.invite_requested = false;
    state.invite_result = 0;
    state.status = MR_HUB_DISCOVERING;
    pin_module();
    try {
        state.worker = std::thread(&Hub::run, &state, std::move(factory), mod_id);
        return true;
    } catch (...) {
        state.status = MR_HUB_FAILED;
        return false;
    }
}
}

bool mr_hub_start_tcp(const char* ipv4, uint16_t port, uint32_t room, uint32_t mod_id) {
    if (!ipv4 || !port || !room || static_cast<size_t>(std::find(ipv4,ipv4+16,char(0))-ipv4) >= 16) return false;
    return start([address = std::string(ipv4), port, room](const Locations& game) {
        std::string title;
        if (game.profile) {
            const auto profile = nlohmann::json::parse(*game.profile, nullptr, false);
            if (profile.is_object() && profile.contains("loopback") && profile["loopback"] == true &&
                profile.contains("title") && profile["title"].is_string())
                title = display_nickname(profile["title"].get_ref<const std::string&>());
        }
        return connect_tcp(address.c_str(), port, game.layout.mod_id, game.layout.protocol, room,
                           std::move(title));
    }, mod_id);
}

bool mr_hub_start_steam(uint32_t app, uint64_t lobby, bool private_room, uint32_t mod_id) {
#if defined(MODRELAY_STEAM)
    if (!app) return false;
    const auto directory = hub_directory();
    if (directory.empty()) return false;
    return start([directory, app, lobby, private_room](const Locations& game) {
        return connect_steam(directory, app, game.layout.mod_id, game.layout.protocol, lobby, private_room);
    }, mod_id);
#else
    (void)app; (void)lobby; (void)private_room; (void)mod_id;
    return false;
#endif
}

uint64_t mr_hub_steam_lobby() { return hub().steam_lobby; }

void mr_hub_stop() {
    auto& state = hub();
    std::lock_guard lock(state.lifecycle);
    state.cancel = true;
    if (state.worker.joinable()) state.worker.join();
    state.status = MR_HUB_STOPPED;
}

mr_hub_status mr_hub_state() { return hub().status; }

uint32_t mr_hub_probe(uint32_t mod_id) {
    const std::atomic<bool> no_cancel{false};
    return modrelay::host::probe_game(mod_id, no_cancel);
}

uint32_t modrelay::host::probe_game(uint32_t mod_id, const std::atomic<bool>& cancel) {
    auto& state = hub();
    const auto result = state.memory.find(mod_id, cancel, true);
    if (!result || cancel) return 0;
    std::lock_guard lock(state.memory_mutex);
    if (cancel) return 0;
    if (!state.location || !state.memory.attached(*state.location) ||
        (!state.location->messages && result->messages))
        state.location = result;
    return state.location->layout.mod_id;
}

std::optional<Locations> modrelay::host::hub_location() {
    auto& state = hub();
    std::lock_guard lock(state.memory_mutex);
    if (!state.location || !state.memory.attached(*state.location)) return std::nullopt;
    return state.location;
}

bool modrelay::host::claim_hub_process() {
#ifdef _WIN32
    // Kept until the process ends; a second library finds it taken.
    static HANDLE claimed;
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    if (claimed) return true;
    const auto name = L"Local\\ModRelayHub." + std::to_wstring(GetCurrentProcessId());
    const HANDLE handle = CreateMutexW(nullptr, FALSE, name.c_str());
    if (!handle) return false;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(handle);
        return false;
    }
    claimed = handle;
#endif
    return true;
}

uint32_t mr_hub_game() {
    auto& state = hub();
    std::lock_guard lock(state.memory_mutex);
    return state.location && state.memory.attached(*state.location) ? state.location->layout.mod_id : 0;
}

size_t mr_hub_profile(char* buffer, size_t capacity) {
    auto& state = hub();
    std::lock_guard lock(state.memory_mutex);
    if (!state.location || !state.location->profile || !state.memory.attached(*state.location)) return 0;
    const auto& profile = *state.location->profile;
    const auto size = profile.size() + 1;
    if (buffer && capacity >= size) std::memcpy(buffer, profile.c_str(), size);
    return size;
}

bool mr_hub_get_diagnostics(mr_hub_diagnostics* value) {
    if (!value) return false;
    auto& state = hub();
    std::lock_guard lock(state.memory_mutex);
    if (!state.location || !state.memory.attached(*state.location)) return false;
    *value = {state.location->layout.protocol, state.memory.sequence(*state.location),
        state.sent.load(std::memory_order_relaxed), state.received.load(std::memory_order_relaxed)};
    return true;
}

namespace modrelay::host {
Social& hub_social() { return hub().social; }
std::vector<LinkPeer> hub_link_peers() {
    auto& state = hub();
    std::lock_guard lock(state.stats_mutex);
    return state.link_peers;
}
void request_steam_invite() { hub().invite_requested = true; }
int steam_invite_result() { return hub().invite_result; }

SteamBrowser steam_rooms(uint32_t game) {
    auto& state = hub();
    std::lock_guard lock(state.browser_mutex);
    return state.browser_game == game ? state.browser : SteamBrowser{};
}

bool refresh_steam_rooms(uint32_t app, uint32_t game) {
#if defined(MODRELAY_STEAM)
    auto& state = hub();
    std::lock_guard lifecycle(state.lifecycle);
    if (!app || !game || (state.status != MR_HUB_STOPPED && state.status != MR_HUB_FAILED))
        return false;
    if (steam_rooms(game).status == BrowseStatus::searching) return true;
    state.stop_browser();
    uint32_t protocol = 0;
    {
        std::lock_guard lock(state.memory_mutex);
        if (state.location && state.location->layout.mod_id == game)
            protocol = state.location->layout.protocol;
    }
    const auto directory = hub_directory();
    if (!protocol || directory.empty()) return false;
    {
        std::lock_guard lock(state.browser_mutex);
        state.browser_game = game;
        state.browser = {BrowseStatus::searching, {}};
    }
    state.cancel_browser = false;
    pin_module();
    try {
        state.browser_worker = std::thread([&state, directory, app, game, protocol] {
            std::optional<std::vector<SteamRoom>> rooms;
            try { rooms = list_steam(directory, app, game, protocol, state.cancel_browser); }
            catch (...) {}
            std::lock_guard lock(state.browser_mutex);
            state.browser = rooms ? SteamBrowser{BrowseStatus::ready, std::move(*rooms)} :
                SteamBrowser{state.cancel_browser ? BrowseStatus::idle : BrowseStatus::failed, {}};
        });
        return true;
    } catch (...) {
        std::lock_guard lock(state.browser_mutex);
        state.browser.status = BrowseStatus::failed;
    }
#else
    (void)app; (void)game;
#endif
    return false;
}
}

bool mr_hub_request(uint32_t key, mr_config_type type, const mr_config_value* value) {
    if (!value) return false;
    auto& state = hub();
    std::lock_guard lock(state.memory_mutex);
    return state.location && state.memory.attached(*state.location) &&
        state.memory.request(*state.location, key, type, *value);
}

bool mr_hub_applied(uint32_t key, mr_config_type type, mr_config_value* value) {
    if (!value) return false;
    auto& state = hub();
    std::lock_guard lock(state.memory_mutex);
    return state.location && state.memory.attached(*state.location) &&
        state.memory.applied(*state.location, key, type, *value);
}

#ifdef __linux__
extern "C" bool mr_hub_attach_process(uint32_t pid) {
    auto& state=hub();
    std::lock_guard lifecycle(state.lifecycle);
    if(state.status!=MR_HUB_STOPPED)return false;
    std::lock_guard memory(state.memory_mutex);
    if(!modrelay::host::select_guest_process(pid))return false;
    state.location.reset();
    return true;
}
#endif
