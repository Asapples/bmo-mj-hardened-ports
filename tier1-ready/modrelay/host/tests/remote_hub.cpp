// RemoteHub.dll in a game's process: found through its entry, it finds the
// game's block, beats, carries out a command and keeps the server in its
// settings; the Hub's window (Hub.dll) then refuses to start beside it.
// Arguments: RemoteHub.dll, Hub.dll.
#include <windows.h>
#include <modrelay/memory_bus.h>
#include <modrelay/profile.h>
#include <modrelay/remote.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "RemoteHub test failed at line %d: %s\n", __LINE__, #condition); return 1; } } while (0)

namespace {
using Entry = DWORD (WINAPI*)(void*);

template<typename Predicate>
bool wait(Predicate done) {
    for (int i = 0; i < 400; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return false;
}

int run(const char* remote_path, const char* hub_path) {
    // The Hub's settings go to a folder of the test's own.
    const auto settings = std::filesystem::temp_directory_path() / ("modrelay-remote-" + std::to_string(GetCurrentProcessId()));
    std::filesystem::remove_all(settings);
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA", settings.c_str()));

    constexpr uint32_t capacity = 128;
    constexpr char json[] = R"({"schema":1,"id":"remote-hub-dll-test"})";
    const auto id = "remote-hub-dll-test";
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

    const HMODULE remote_hub = LoadLibraryA(remote_path);
    CHECK(remote_hub);
    const auto open_remote = reinterpret_cast<Entry>(GetProcAddress(remote_hub, "OpenHubWindow"));
    CHECK(open_remote && open_remote(nullptr) == 0 && open_remote(nullptr) == 0);

    mr_remote_watch watch{};
    mr_remote_state state{};
    CHECK(wait([&] { return mr_remote_alive(remote, &watch) && mr_remote_read(remote, &state); }));
    CHECK(state.status == MR_REMOTE_STOPPED && state.limit == 1 + MR_BUS_PEERS && !std::strcmp(state.address, "127.0.0.1"));
    // It keeps beating.
    const uint32_t beat = remote->beat;
    CHECK(wait([&] { return remote->beat != beat; }));

    CHECK(mr_remote_send(remote, MR_REMOTE_SET_SERVER, 0, "10.9.8.7:7000") == 1);
    CHECK(wait([&] {
        return mr_remote_read(remote, &state) && state.handled == 1 && state.result == MR_REMOTE_DONE &&
            !std::strcmp(state.address, "10.9.8.7") && state.port == 7000;
    }));
    const auto file = settings / "ModRelay" / "Hub.settings.json";
    CHECK(wait([&] {
        std::ifstream in(file);
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        return text.find("\"10.9.8.7\"") != std::string::npos && text.find("7000") != std::string::npos;
    }));

    // One Hub per process.
    const HMODULE hub = LoadLibraryA(hub_path);
    CHECK(hub);
    const auto open_window = reinterpret_cast<Entry>(GetProcAddress(hub, "OpenHubWindow"));
    CHECK(open_window && open_window(nullptr) == ERROR_ALREADY_EXISTS);
    std::filesystem::remove_all(settings);
    return 0;
}
}

int main(int argc, char** argv) {
    const int result = argc == 3 ? run(argv[1], argv[2]) : 2;
    if (!result) std::puts("REMOTE_HUB_DLL_OK");
    std::fflush(stdout);
    std::fflush(stderr);
    // The remote Hub's thread runs until the process ends.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(result));
    return result;
}
