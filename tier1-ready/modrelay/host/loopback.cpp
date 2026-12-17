#include "tcp_link.hpp"
#include "ui/ui_theme.hpp"
#include "ui/window.hpp"
#include <modrelay/config.h>
#ifdef _WIN32
#include <conio.h>
#else
#include <poll.h>
#include <unistd.h>
#endif
#include <mutex>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace modrelay;
using namespace std::chrono_literals;

namespace {
namespace ui = modrelay_ui;
struct Options {
    std::string address = "127.0.0.1";
    unsigned port = 8000, room = 1, peer = 0;
    bool frozen = false, headless = false;
};
enum class Status { offline, connecting, choosing, joining, connected, failed };
struct State {
    std::atomic<Status> status{Status::offline};
    std::atomic<bool> frozen{};
    std::atomic<uint32_t> source{};
    std::atomic<uint64_t> received{}, sent{};
    std::atomic<uint32_t> selection{};
    std::mutex catalogue_mutex;
    std::vector<host::LoopbackSource> catalogue;
    std::jthread worker;

    std::vector<host::LoopbackSource> sources() {
        std::lock_guard lock(catalogue_mutex);
        return catalogue;
    }

    void stop() {
        if (worker.joinable()) { worker.request_stop(); worker.join(); }
        status = Status::offline;
        source = selection = 0;
        std::lock_guard lock(catalogue_mutex);
        catalogue.clear();
    }
    void start(const Options& options) {
        stop();
        status = Status::connecting;
        received = sent = 0;
        worker = std::jthread([this, options](std::stop_token stop) {
            try { exchange(stop, options); }
            catch (...) { status = Status::failed; }
        });
    }
    void exchange(std::stop_token stop, const Options& options) {
        auto link = host::connect_loopback_tcp(options.address.c_str(), static_cast<uint16_t>(options.port),
            options.room);
        if (!link) { status = Status::failed; return; }
        uint32_t peer = 0, catalogue_revision = 0;
        auto refresh_at = std::chrono::steady_clock::now() + 1s;
        bool named = false, dirty = false;
        std::vector<uint8_t> snapshot;
        auto next = std::chrono::steady_clock::now();
        constexpr std::string_view name = "Loopback";
        while (!stop.stop_requested() && link->tick([&](const host::Delivery& message) {
            if (message.type == relay::Type::arrived) named = false;
            if (message.type == relay::Type::left && message.peer == peer) {
                peer = 0;
                source = 0;
                snapshot.clear();
            }
            if (message.type != relay::Type::data || message.kind != 1 ||
                message.peer != peer) return;
            ++received;
            if (frozen && !snapshot.empty()) return;
            source = peer;
            snapshot.assign(message.bytes.begin(), message.bytes.end());
            dirty = true;
        })) {
            if (!peer && link->ready()) break; // The selected source has left.
            if (!peer && link->catalog_revision()) {
                status = Status::choosing;
                const auto& available = link->sources();
                if (catalogue_revision != link->catalog_revision()) {
                    catalogue_revision = link->catalog_revision();
                    std::lock_guard lock(catalogue_mutex);
                    catalogue = available;
                }
                auto selected = selection.load();
                if (options.headless)
                    selected = options.peer ? options.peer : available.size() == 1 ? available.front().peer : 0;
                if (selected && link->choose(selected)) {
                    peer = selected;
                    status = Status::joining;
                } else if (std::chrono::steady_clock::now() >= refresh_at && link->refresh()) {
                    refresh_at = std::chrono::steady_clock::now() + 1s;
                }
            }
            if (link->ready()) {
                status = Status::connected;
                const auto now = std::chrono::steady_clock::now();
                if (!named) named = link->send(host::profile_packet,
                    {reinterpret_cast<const uint8_t*>(name.data()), name.size()});
                if (named && !snapshot.empty() && (dirty || frozen) && now >= next &&
                    link->send(MR_BUS_KIND_LIMIT, snapshot)) {
                    next = now + 16ms;
                    dirty = false;
                    ++sent;
                }
            }
            std::this_thread::sleep_for(2ms);
        }
        source = 0;
        status = stop.stop_requested() ? Status::offline : Status::failed;
    }
};

void usage() {
    puts("Loopback.exe [--peer ID] [--ip IPv4] [--port 8000] [--room 1] [--frozen] [--headless]");
}
bool number(const char* text, unsigned& result) {
    const auto* end = text + std::strlen(text);
    const auto read = std::from_chars(text, end, result);
    return read.ec == std::errc{} && read.ptr == end && result != 0;
}
bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--frozen") { options.frozen = true; continue; }
        if (arg == "--headless") { options.headless = true; continue; }
        if (++i == argc) return false;
        if (arg == "--peer") { if (!number(argv[i], options.peer)) return false; }
        else if (arg == "--ip") options.address = argv[i];
        else if (arg == "--port") { if (!number(argv[i], options.port) || options.port > 65535) return false; }
        else if (arg == "--room") { if (!number(argv[i], options.room)) return false; }
        else return false;
    }
    return true;
}
const char* status_text(Status status) {
    switch (status) {
    case Status::connecting: return "Connexion…";
    case Status::choosing: return "Choisir un joueur";
    case Status::joining: return "Connexion au salon…";
    case Status::connected: return "Connecté";
    case Status::failed: return "Connexion interrompue";
    default: return "Hors ligne";
    }
}
int window(Options options, State& state) {
    std::array<char, 16> ip{};
    std::memcpy(ip.data(), options.address.data(), std::min(ip.size() - 1, options.address.size()));
    int port = static_cast<int>(options.port);
    unsigned room = options.room;


    return host::run_window(host::window_module(), {L"ModRelayLoopbackWindow", L"ModRelay · Loopback",
        720, 660, {540, 510}}, [&](float width, float height) {
        ui::style(1.35f);
        ImGui::PushFont(ui::body, ui::s(17));
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({width, height});
        ImGui::Begin("##loopback", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        const auto status = state.status.load();
        const bool active = status != Status::offline && status != Status::failed;
        const auto p = ImGui::GetCursorScreenPos();
        const auto w = ImGui::GetContentRegionAvail().x;
        ui::landscape(ImGui::GetWindowDrawList(), p, w, ui::s(108));
        ui::text(ImGui::GetWindowDrawList(), ui::at(p, 22, 16), "MODRELAY", 11, ui::rgba(214,195,137));
        ui::text(ImGui::GetWindowDrawList(), ui::at(p, 22, 40), "Loopback", 31, ui::rgba(250,244,218), true);
        ImGui::Dummy({w, ui::s(108)});
        ui::badge(status_text(status), status == Status::connected);

        ImGui::BeginDisabled(active);
        if (ImGui::BeginTable("endpoint", 3, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("ip", ImGuiTableColumnFlags_WidthStretch, 2);
            ImGui::TableSetupColumn("port", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("room", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextDisabled("ADRESSE IPv4");
            ImGui::TableNextColumn(); ImGui::TextDisabled("PORT TCP");
            ImGui::TableNextColumn(); ImGui::TextDisabled("SALON");
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); ImGui::InputText("##ip", ip.data(), ip.size());
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); ImGui::InputInt("##port", &port, 0);
            ImGui::TableNextColumn(); ImGui::SetNextItemWidth(-1); ImGui::InputScalar("##room", ImGuiDataType_U32, &room);
            ImGui::EndTable();
        }
        ImGui::EndDisabled();
        if (active) {
            if (ui::button("Se déconnecter")) state.stop();
        } else {
            ImGui::BeginDisabled(port < 1 || port > 65535 || !room);
            if (ui::button("Se connecter", true)) {
                options.address = ip.data();
                options.port = static_cast<unsigned>(port);
                options.room = room;
                state.start(options);
            }
            ImGui::EndDisabled();
        }
        if (status == Status::choosing) {
            ui::section("Joueur à répliquer");
            const auto sources = state.sources();
            if (sources.empty()) ImGui::TextDisabled("Aucun joueur connecté à ce salon.");
            for (const auto& player : sources) {
                ImGui::PushID(static_cast<int>(player.peer));
                const auto label = (player.name.empty() ? std::string("Joueur") : player.name) +
                    " · #" + std::to_string(player.peer) + (player.title.empty() ? "" : " — " + player.title);
                if (ImGui::Selectable((label + "###source").c_str(), state.selection == player.peer))
                    state.selection = player.peer;
                ImGui::PopID();
            }
        }
        ImGui::Separator();
        bool frozen = state.frozen;
        if (ui::toggle("Figer la pose du clone", &frozen)) state.frozen = frozen;
        const auto source = state.source.load();
        ImGui::TextDisabled("%s", !source ? "En attente d’une pose du joueur" :
            frozen ? "Pose figée · retransmission active" : "Pose du joueur en direct");
        if (ImGui::BeginTable("poses", 2, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextColumn(); ui::metric("POSES REÇUES", std::to_string(state.received).c_str(), ui::Pulse);
            ImGui::TableNextColumn(); ui::metric("POSES RENVOYÉES", std::to_string(state.sent).c_str(), ui::Sync);
            ImGui::EndTable();
        }
        ImGui::End();
        ImGui::PopFont();
    });
}
}

int main(int argc, char** argv) {
    Options options;
    if (argc == 2 && std::string_view(argv[1]) == "--help") { usage(); return 0; }
    if (!parse(argc, argv, options)) { usage(); return 2; }
    State state;
    state.frozen = options.frozen;
    if (!options.headless) return window(options, state);
    state.start(options);
    while (state.status != Status::failed) {
#ifdef _WIN32
        if (_kbhit()) {
            const auto key = _getch();
#else
        pollfd input{STDIN_FILENO, POLLIN, 0};
        if (poll(&input, 1, 0) > 0 && (input.revents & POLLIN)) {
            const auto key = getchar();
#endif
            if (key == 'q' || key == 'Q' || key == 27) return 0;
            if (key == ' ') state.frozen = !state.frozen;
        }
        std::this_thread::sleep_for(10ms);
    }
    fputs("Connection closed.\n", stderr);
    return 1;
}
