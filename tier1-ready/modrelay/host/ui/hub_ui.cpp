#include "hub_ui.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include "../process_linux.hpp"
#endif
#include "ui_theme.hpp"
#include "ui_language.hpp"
#include "hub_style.hpp"
#include "hub_api.h"
#include "hub_edit.hpp"
#include "game_owned.hpp"
#include "hub_settings.hpp"
#include "guest_memory.hpp"
#include <modrelay/memory_bus.h>
#include <modrelay/profile.h>
#include <modrelay/ui/options.hpp>
#include "social.hpp"
#include "steam_link.hpp"
#include "json.hpp"
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <thread>
#include <vector>

namespace modrelay::host {
namespace {
namespace ui = modrelay_ui;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

using Edit = HubEdit;
// The options' values for the Hub's pages: the Hub's changes, then the game's.
class HubBackend final : public modrelay::ui::Backend {
public:
    mr_config_value value(modrelay::ui::Ref control, mr_config_type type) override;
    void change(modrelay::ui::Ref control, mr_config_type type, const mr_config_value& value) override;
};
struct View {
    std::filesystem::path settings_path;
    Json settings = Json::object();
    // The game's profile, read by the SDK as every Hub reads it.
    std::string profile_text;
    std::vector<modrelay::ui::Node> profile_nodes;
    std::vector<char> profile_strings;
    modrelay::ui::Document profile;
    bool profile_valid{};
    HubBackend backend;
    HubStyle style;
    modrelay::ui::OptionsView options{style, backend};
    std::map<std::string, Edit> edits;
    std::array<char, 16> address{};
    std::array<char, 21> lobby{};
    std::array<char, MR_CONFIG_TEXT_SIZE> nickname{};
    // The name the game keeps, as its field shows it (game_owned.hpp).
    std::array<char, MR_CONFIG_TEXT_SIZE> game_name{};
    bool game_name_editing{};
    std::array<char, chat_limit + 1> message{};
    uint32_t game{};
    int port = 8000, room = 1, mode = -1;
    float scale = 1.35f, preview_scale = 1.35f;
    bool french{}, private_room{}, notifications = true, save_pending{}, failed{};
    uint64_t seen{}, notified{};
    Clock::time_point next_scan{}, next_flush{};
    bool chat_refocus{};
    std::string chat_error;
    std::string active = "connection";
    std::thread scanner;
    std::atomic<bool> scanning{false}, cancel_scan{false};
    bool automatic_scan = true;
};
std::unique_ptr<View> view;
View& v() { return *view; }
const char* tr(const char* en, const char* fr) { return v().french ? fr : en; }

template<typename T>
T get(const Json& json, const char* key, T fallback) {
    try { return json.value(key, fallback); }
    catch (const Json::exception&) { return fallback; }
}
namespace localization = multiplayer::localization;
const char* tr(const char* source) { return localization::tr(source); }
// The local player and every peer slot of a session.
constexpr unsigned max_players = 1 + MR_BUS_PEERS;
using modrelay::ui::Ref;
const char* language() { return v().french ? "fr" : "en"; }
const char* label(Ref entry, const char* field = "label") { return modrelay::ui::label(entry, field, language()); }
template<size_t N>
void copy_text(std::array<char, N>& dest, std::string_view value) {
    const auto n = std::min(N - 1, value.size());
    std::memcpy(dest.data(), value.data(), n);
    dest[n] = 0;
}
void save() {
    auto& state = v();
    state.settings["host"] = {{"address", state.address.data()}, {"port", state.port},
        {"room", state.room}, {"lobby", state.lobby.data()}, {"customNickname", state.nickname.data()},
        {"language", state.french ? "fr" : "en"}, {"scale", state.scale},
        {"notifications", state.notifications}, {"privateRoom", state.private_room}, {"mode", state.mode}};
    if (write_hub_settings(state.settings_path, state.settings)) state.save_pending = false;
}
Ref profile() { return v().profile_valid ? v().profile.root() : Ref(); }
const char* profile_text(const char* key, const char* fallback) { return modrelay::ui::text(profile(), key, fallback); }

void read_profile(uint32_t game) {
    auto& state = v();
    state.profile_valid = false;
    const auto size = mr_hub_profile(nullptr, 0);
    if (!game || size < 3 || size > MR_PROFILE_LIMIT) return;
    auto& json = state.profile_text;
    json.assign(size, '\0');
    if (mr_hub_profile(json.data(), json.size()) != size || json.back() != '\0') return;
    // Every value takes at least one byte of the text.
    const auto capacity = static_cast<uint16_t>(std::min<size_t>(size, 0xffff));
    state.profile_nodes.resize(capacity);
    state.profile_strings.resize(size + capacity);
    if (!state.profile.parse(json.data(), size - 1, state.profile_nodes.data(), capacity,
                             state.profile_strings.data(), state.profile_strings.size())) return;
    const auto p = state.profile.root();
    const char* id = modrelay::ui::text(p, "id", "");
    state.profile_valid = p.is_object() && *id && mr_config_hash(id) == game &&
        modrelay::ui::integer(p, "schema", 0) == 1 && p["title"].is_string() && p["brand"].is_string() &&
        p["version"].is_string() && p["tabs"].is_array();
}
void scan() {
    auto& state = v();
    if (state.scanning.exchange(true)) return;
    if (state.scanner.joinable()) state.scanner.join();
    state.cancel_scan = false;
    state.scanner = std::thread([&state] {
        try { probe_game(0, state.cancel_scan); } catch (...) {}
        state.scanning = false;
    });
}
// The options are the game's, which keeps them (game_owned.hpp).
void load_edits() {
    v().edits.clear();
}
void update(Ref control, mr_config_type type, const mr_config_value& value) {
    auto& state = v();
    const std::string key = modrelay::ui::text(control, "key", "");
    if (!state.game || key.empty() || !mr_config_valid(type, &value)) return;
    state.edits[key] = {type, value, true};
}
mr_config_value current(Ref control, mr_config_type type) {
    const std::string key = modrelay::ui::text(control, "key", "");
    mr_config_value applied{};
    const bool known = v().game && !key.empty() && mr_hub_applied(mr_config_hash(key.c_str()), type, &applied);
    const auto found = v().edits.find(key);
    if (found != v().edits.end() && found->second.type == type)
        if (const auto* shown = found->second.shown(known ? &applied : nullptr, Clock::now())) return *shown;
    if (known) return applied;
    return modrelay::ui::decode(type, control["default"]);
}
mr_config_value HubBackend::value(Ref control, mr_config_type type) { return current(control, type); }
void HubBackend::change(Ref control, mr_config_type type, const mr_config_value& value) { update(control, type, value); }
const char* connection_state(mr_hub_status status) {
    switch (status) {
    case MR_HUB_CONNECTED: return tr("Online", "En ligne");
    case MR_HUB_CONNECTING: return tr("Connecting…", "Connexion…");
    case MR_HUB_DISCOVERING: return tr("Looking for the mod…", "Recherche du mod…");
    case MR_HUB_FAILED: return tr("Connection failed", "Échec de la connexion");
    default: return tr("Offline", "Hors ligne");
    }
}
// The player's name the game keeps (MR_CUSTOM_NICKNAME_KEY), when it keeps one.
bool game_keeps_name(mr_config_value* value = nullptr) {
    mr_config_value ignored{};
    return v().game && mr_hub_applied(mr_config_hash(MR_CUSTOM_NICKNAME_KEY), MR_CONFIG_STRING,
                                      value ? value : &ignored);
}
void set_name() {
    hub_social().set_name(hub_custom_name(game_keeps_name(), v().nickname.data()));
    v().save_pending = true;
}
// The game's name, in the game: the field changes it there, and the game
// saves it and announces it (mr_3ds_publish_nickname, mr_switch_publish_nickname).
void game_name_field(const char* hint, const mr_config_value& chosen) {
    auto& state = v();
    mr_config_value shown = chosen;
    if (auto found = state.edits.find(MR_CUSTOM_NICKNAME_KEY); found != state.edits.end())
        if (const auto* edit = found->second.shown(&chosen, Clock::now())) shown = *edit;
    if (!state.game_name_editing) copy_text(state.game_name, std::string_view(shown.text, strnlen(shown.text, sizeof shown.text)));
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##game_nickname", hint, state.game_name.data(), state.game_name.size());
    state.game_name_editing = ImGui::IsItemActive();
    // Empty brings the console account's name back.
    const bool valid_name = !state.game_name[0] || !display_nickname(state.game_name.data()).empty();
    if (ImGui::IsItemDeactivatedAfterEdit() && valid_name) {
        mr_config_value value{};
        std::memcpy(value.text, state.game_name.data(), strnlen(state.game_name.data(), sizeof value.text - 1));
        state.edits[MR_CUSTOM_NICKNAME_KEY] = {MR_CONFIG_STRING, value, true};
    }
    if (!valid_name) {
        ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.75f,.18f,.12f,1));
        ImGui::TextWrapped("%s",tr("Pseudo invalide : 24 caractères / 48 octets UTF-8 maximum ; aucun caractère invisible ou de contrôle."));
        ImGui::PopStyleColor();
    }
}
bool supported_game() {
    mr_config_value value{};
    return v().game && (!mr_hub_applied(mr_config_hash(MR_GAME_COMPATIBLE_KEY),
        MR_CONFIG_BOOL, &value) || value.boolean);
}
bool pose_valid() {
    mr_config_value value{};
    if (mr_hub_applied(mr_config_hash(MR_POSE_VALID_KEY), MR_CONFIG_BOOL, &value))
        return value.boolean;
    mr_hub_diagnostics details{};
    return mr_hub_get_diagnostics(&details) && details.sequence != 0;
}
void steam_panel(bool busy) {
    auto& state = v();
    const auto app = uint32_t(modrelay::ui::integer(profile(), "steamAppId", 480));
    if (const auto id = mr_hub_steam_lobby()) {
        ui::panel("steam_joined", 176);
        ImGui::Text(tr("Salon %llu"), static_cast<unsigned long long>(id));
        ImGui::Text(tr("%u / %u joueurs"), 1u + static_cast<unsigned>(hub_social().view().members.size()), max_players);
        if (ui::button(tr("Copier l’identifiant"))) ImGui::SetClipboardText(std::to_string(id).c_str());
        ImGui::SameLine();
        if (ui::button(tr("Inviter via Steam"), true)) request_steam_invite();
        if (ui::button(tr("Quitter le salon"))) mr_hub_stop();
        if (steam_invite_result() < 0)
            ImGui::TextDisabled("%s", tr("Steam overlay unavailable", "Overlay Steam indisponible"));
        ui::end_panel();
        return;
    }
    const auto browser = steam_rooms(state.game);
    ImGui::BeginDisabled(busy || !supported_game());
    state.save_pending |= ui::toggle(tr("Salon privé"), &state.private_room);
    if (ui::button(tr("Créer un salon"), true))
        state.failed = !mr_hub_start_steam(app, 0, state.private_room, state.game);
    ImGui::SameLine();
    ImGui::BeginDisabled(browser.status == BrowseStatus::searching);
    if (ui::button(tr("Actualiser"))) state.failed = !refresh_steam_rooms(app, state.game);
    ImGui::EndDisabled();
    ImGui::Spacing();
    ImGui::SetNextItemWidth(-ui::s(143));
    state.save_pending |= ImGui::InputTextWithHint("##lobby_id", tr("Identifiant du salon"),
        state.lobby.data(), state.lobby.size(), ImGuiInputTextFlags_CharsDecimal);
    ImGui::SameLine();
    if (ui::button(tr("Rejoindre"), false, {ui::s(131), 0})) {
        uint64_t id{};
        const auto* end = state.lobby.data() + std::strlen(state.lobby.data());
        const auto parse = std::from_chars(state.lobby.data(), end, id);
        state.failed = !id || parse.ec != std::errc{} || parse.ptr != end ||
            !mr_hub_start_steam(app, id, false, state.game);
    }
    ui::section(tr("Parties disponibles"));
    ImGui::BeginChild("rooms", {0, ui::s(190)}, ImGuiChildFlags_Borders);
    if (browser.status == BrowseStatus::searching) ImGui::TextDisabled("%s", tr("Recherche…"));
    else if (browser.status == BrowseStatus::failed)
        ImGui::TextDisabled("%s", tr("Steam lobby search failed", "Échec de la recherche Steam"));
    else if (browser.rooms.empty()) ImGui::TextDisabled("%s", tr("Aucun salon disponible."));
    for (const auto& room : browser.rooms) {
        ImGui::PushID(std::to_string(room.id).c_str());
        const auto name = room.name.empty() ? std::to_string(room.id) : room.name;
        ImGui::TextUnformatted(name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%u / %u", room.players, room.limit);
        if (ui::button(tr("Rejoindre ce salon")))
            state.failed = !mr_hub_start_steam(app, room.id, false, state.game);
        ImGui::Separator();
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::EndDisabled();
    if (busy && ui::button(tr("Se déconnecter"))) mr_hub_stop();
}
void server_panel(bool online, bool busy) {
    auto& state = v();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {ui::s(22), ui::s(20)});
    ImGui::BeginChild("server_form", {0, 0}, ImGuiChildFlags_Borders |
        ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
    if (online) {
        ImGui::TextDisabled("%s", tr("ADRESSE DU SERVEUR"));
        ImGui::PushFont(ui::display, ui::s(21));
        ImGui::Text("%s : %d", state.address.data(), state.port);
        ImGui::PopFont();
        if (ui::button(tr("Se déconnecter"))) mr_hub_stop();
    } else {
        ImGui::BeginDisabled(busy);
        if (ImGui::BeginTable("endpoint", 2, ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("address", ImGuiTableColumnFlags_WidthStretch, 4);
            ImGui::TableSetupColumn("port", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0); ImGui::TextDisabled("%s", tr("ADRESSE IPv4"));
            ImGui::TableSetColumnIndex(1); ImGui::TextDisabled("%s", tr("TCP PORT", "PORT TCP"));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0); ImGui::SetNextItemWidth(-1);
            state.save_pending |= ImGui::InputText("##server_ip", state.address.data(), state.address.size());
            ImGui::TableSetColumnIndex(1); ImGui::SetNextItemWidth(-1);
            state.save_pending |= ImGui::InputInt("##server_port", &state.port, 0);
            ImGui::EndTable();
        }
        if (ImGui::CollapsingHeader(tr("Room settings", "Réglages du salon"))) {
            ImGui::SetNextItemWidth(ui::s(160));
            state.save_pending |= ImGui::InputInt(tr("Room number", "Numéro de salon"), &state.room, 0);
        }
        ImGui::Dummy({0, ui::s(12)});
        ImGui::BeginDisabled(!supported_game() || state.port < 1 || state.port > 65535 || state.room < 1);
        if (ui::button(busy ? tr("Connexion…") : tr("Se connecter"), true, {ui::s(240), 0})) {
            set_name();
            state.failed = !mr_hub_start_tcp(state.address.data(), static_cast<uint16_t>(state.port),
                static_cast<uint32_t>(state.room), state.game);
        }
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (busy) { ImGui::SameLine(); if (ui::button(tr("Se déconnecter"))) mr_hub_stop(); }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}
void scan_button() {
    auto& state = v();
    const bool active = state.scanning || mr_hub_state() == MR_HUB_DISCOVERING ||
        (state.automatic_scan && !state.game);
    if (active) {
        const bool stopping = state.scanning && state.cancel_scan;
        ImGui::BeginDisabled(stopping);
        if (ui::button(stopping ? tr("Stopping…", "Arrêt…") : tr("Stop scan", "Arrêter le scan"))) {
            state.automatic_scan = false;
            state.cancel_scan = true;
            if (mr_hub_state() == MR_HUB_DISCOVERING) mr_hub_stop();
        }
        ImGui::EndDisabled();
    } else if (ui::button(tr("Scanner le jeu"))) {
        state.automatic_scan = true;
        scan();
    }
}
void connection() {
    auto& state = v();
    const auto status = mr_hub_state();
    const bool online = status == MR_HUB_CONNECTED;
    const bool busy = status == MR_HUB_CONNECTING || status == MR_HUB_DISCOVERING;
    const bool welcome = state.mode < 0;
    const bool supported = supported_game(), has_pose = supported && pose_valid();
    const auto width = ImGui::GetContentRegionAvail().x;
    const bool wide = width > ui::s(620);
    const float hero = welcome ? 168.f : 104.f;
    auto p = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    ui::landscape(draw, p, width, ui::s(hero));
    ui::text(draw, ui::at(p, 28, welcome ? 23.f : 15.f), tr("CONNEXION MULTIJOUEUR"), 10.5f, ui::rgba(203,187,131));
    const auto* heading = welcome ? (wide ? tr("Jouez à plusieurs") : tr("Jouez à\nplusieurs")) :
        online ? tr("Connexion établie") : tr("Configuration de la connexion");
    ui::text(draw, ui::at(p, 28, welcome ? 53.f : 40.f), heading, wide ? 32.f : 24.f, ui::rgba(250,244,218), true);
    if (welcome && wide) {
        char players[48];
        std::snprintf(players, sizeof(players), tr("   /   UP TO %u PLAYERS", "   /   JUSQU’À %u JOUEURS"), max_players);
        const auto subtitle = profile_text("title", "ModRelay") + std::string(players);
        ui::text(draw, ui::at(p, 29, 112), subtitle.c_str(), 11, ui::rgba(192,212,183));
    }
    ImGui::Dummy({width, ui::s(hero + 14)});
    p = ImGui::GetCursorScreenPos();
    draw->AddRectFilled(p, {p.x + width, p.y + ui::s(76)}, ui::rgba(230,232,216), ui::s(6));
    // The mod names what the middle status watches: its player character.
    const char* player = label(profile(), "playerLabel");
    const char* labels[]{tr("Émulateur"), !*player ? tr("Player", "Joueur") : player, tr("Partie")};
    const char* states[]{state.game && !supported ? tr("ROM incompatible") : (state.scanning || (state.automatic_scan && !state.game)) ? tr("Recherche…") :
        supported ? tr("Détecté") : tr("Non détecté"), has_pose ? tr("Prêt à jouer") : tr("En attente"),
        online ? tr("Connectée") : tr("Non connectée")};
    const bool good[]{supported, has_pose, online};
    for (int i = 0; i < 3; ++i) {
        const float x = p.x + width * i / 3;
        if (i) draw->AddLine({x, p.y + ui::s(18)}, {x, p.y + ui::s(58)}, ui::rgba(198,203,181), ui::s(1));
        draw->AddCircleFilled({x + ui::s(20), p.y + ui::s(39)}, ui::s(3.5f), good[i] ? ui::color(ui::green) : ui::rgba(166,151,110));
        ui::text(draw, {x + ui::s(33), p.y + ui::s(13)}, labels[i], 11, ui::color(ui::muted));
        ui::centered_text(draw, {x + ui::s(33), p.y + ui::s(27)}, ui::s(24), states[i], 14, ui::color(ui::ink));
    }
    ImGui::Dummy({width, ui::s(76)});
    ImGui::Dummy({0, ui::s(4)});
    if (welcome) {
        ui::section(tr("Mode de connexion"));
        const auto card = wide ? (width - ui::s(16)) * .5f : width;
        if (ui::choice("server_choice", tr("Votre serveur"), tr("Connexion directe · IP et port"), ui::Server, card)) {
            state.mode = 0; state.save_pending = true;
        }
        if (wide) ImGui::SameLine(0, ui::s(16));
        if (ui::choice("steam_choice", tr("Salons Steam"), tr("Parties publiques ou privées"), ui::Steam, card)) {
            state.mode = 1; state.save_pending = true;
            if (supported) refresh_steam_rooms(uint32_t(modrelay::ui::integer(profile(), "steamAppId", 480)), state.game);
        }
    } else {
        ui::section(state.mode ? tr("Salons Steam") : tr("Serveur direct"));
        if (ui::button(tr("<  Changer de mode"))) {
            mr_hub_stop(); state.mode = -1; state.failed = false; state.save_pending = true;
            return;
        }
        ImGui::Spacing();
        if (state.mode) steam_panel(busy);
        else server_panel(online, busy);
        if (status == MR_HUB_FAILED || state.failed)
            ImGui::TextColored({.65f,.25f,.19f,1}, "%s", connection_state(MR_HUB_FAILED));
        if (online) {
            ui::section(tr("Joueurs présents"));
            const auto social = hub_social().view();
            ImGui::TextDisabled(tr("%u / %u joueurs · %u distants actifs"),
                1u + unsigned(social.members.size()), max_players, unsigned(social.members.size()));
            if (ImGui::BeginTable("group_members", wide ? 3 : 1, ImGuiTableFlags_SizingStretchSame)) {
                auto member = [](const std::string& name, bool local) {
                    ImGui::TableNextColumn();
                    auto p = ImGui::GetCursorScreenPos();
                    auto* draw = ImGui::GetWindowDrawList();
                    ui::avatar(draw, ui::at(p, 20, 25), name, 17, local);
                    ui::text(draw, ui::at(p, 47, 5), name.c_str(), 15, ui::color(ui::ink));
                    ui::text(draw, ui::at(p, 47, 28), local ? tr("Vous") : tr("En ligne"), 11, ui::color(ui::muted));
                    ImGui::Dummy({0, ui::s(55)});
                };
                member(hub_social().name(), true);
                for (const auto& [id, name] : social.members) member(name, false);
                ImGui::EndTable();
            }
        }
    }
    if (width <= ui::s(610)) scan_button();
}
struct ChatView {
    struct Member { uint32_t id; std::string name; bool local; };
    struct Message { const std::string& name; const std::string& text;
        std::chrono::system_clock::time_point at; bool local; };
    struct Chat { std::vector<Member> members; std::vector<Message> messages; uint64_t revision{}; } chat;
    std::string name;
    bool connected{};
};

void roster(const ChatView& view) {
    ui::section(tr("Joueurs présents"));
    if(view.chat.members.empty()){ImGui::TextDisabled("%s",tr("Aucun joueur dans le groupe."));return;}
    for(const auto& member:view.chat.members) {
        auto p=ImGui::GetCursorScreenPos();auto d=ImGui::GetWindowDrawList();
        ui::avatar(d,ui::at(p,19,22),member.name,17,member.local);
        ui::text(d,ui::at(p,48,4),member.name.c_str(),14,ui::color(ui::ink),false,ImGui::GetContentRegionAvail().x-ui::s(52));
        char identity[48];std::snprintf(identity,sizeof(identity),"%s · #%04llu",member.local?tr("Vous"):tr("En ligne"),static_cast<unsigned long long>(member.id%10000));
        ui::text(d,ui::at(p,48,25),identity,11,ui::color(ui::muted));
        ImGui::Dummy({0,ui::s(51)});
    }
}
void chat_tab(const ChatView& view) {
    v().save_pending |= ui::toggle(tr("Son des notifications"), &v().notifications);
    bool wide=ImGui::GetContentRegionAvail().x>ui::s(790);
    float total=ImGui::GetContentRegionAvail().x,roster_width=ui::s(210);
    if(wide)ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{ui::s(22),ui::s(20)});
    ImGui::BeginChild("conversation",{wide?total-roster_width-ui::s(16):0,0},ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding);
    mr_config_value chosen{};
    if(v().mode == 1){ImGui::TextDisabled("%s",tr("Pseudo Steam"));ImGui::TextUnformatted(view.name.c_str());}
    else if(game_keeps_name(&chosen)) game_name_field(view.name.c_str(), chosen);
    else {
        ImGui::SetNextItemWidth(-1);
        bool edited=ImGui::InputTextWithHint("##nickname",view.name.c_str(),v().nickname.data(),v().nickname.size());
        bool finished=ImGui::IsItemDeactivatedAfterEdit();
        const auto normalized = display_nickname(v().nickname.data());
        const bool valid_name = !normalized.empty();
        if(edited && (valid_name || !v().nickname[0])) set_name();
        if(finished && valid_name) copy_text(v().nickname, normalized);
        if(!valid_name && v().nickname[0]) {
            ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.75f,.18f,.12f,1));
            ImGui::TextWrapped("%s",tr("Pseudo invalide : 24 caractères / 48 octets UTF-8 maximum ; aucun caractère invisible ou de contrôle."));
            ImGui::PopStyleColor();
        }
    }
    if(!wide) {
        ImGui::TextDisabled(tr("%u compagnon(s)"),static_cast<unsigned>(view.chat.members.size()));
        for(const auto& member:view.chat.members){ImGui::SameLine();ImGui::TextUnformatted(member.name.c_str());}
    }
    ImGui::Separator();
    ImGui::BeginChild("chat_history",{0,-ui::s(79)},ImGuiChildFlags_None);
    bool follow=ImGui::GetScrollY()>=ImGui::GetScrollMaxY()-ui::s(4);
    bool changed=v().seen!=view.chat.revision;
    if(view.chat.messages.empty()) {
        auto p=ImGui::GetCursorScreenPos();auto width=ImGui::GetContentRegionAvail().x;
        ui::icon(ImGui::GetWindowDrawList(),{p.x+width*.5f-ui::s(20),p.y+ui::s(60)},ui::Chat,ui::rgba(138,159,125),40);
        ImGui::Dummy({0,ui::s(124)});
        ImGui::PushFont(ui::display,ui::s(20));ImGui::TextUnformatted(tr("Aucun message"));ImGui::PopFont();
        ImGui::TextDisabled("%s",view.connected?tr("Envoyez le premier message à votre groupe."):tr("Rejoignez une partie pour discuter."));
    }
    unsigned index=0;
    for(const auto& message:view.chat.messages) {
        ImGui::PushID(static_cast<int>(index++));
        float available=ImGui::GetContentRegionAvail().x,wrap=std::max(ui::s(180),available*.83f-ui::s(30));
        auto measure=ui::body->CalcTextSizeA(ui::font_size(15),10000,wrap,message.text.c_str());
        float name_width=ui::body->CalcTextSizeA(ui::font_size(12),10000,0,message.name.c_str()).x;
        float box_width=std::min(available,std::max(measure.x+ui::s(30),name_width+ui::s(100)));
        float height=measure.y+ui::s(message.local?65.f:47.f);
        auto p=ImGui::GetCursorScreenPos();if(message.local)p.x+=available-box_width;
        auto d=ImGui::GetWindowDrawList();
        d->AddRectFilled(p,{p.x+box_width,p.y+height},message.local?ui::rgba(220,233,210):ui::rgba(237,234,217),ui::s(7));
        ui::text(d,ui::at(p,15,10),message.name.c_str(),12,ui::color(ui::green));
        auto time=std::chrono::system_clock::to_time_t(message.at);std::tm local{};
#ifdef _WIN32
        localtime_s(&local,&time);
#else
        localtime_r(&time,&local);
#endif
        char timestamp[16];std::snprintf(timestamp,sizeof(timestamp),"%02d:%02d",local.tm_hour,local.tm_min);
        ui::text(d,{p.x+box_width-ui::s(46),p.y+ui::s(10)},timestamp,10.5f,ui::color(ui::muted));
        ui::text(d,ui::at(p,15,32),message.text.c_str(),15,ui::color(ui::ink),false,wrap);
        if(message.local)ui::text(d,{p.x+ui::s(15),p.y+height-ui::s(21)},tr("Envoyé"),10,ui::color(ui::muted));
        ImGui::Dummy({available,height+ui::s(5)});ImGui::PopID();
    }
    if(changed && follow)ImGui::SetScrollHereY(1);
    ImGui::EndChild();v().seen=view.chat.revision;
    ImGui::Separator();ImGui::BeginDisabled(!view.connected);ImGui::SetNextItemWidth(-ui::s(108));
    if(v().chat_refocus){ImGui::SetKeyboardFocusHere();v().chat_refocus=false;}
    bool enter=ImGui::InputTextWithHint("##chat_message",tr("Écrire à votre groupe…"),v().message.data(),v().message.size(),ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();bool send=ui::button(tr("Envoyer"),true,{ui::s(96),0});
    if(enter || send) {
        if(hub_social().enqueue(v().message.data())){v().message[0]=0;v().chat_error.clear();v().chat_refocus=true;}
        else v().chat_error=tr("Message vide/invalide, envois trop rapides ou file pleine.");
    }
    ImGui::EndDisabled();if(!v().chat_error.empty())ImGui::TextWrapped("%s",tr(v().chat_error.c_str()));
    ImGui::EndChild();ImGui::PopStyleVar();
    if(wide){ImGui::EndGroup();ImGui::SameLine();ui::panel("participants");roster(view);ui::end_panel();}
}
void chat(const SocialView& social) {
    ChatView view;
    view.connected = mr_hub_state() == MR_HUB_CONNECTED;
    view.name = hub_social().name();
    if (view.connected) view.chat.members.push_back({0, view.name, true});
    for (const auto& [id, name] : social.members) view.chat.members.push_back({id, name, false});
    for (const auto& message : social.lines)
        view.chat.messages.push_back({message.name, message.text, message.at, !message.peer});
    view.chat.revision = social.lines.empty() ? v().seen : social.lines.back().id;
    chat_tab(view);
}

void appearance() {
    const auto previous = v().scale;
    const auto language = localization::language;
    const bool scale_editing_before = ImGui::IsAnyItemActive();
    ui::section(tr("Langue"));
    ImGui::SetNextItemWidth(ui::s(260));
    bool open=ImGui::BeginCombo("##ui_language",localization::language==localization::Language::French?"Français":"English");
    if(open) {
        if(ImGui::Selectable("English",localization::language==localization::Language::English))localization::language=localization::Language::English;
        if(ImGui::Selectable("Français",localization::language==localization::Language::French))localization::language=localization::Language::French;
        ImGui::EndCombo();
    }
    ImGui::Spacing();ImGui::Separator();

    ui::section(tr("Taille de l’interface"));
    ImGui::TextUnformatted(tr("Échelle de l’interface"));ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x-ui::s(150),ui::s(350)));
    // Keep the rendered layout stationary throughout the drag. Applying scale
    // before release moves this slider and can cross the compact-nav breakpoint,
    // which feeds a different mouse-to-value mapping back into the next frame.
    if(!scale_editing_before)v().preview_scale=v().scale;
    bool changed=ImGui::SliderFloat("##ui_scale",&v().preview_scale,.75f,3,"%.2f ×");
    const bool scale_editing=ImGui::IsItemActive();
    if(ImGui::IsItemDeactivatedAfterEdit() || (changed && !scale_editing))v().scale=v().preview_scale;
    ImGui::SameLine();if(ui::button(tr("Réinitialiser"))){v().scale=1.35f;v().preview_scale=v().scale;}
    ImGui::Dummy({0,ui::s(35)});ImGui::Separator();ui::section(profile_text("title", "ModRelay"));
    ImGui::TextDisabled("%s",tr("Typographies Cinzel & Manrope · SIL Open Font License"));
    v().french = localization::language == localization::Language::French;
    v().save_pending |= language != localization::language || previous != v().scale;
}

void diagnostics(const SocialView& social) {
    const auto p = profile();
    mr_hub_diagnostics details{};
    const bool detected = mr_hub_get_diagnostics(&details);
    ui::section(tr("État de la connexion"));
    if (ImGui::BeginTable("network_metrics", 3, ImGuiTableFlags_SizingStretchSame)) {
        const char* labels[]{tr("FRAMES SENT", "TRAMES ENVOYÉES"), tr("TRAMES REÇUES"), tr("Joueurs distants")};
        const uint64_t values[]{details.sent, details.received, social.members.size()};
        for (unsigned i = 0; i < 3; ++i) {
            ImGui::TableNextColumn();
            ui::metric(labels[i], std::to_string(values[i]).c_str(), ui::Compass);
        }
        ImGui::EndTable();
    }
    const auto fields = p["diagnosticControls"];
    ui::section(tr("Jeu local"));
    if (ImGui::BeginTable("local_details", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        auto row = [](const char* key, const std::string& value) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", key);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(value.c_str());
        };
        row(tr("Version du jeu"), v().game && !supported_game() ? tr("ROM incompatible") :
            modrelay::ui::text(p, "gameVersion", tr("Non vérifiée")));
        row(tr("Protocole"), detected ? std::to_string(details.protocol) : "—");
        #ifdef _WIN32
        row(tr("Processus"), std::to_string(GetCurrentProcessId()));
#else
        row(tr("Processus"), std::to_string(guest_process()));
#endif
        row(tr("État"), detected ? connection_state(mr_hub_state()) : tr("Jeu non détecté"));
        for (const auto field : fields) {
            if (std::string(modrelay::ui::text(field, "kind", "")) != "readout") continue;
            const auto type = modrelay::ui::value_type(field, "");
            row(label(field), readout_text(type, current(field, type), v().french));
        }
        ImGui::EndTable();
    }
    if (detected) {
        ui::section(tr("Joueurs distants"));
        const auto links = modrelay::host::hub_link_peers();
        for (const auto& [id, name] : social.members) {
            ImGui::PushID(static_cast<int>(id));
            if (ImGui::CollapsingHeader((name + "###peer").c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::TextDisabled("ID %u", id);
                for (const auto& link : links) {
                    if (link.peer != id || link.ping_ms < 0) continue;
                    // A growing queue or waiting frames means the connection is saturated.
                    ImGui::TextDisabled(tr("Ping %d ms · rate %u KiB/s · queue %u KiB · waiting %u",
                                           "Ping %d ms · débit %u Kio/s · file %u Kio · en attente %u"),
                        link.ping_ms, link.send_rate / 1024, link.pending_bytes / 1024, link.waiting_frames);
                }
            }
            ImGui::PopID();
        }
    }
    for (const auto field : fields)
        if (std::string(modrelay::ui::text(field, "kind", "")) != "readout") v().options.control(field);
}
struct PageContext { const SocialView& social; };
void page_content(const modrelay::ui::Frame& frame, const modrelay::ui::Page& page) {
    const auto& social = static_cast<const PageContext*>(frame.user)->social;
    const std::string id = page.id;
    if (page.tab) v().options.controls(page.tab["controls"]);
    else if (id == "connection") connection();
    else if (id == "chat") chat(social);
    else if (id == "interface") appearance();
    else diagnostics(social);
}
void layout(float width, float height, const SocialView& social) {
    auto& state = v();
    const auto p = profile();
    const bool unread = !social.lines.empty() && social.lines.back().id > state.seen;
    std::vector<modrelay::ui::Page> pages{{"connection", tr("Connection", "Connexion"), "portal", false, {}, true, 360}};
    for (const auto tab : p["tabs"])
        pages.push_back({modrelay::ui::text(tab, "id", ""), label(tab), modrelay::ui::text(tab, "icon", ""), false, tab,
                         false, 360});
    pages.push_back({"chat", tr("Tchat"), "chat", unread, {}, false, 360});
    pages.push_back({"diagnostic", "Diagnostic", "pulse", false, {}, false, 640});
    pages.push_back({"interface", tr("Interface"), "settings", false, {}, false, 360});

    PageContext context{social};
    modrelay::ui::Frame frame{width, height, profile_text("title", "MODRELAY"), profile_text("brand", "MODRELAY"),
        p["version"] ? profile_text("version", "") : nullptr, mr_hub_state() == MR_HUB_CONNECTED,
        pages.data(), static_cast<unsigned>(pages.size()), state.active.c_str(), page_content,
        [](const modrelay::ui::Frame&, const modrelay::ui::Page&) { scan_button(); }, &context, false};
    state.style.scale = state.scale;
    state.style.french = state.french;
    state.options.set_language(language());
    state.style.frame(frame);
    state.active = std::string(frame.active);
}
}

void initialize_hub_ui(const std::filesystem::path& directory) {
    view = std::make_unique<View>();
    auto& state = v();
    state.settings_path = hub_settings_path(directory);
    state.settings = read_hub_settings(state.settings_path);
    state.save_pending = drop_game_options(state.settings);
    const auto social = hub_social().view();
    if (!social.lines.empty()) state.notified = social.lines.back().id;
    const auto prefs = get(state.settings, "host", Json::object());
    copy_text(state.address, get(prefs, "address", std::string("127.0.0.1")));
    copy_text(state.lobby, get(prefs, "lobby", std::string{}));
    const auto previous_name = get(prefs, "nickname", std::string{});
    copy_text(state.nickname, get(prefs, "customNickname",
        previous_name == MR_DEFAULT_NICKNAME ? std::string{} : previous_name));
    state.port = get(prefs, "port", 8000);
    state.room = get(prefs, "room", 1);
    state.mode = std::clamp(get(prefs, "mode", -1), -1, 1);
    state.scale = state.preview_scale = std::clamp(get(prefs, "scale", 1.35f), .75f, 3.f);
    state.french = get(prefs, "language", std::string("en")) == "fr";
    state.notifications = get(prefs, "notifications", true);
    state.private_room = get(prefs, "privateRoom", false);
    if (mr_hub_state() != MR_HUB_CONNECTED) hub_social().set_name(state.nickname.data());

}
void run_hub_ui(const std::filesystem::path&, float width, float height) {
    auto& state = v();
    localization::language = state.french ? localization::Language::French : localization::Language::English;
    const auto now = Clock::now();
    const auto game = mr_hub_game();
    if (game != state.game) {
        state.game = game;
        read_profile(game);
        state.active = "connection";
        load_edits();
        if (state.mode == 1 && supported_game() && mr_hub_state() == MR_HUB_STOPPED)
            refresh_steam_rooms(uint32_t(modrelay::ui::integer(profile(), "steamAppId", 480)), state.game);
    }
    if (state.automatic_scan && !game && now >= state.next_scan && mr_hub_state() != MR_HUB_DISCOVERING) {
        state.next_scan = now + 500ms;
        scan();
    }
    if (now >= state.next_flush) {
        state.next_flush = now + 80ms;
        if (mr_hub_state() != MR_HUB_CONNECTED) {
            mr_config_value system_name{};
            if (game) mr_hub_applied(mr_config_hash(MR_SYSTEM_NICKNAME_KEY), MR_CONFIG_STRING, &system_name);
            hub_social().set_system_name(system_name.text);
            hub_social().set_name(hub_custom_name(game_keeps_name(), state.nickname.data()));
        }
        for (auto& [key, edit] : state.edits)
            if (edit.pending && mr_hub_request(mr_config_hash(key.c_str()), edit.type, &edit.value))
                edit.sent(now);
        if (state.save_pending && !ImGui::IsAnyItemActive()) save();
    }
    const auto social = hub_social().view();
    bool sound = false;
    for (const auto& line : social.lines)
        if (line.id > state.notified) {
            sound |= line.peer != 0;
            state.notified = line.id;
        }
    if (sound && state.notifications) notification_sound();
    layout(width, height, social);
}
void close_hub_ui() {
    if (!view) return;
    auto& state = v();
    state.cancel_scan = true;
    if (state.scanner.joinable()) state.scanner.join();
    if (state.save_pending) save();
    view.reset();
}
}
