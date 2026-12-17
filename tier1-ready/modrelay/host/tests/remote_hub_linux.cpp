// RemoteHub.so on Linux, both ways a game gets it:
//   - through the Launcher: `Launcher --remote --launch` starts this program as
//     the emulator (its fixture mode), whose blocks the remote Hub finds
//     through process_vm_readv/writev; the Launcher then ends with it;
//   - in the game's own process, as a recompiled game loads it: OpenHubWindow
//     returns at once, the Hub running beside the game.
// Either way the Hub beats, carries out a command of the game's Hub and keeps
// the server in its settings.
// Arguments: the Launcher, or --in-game and RemoteHub.so.
#include <modrelay/memory_bus.h>
#include <modrelay/profile.h>
#include <modrelay/remote.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

namespace {

template<typename Predicate>
bool wait(Predicate done, int tries = 600) {
    for (int i = 0; i < tries; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return false;
}

// The game: its blocks, then its Hub sending a command to the remote Hub.
// "OK", or the step that failed.
const char* game() {
    constexpr uint32_t capacity = 128;
    constexpr char json[] = R"({"schema":1,"id":"remote-hub-linux-test"})";
    const auto id = "remote-hub-linux-test";
    constexpr size_t bytes = 4096 + MR_BUS_BYTES(capacity) + sizeof(mr_config_bus) + sizeof(mr_remote);
    void* mapped = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapped == MAP_FAILED) return "mmap";
    auto* memory = static_cast<uint8_t*>(mapped);
    std::memset(memory, 0, bytes);
    auto* profile = reinterpret_cast<mr_profile_header*>(memory);
    *profile = {{MR_PROFILE_MAGIC_0, MR_PROFILE_MAGIC_1}, MR_PROFILE_ABI, mr_config_hash(id), sizeof(json)};
    std::memcpy(profile + 1, json, sizeof(json));
    auto* bus = reinterpret_cast<mr_memory_bus*>(memory + 4096);
    auto* config = reinterpret_cast<mr_config_bus*>(memory + 4096 + MR_BUS_BYTES(capacity));
    auto* remote = reinterpret_cast<mr_remote*>(memory + 4096 + MR_BUS_BYTES(capacity) + sizeof(mr_config_bus));
    mr_config_init(config, id);
    if (!mr_config_define(config, MR_GAME_COMPATIBLE_KEY, MR_CONFIG_BOOL, mr_config_bool(true)) ||
        !mr_remote_init(remote, config) || !mr_bus_init_channel(bus, MR_BUS_BYTES(capacity), id, 1, capacity, 0, 0))
        return "blocks";
    mr_config_seal(config);

    mr_remote_watch watch{};
    mr_remote_state state{};
    if (!wait([&] { return mr_remote_alive(remote, &watch) && mr_remote_read(remote, &state); }))
        return "no beat";
    if (state.status != MR_REMOTE_STOPPED || state.limit != 1 + MR_BUS_PEERS) return "first state";
    const uint32_t beat = __atomic_load_n(&remote->beat, __ATOMIC_ACQUIRE);
    if (!wait([&] { return __atomic_load_n(&remote->beat, __ATOMIC_ACQUIRE) != beat; })) return "beat stopped";
    if (mr_remote_send(remote, MR_REMOTE_SET_SERVER, 0, "10.9.8.7:7000") != 1) return "send";
    if (!wait([&] {
            return mr_remote_read(remote, &state) && state.handled == 1 && state.result == MR_REMOTE_DONE &&
                !std::strcmp(state.address, "10.9.8.7") && state.port == 7000;
        }))
        return "command";
    return "OK";
}

// The emulator started by the Launcher. Its result goes to result; then it
// runs on for MODRELAY_FIXTURE_SECONDS (0 by default).
int fixture(const char* result) {
    std::ofstream(result) << game();
    const char* seconds = std::getenv("MODRELAY_FIXTURE_SECONDS");
    std::this_thread::sleep_for(std::chrono::seconds(seconds ? std::atoi(seconds) : 0));
    return 0;
}

// The Hub's settings go to a folder of the test's own.
std::filesystem::path settings_folder() {
    const auto folder = std::filesystem::temp_directory_path() / ("modrelay-remote-" + std::to_string(getpid()));
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    setenv("XDG_CONFIG_HOME", folder.c_str(), 1);
    return folder;
}
bool kept_server(const std::filesystem::path& folder) {
    std::ifstream settings(folder / "ModRelay" / "Hub.settings.json");
    const std::string text{std::istreambuf_iterator<char>(settings), {}};
    if (text.find("\"10.9.8.7\"") != std::string::npos && text.find("7000") != std::string::npos) return true;
    std::fprintf(stderr, "Settings: %s\n", text.c_str());
    return false;
}

// As a recompiled game: RemoteHub.so in this process.
int in_game(const char* remote_hub) {
    const auto folder = settings_folder();
    void* library = dlopen(remote_hub, RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        std::fprintf(stderr, "%s\n", dlerror());
        return 8;
    }
    const auto open = reinterpret_cast<int (*)(void*)>(dlsym(library, "OpenHubWindow"));
    const auto start = std::chrono::steady_clock::now();
    if (!open || open(nullptr) != 0 || open(nullptr) != 0) return 9;
    // It returned at once, the Hub running beside the game.
    if (std::chrono::steady_clock::now() - start > std::chrono::seconds(2)) return 10;
    const char* outcome = game();
    if (std::strcmp(outcome, "OK")) {
        std::fprintf(stderr, "Game: %s\n", outcome);
        return 5;
    }
    if (!wait([&] {
            std::ifstream settings(folder / "ModRelay" / "Hub.settings.json");
            const std::string text{std::istreambuf_iterator<char>(settings), {}};
            return text.find("\"10.9.8.7\"") != std::string::npos;
        }) || !kept_server(folder))
        return 7;
    std::filesystem::remove_all(folder);
    return 0;
}

int run(const char* launcher) {
    const auto folder = settings_folder();
    const auto result = folder / "fixture.txt";
    char self[4096]{};
    const auto length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (length <= 0) return 2;

    const pid_t child = fork();
    if (child < 0) return 3;
    if (child == 0) {
        execl(launcher, launcher, "--remote", "--launch", self, "--", "--fixture", result.c_str(), nullptr);
        _exit(127);
    }
    // The Launcher ends with the emulator.
    int status = 0;
    if (!wait([&] { return waitpid(child, &status, WNOHANG) == child; }, 1200)) {
        kill(child, SIGKILL);
        waitpid(child, &status, 0);
        std::fprintf(stderr, "The Launcher did not end with the emulator.\n");
        return 4;
    }
    std::ifstream in(result);
    const std::string outcome{std::istreambuf_iterator<char>(in), {}};
    if (outcome != "OK") {
        std::fprintf(stderr, "Fixture: %s\n", outcome.empty() ? "no result" : outcome.c_str());
        return 5;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status)) {
        std::fprintf(stderr, "Launcher exit status %d\n", status);
        return 6;
    }
    if (!kept_server(folder)) return 7;
    std::filesystem::remove_all(folder);
    return 0;
}

}

int main(int argc, char** argv) {
    if (argc == 3 && !std::strcmp(argv[1], "--fixture")) return fixture(argv[2]);
    const int result = argc == 3 && !std::strcmp(argv[1], "--in-game") ? in_game(argv[2]) : argc == 2 ? run(argv[1]) : 2;
    if (!result) std::puts("REMOTE_HUB_LINUX_OK");
    std::fflush(stdout);
    std::fflush(stderr);
    // In the game's process the remote Hub's thread runs until the process ends.
    _exit(result);
}
