#include <modrelay/ui/game_hub.hpp>

#include <modrelay/imgui.hpp>
#include <modrelay/language.h>
#include <modrelay/nickname.h>
#include <modrelay/options.h>
#include <modrelay/profile.h>
#include <modrelay/remote.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <new>
#include <stdio.h>
#include <string.h>

// The block tools/embed_profile.py makes, linked in by the Switch build.
#if defined(_MSC_VER)
static const unsigned char* const modrelay_profile = nullptr;
#else
extern "C" __attribute__((weak)) const unsigned char modrelay_profile[];
// A module without the native transport (a recompiled game) has no link: its
// Hub never gets one, and these stay unresolved rather than imported.
#pragma weak mr_link_open
#pragma weak mr_link_connected
#pragma weak mr_link_hub_session
#pragma weak mr_link_keyboard_due
#pragma weak mr_link_toggle
#pragma weak mr_link_edit_address
#pragma weak mr_format_endpoint
#endif

namespace modrelay::ui::game_hub {
namespace {

// The largest profile read; a platform short on memory (3DS) sets smaller ones.
#ifndef MODRELAY_HUB_NODES
#define MODRELAY_HUB_NODES 4096
#endif
#ifndef MODRELAY_HUB_STRINGS
#define MODRELAY_HUB_STRINGS (MR_PROFILE_LIMIT + MODRELAY_HUB_NODES)
#endif
enum { Nodes = MODRELAY_HUB_NODES, Strings = MODRELAY_HUB_STRINGS, MaxPages = 16, Changes = 16, ChangeFrames = 60,
       RoomLimit = 999 };
Node g_nodes[Nodes];
char g_strings[Strings];
Document g_profile;
Setup g_setup;
ConnectionRows g_rows;
bool g_ready, g_open;
// The button that opened the Hub, or closed it, is still down: the Hub must
// not act on it, and the game must not see it.
bool g_guard, g_releasing;
char g_active[64] = "connection";
// The keyboard the Hub asked for (render thread), run by update() (game thread).
enum Keyboard : uint32_t { NoKeyboard, ChatKeyboard, NameKeyboard, ServerKeyboard, RoomKeyboard };
uint32_t g_keyboard;
// Pages a second the left stick scrolls, pushed all the way; how far it goes
// to a side to turn the page, and back to turn it again.
constexpr float ScrollSpeed = 1.5f, StickTurn = .6f, StickRest = .3f;
bool g_stick_turned;
// Chat lines read on the Tchat page; the newest shown there.
uint32_t g_chat_seen, g_chat_shown;
bool g_chat_entered;
// The language the player just chose, shown until the mod applies it (or
// ChangeFrames later, should it refuse); -1 for none.
int32_t g_language_choice = -1;
unsigned g_language_frames;
// The remote Hub (modrelay/remote.h), while it beats: its state, read once a frame.
mr_remote_watch g_remote_watch;
mr_remote_state g_remote;
bool g_remote_on;
// The newest command sent to it, to tell when it refused that one.
uint32_t g_remote_sent;
// A choice sent to the remote Hub, shown until its state has it (or
// ChangeFrames later, should it refuse); -1 for none.
struct Sent {
    int32_t value = -1;
    unsigned frames;
    int32_t shown(int32_t actual) {
        if (value >= 0 && (actual == value || ++frames > ChangeFrames)) value = -1;
        return value >= 0 ? value : actual;
    }
    void set(int32_t chosen) {
        value = chosen;
        frames = 0;
    }
};
Sent g_sent_mode, g_sent_room, g_sent_private;

// The value the mod published, read as its seqlock is written.
bool published(const mr_config_slot* slot, mr_config_value* value) {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const uint32_t before = mr_config_load(&slot->applied_sequence);
        if (before & 1u) continue;
        *value = slot->applied;
        mr_config_fence();
        if (mr_config_load(&slot->applied_sequence) == before) return true;
    }
    return false;
}

// Values from the bus the mod publishes; changes to mr_option_set. A change
// shows until the mod publishes it (or gives up on it).
class ConfigBackend final : public Backend {
public:
    mr_config_value value(Ref control, mr_config_type type) override {
        const char* key = text(control, "key", "");
        const uint32_t hash = *key ? mr_config_hash(key) : 0;
        const mr_config_slot* slot = hash ? mr_config_find(g_setup.config, key) : nullptr;
        mr_config_value applied{};
        const bool known = slot && slot->type == type && published(slot, &applied);
        for (auto& change : changes_)
            if (change.key && change.key == hash && change.type == type) {
                if (known && !memcmp(&applied, &change.value, sizeof applied)) change.key = 0;
                else return change.value;
            }
        return known ? applied : decode(type, control["default"]);
    }
    void change(Ref control, mr_config_type type, const mr_config_value& value) override {
        const char* key = text(control, "key", "");
        auto* slot = *key ? const_cast<mr_config_slot*>(mr_config_find(g_setup.config, key)) : nullptr;
        if (!slot || slot->type != type || !mr_option_set(slot, value) || type == MR_CONFIG_ACTION) return;
        Change* free = nullptr;
        for (auto& change : changes_)
            if (change.key == mr_config_hash(key) || (!free && !change.key)) free = &change;
        if (free) *free = {mr_config_hash(key), type, value, 0};
    }
    // Once a frame: changes the mod never publishes stop showing.
    void age() {
        for (auto& change : changes_)
            if (change.key && ++change.frames > ChangeFrames) change.key = 0;
    }

private:
    struct Change {
        uint32_t key;
        mr_config_type type;
        mr_config_value value;
        unsigned frames;
    } changes_[Changes] = {};
};
ConfigBackend g_backend;
OptionsView* g_view;
alignas(OptionsView) unsigned char g_view_memory[sizeof(OptionsView)];

mr_config_slot* config_slot(const char* key) {
    return const_cast<mr_config_slot*>(mr_config_find(g_setup.config, key));
}

// The player's language (MR_HUB_LANGUAGE_KEY), else the mod's.
int32_t language_value() {
    const mr_config_slot* slot = config_slot(MR_HUB_LANGUAGE_KEY);
    mr_config_value applied{};
    const bool known = slot && slot->type == MR_CONFIG_ENUM && published(slot, &applied);
    if (g_language_choice >= 0) {
        if ((known && applied.integer == g_language_choice) || ++g_language_frames > ChangeFrames)
            g_language_choice = -1;
        else
            return g_language_choice;
    }
    if (known && applied.integer >= 0 && applied.integer < MR_LANGUAGE_COUNT) return applied.integer;
    // English before initialize() (a style drawn on its own).
    return g_setup.language && !strcmp(g_setup.language, "fr") ? MR_LANGUAGE_FRENCH : MR_LANGUAGE_ENGLISH;
}
}  // namespace

const char* language() { return language_value() == MR_LANGUAGE_FRENCH ? "fr" : "en"; }
const char* tr(const char* en, const char* fr) { return language_value() == MR_LANGUAGE_FRENCH ? fr : en; }

namespace {

mr_config_value text_value(const char* text) {
    mr_config_value value{};
    for (size_t i = 0; i + 1 < sizeof(value.text) && text[i]; ++i) value.text[i] = text[i];
    return value;
}

bool hub_session() { return g_setup.link && mr_link_hub_session(g_setup.link); }
bool connected() { return g_setup.link && mr_link_connected(g_setup.link); }
bool remote_online() { return g_remote_on && g_remote.status == MR_REMOTE_ONLINE; }
bool online() { return connected() || hub_session() || remote_online(); }

void read_remote() {
    static mr_remote_state state;
    g_remote_on = g_setup.remote && mr_remote_alive(g_setup.remote, &g_remote_watch);
    if (g_remote_on && mr_remote_read(g_setup.remote, &state)) g_remote = state;
    // Nothing published yet.
    if (!g_remote.limit) g_remote_on = false;
}
uint32_t remote_send(uint32_t kind, uint32_t value = 0, const char* text = nullptr) {
    const uint32_t number = mr_remote_send(g_setup.remote, kind, value, text);
    if (number) g_remote_sent = number;
    return number;
}

// What the keyboards accept: a server as the remote Hub takes it ("a.b.c.d"
// or "a.b.c.d:port"), a Steam room's number.
bool server_text(void*, const char* text) {
    for (int part = 0; part < 5; ++part) {
        unsigned value = 0, digits = 0;
        while (*text >= '0' && *text <= '9' && digits < 6) value = value * 10 + unsigned(*text++ - '0'), ++digits;
        if (!digits || (part < 4 && (digits > 3 || value > 255u)) || (part == 4 && (!value || value > 65535u)))
            return false;
        if (part < 3 && *text++ != '.') return false;
        if (part == 3 && !*text) return true;
        if (part == 3 && *text++ != ':') return false;
        if (part == 4) return !*text;
    }
    return false;
}
bool room_text(void*, const char* text) {
    unsigned digits = 0;
    for (; text[digits]; ++digits)
        if (text[digits] < '0' || text[digits] > '9') return false;
    return digits && digits <= 20;
}

// The player's name (the mod's choice of it, or the account's) and the
// language of this Hub.
void name_rows(Style& style) {
    const mr_config_slot* name = config_slot(MR_SYSTEM_NICKNAME_KEY);
    mr_config_slot* custom = config_slot(MR_CUSTOM_NICKNAME_KEY);
    mr_config_slot* language = config_slot(MR_HUB_LANGUAGE_KEY);
    const bool names = name && custom && custom->type == MR_CONFIG_STRING;
    if (language && language->type != MR_CONFIG_ENUM) language = nullptr;
    if (!names && !language) return;
    style.section(tr("Player", "Joueur"));
    if (names) {
        mr_config_value shown{};
        if (!published(name, &shown)) shown = text_value("…");
        // The name itself asks for the keyboard.
        ImGui::BeginDisabled(!g_setup.keyboard);
        if (style.readout_button(tr("Name", "Pseudo"), MR_CONFIG_STRING, shown))
            mr_config_store(&g_keyboard, NameKeyboard);
        ImGui::EndDisabled();
        style.description(tr("Shown to the other players and in the chat. By default, the console account's name. "
                             "Choose it to change it.",
                             "Affiché aux autres joueurs et dans le tchat. Par défaut, le nom du compte de la console. "
                             "Choisissez-le pour le changer."));
    }
    if (language) {
        // Each language under its own name; the id stays when the title changes language.
        static const SelectOption languages[] = {{MR_LANGUAGE_ENGLISH, "English"}, {MR_LANGUAGE_FRENCH, "Français"}};
        int32_t chosen = language_value();
        if (style.select(tr("Language###language", "Langue###language"), languages, MR_LANGUAGE_COUNT, &chosen) &&
            mr_option_set(language, mr_config_int(chosen))) {
            g_language_choice = chosen;
            g_language_frames = 0;
        }
        style.description(tr("The language of this menu.", "La langue de ce menu."));
    }
    style.end_section();
    mr_config_value chosen{};
    if (names && published(custom, &chosen) && chosen.text[0] &&
        style.button(tr("Use the account's name", "Reprendre le nom du compte")))
        mr_option_set(custom, mr_config_value{});
}

void chat(Style& style) {
    mr_chat* chat = g_setup.chat;
    const bool live = online();
    const uint32_t written = mr_chat_written(chat);
    style.section(tr("Group chat", "Discussion"));
    unsigned shown = 0;
    for (uint32_t n = written > MR_CHAT_LINES ? written - MR_CHAT_LINES + 1 : 1; n <= written; ++n) {
        static mr_chat_line line;
        if (!mr_chat_read(chat, n, &line)) continue;
        char name[MR_CHAT_NAME + 16];
        if (line.name[0]) snprintf(name, sizeof name, "%s", line.name);
        else if (!line.peer) snprintf(name, sizeof name, "%s", tr("You", "Vous"));
        else snprintf(name, sizeof name, tr("Player %u", "Joueur %u"), unsigned(line.peer));
        style.chat_line(name, line.text, !line.peer);
        ++shown;
    }
    if (!shown)
        style.chat_line(nullptr, live ? tr("No message yet.", "Aucun message pour l'instant.")
                                        : tr("Join a game to chat.", "Rejoignez une partie pour discuter."), false);
    style.end_section();
    // The page opens on the button, under the newest line.
    if (g_chat_entered) ImGui::SetKeyboardFocusHere();
    ImGui::BeginDisabled(!live || !g_setup.keyboard);
    if (style.button(tr("Write a message…", "Écrire un message…"))) mr_config_store(&g_keyboard, ChatKeyboard);
    ImGui::EndDisabled();
    style.description(tr("Sent to every player in the room, on console or PC.",
                         "Envoyé à tous les joueurs du salon, sur console ou sur PC."));
    // A new line brings the newest into view.
    if (written != g_chat_shown || g_chat_entered) ImGui::SetScrollHereY(1.f);
    g_chat_shown = written;
    g_chat_seen = written;
    g_chat_entered = false;
}
// The remote Hub's connection: the game only asks, the Hub connects.
void remote_connection(Style& style) {
    const mr_remote_state& state = g_remote;
    const bool steam = state.flags & MR_REMOTE_HAS_STEAM;
    const bool busy = state.status == MR_REMOTE_SEARCHING || state.status == MR_REMOTE_CONNECTING ||
                      state.status == MR_REMOTE_ONLINE;
    // A readout's text, at most MR_CONFIG_TEXT_SIZE bytes.
    char line[MR_CONFIG_TEXT_SIZE];
    const int text = int(MR_REMOTE_TEXT - 1);
    style.section(tr("Online game", "Partie en ligne"));
    const char* status = state.status == MR_REMOTE_ONLINE ? tr("Online", "En ligne")
        : busy ? tr("Connecting…", "Connexion…")
        : state.status == MR_REMOTE_FAILED ? tr("Connection failed", "Échec de la connexion") : tr("Offline", "Hors ligne");
    style.readout(tr("State", "État"), MR_CONFIG_STRING, text_value(status));
    // Its own number, should the Hub have refused the newest command.
    if (g_remote_sent && state.handled == g_remote_sent && state.result == MR_REMOTE_REFUSED)
        style.readout(tr("Last request", "Dernière demande"), MR_CONFIG_STRING, text_value(tr("Refused", "Refusée")));
    if (busy) {
        if (state.lobby[0]) {
            style.readout(tr("Steam room", "Salon Steam"), MR_CONFIG_STRING, text_value(state.lobby));
        } else {
            snprintf(line, sizeof line, "%.*s:%u · %s %u", text, state.address, unsigned(state.port), tr("room", "salon"),
                     unsigned(state.room));
            style.readout(tr("Server", "Serveur"), MR_CONFIG_STRING, text_value(line));
        }
        if (state.status == MR_REMOTE_ONLINE) {
            snprintf(line, sizeof line, "%u / %u", unsigned(state.players), unsigned(state.limit));
            style.readout(tr("Players", "Joueurs"), MR_CONFIG_STRING, text_value(line));
        }
        style.end_section();
        if (state.lobby[0] && state.status == MR_REMOTE_ONLINE) {
            if (style.button(tr("Invite friends…", "Inviter des amis…"))) remote_send(MR_REMOTE_INVITE);
            style.description((state.flags & MR_REMOTE_INVITE_FAILED)
                ? tr("The Steam overlay does not show in this game: give your friends the room's number instead.",
                     "L'overlay Steam ne s'affiche pas dans ce jeu : donnez plutôt le numéro du salon à vos amis.")
                : tr("Opens Steam's invitation, over the game.", "Ouvre l'invitation de Steam, par-dessus le jeu."));
        }
        if (style.button(state.lobby[0] ? tr("Leave the room", "Quitter le salon") : tr("Disconnect", "Se déconnecter")))
            remote_send(MR_REMOTE_DISCONNECT);
        return;
    }
    const int32_t mode = steam ? g_sent_mode.shown(int32_t(state.mode)) : int32_t(MR_REMOTE_SERVER);
    if (steam) {
        const SelectOption modes[] = {{MR_REMOTE_SERVER, tr("Server", "Serveur")},
                                      {MR_REMOTE_STEAM, tr("Steam rooms", "Salons Steam")}};
        int32_t chosen = mode;
        if (style.select(tr("Connection###remote_mode", "Connexion###remote_mode"), modes, 2, &chosen) &&
            chosen != mode && remote_send(MR_REMOTE_SET_MODE, uint32_t(chosen)))
            g_sent_mode.set(chosen);
        style.description(tr("A server by its address, or the rooms of Steam.",
                             "Un serveur par son adresse, ou les salons de Steam."));
    }
    if (mode == MR_REMOTE_SERVER) {
        snprintf(line, sizeof line, "%.*s:%u", text, state.address, unsigned(state.port));
        ImGui::BeginDisabled(!g_setup.keyboard);
        if (style.readout_button(tr("Server", "Serveur"), MR_CONFIG_STRING, text_value(line)))
            mr_config_store(&g_keyboard, ServerKeyboard);
        ImGui::EndDisabled();
        style.description(tr("The server the next connection joins. Choose it to change its address.",
                             "Le serveur de la prochaine connexion. Choisissez-le pour changer son adresse."));
        const Slider room{tr("Room", "Salon"), MR_CONFIG_INT, 0, 0, 1, RoomLimit, 0, "", true, false};
        mr_config_value value = mr_config_int(g_sent_room.shown(int32_t(state.room)));
        const SliderResult result = style.slider(room, &value);
        style.description(tr("Players meet in the same room on the server.",
                             "Les joueurs se retrouvent dans le même salon du serveur."));
        if (result == SliderResult::Reset) value.integer = 1;
        if (result != SliderResult::None && value.integer >= 1 && value.integer <= RoomLimit &&
            remote_send(MR_REMOTE_SET_ROOM, uint32_t(value.integer)))
            g_sent_room.set(value.integer);
        style.end_section();
        if (style.button(tr("Connect", "Se connecter"))) remote_send(MR_REMOTE_CONNECT);
        return;
    }
    bool hidden = g_sent_private.shown((state.flags & MR_REMOTE_PRIVATE) ? 1 : 0) != 0;
    if (style.toggle(tr("Private room", "Salon privé"), &hidden) && remote_send(MR_REMOTE_SET_PRIVATE, hidden))
        g_sent_private.set(hidden);
    style.description(tr("A private room is joined by its number or an invitation only.",
                         "Un salon privé ne se rejoint que par son numéro ou une invitation."));
    style.end_section();
    if (style.button(tr("Create a room", "Créer un salon"))) remote_send(MR_REMOTE_CONNECT);
    ImGui::BeginDisabled(!g_setup.keyboard);
    if (style.button(tr("Join by number…", "Rejoindre par numéro…"))) mr_config_store(&g_keyboard, RoomKeyboard);
    ImGui::EndDisabled();
    style.description(tr("The number a friend's room shows.", "Le numéro qu'affiche le salon d'un ami."));
    style.section(tr("Rooms", "Salons"));
    const char* search = state.rooms_status == MR_REMOTE_ROOMS_SEARCHING ? tr("Searching…", "Recherche…")
        : state.rooms_status == MR_REMOTE_ROOMS_FAILED ? tr("Steam's search failed", "Échec de la recherche Steam")
        : !state.rooms ? tr("No room for now", "Aucun salon pour l'instant") : nullptr;
    if (search) style.readout(tr("Public rooms", "Salons publics"), MR_CONFIG_STRING, text_value(search));
    for (uint32_t i = 0; i < state.rooms && !search; ++i) {
        const mr_remote_room& entry = state.list[i];
        char title[MR_REMOTE_NAME + 16];
        snprintf(title, sizeof title, "%.*s###room%u", int(MR_REMOTE_NAME - 1), entry.name[0] ? entry.name : tr("Room", "Salon"),
                 unsigned(i));
        snprintf(line, sizeof line, "%u / %u", unsigned(entry.players), unsigned(entry.limit));
        if (style.readout_button(title, MR_CONFIG_STRING, text_value(line)))
            if (const uint32_t number = mr_remote_join(g_setup.remote, entry.lobby)) g_remote_sent = number;
        style.description(tr("Choose it to join it.", "Choisissez-le pour le rejoindre."));
    }
    style.end_section();
    ImGui::BeginDisabled(state.rooms_status == MR_REMOTE_ROOMS_SEARCHING);
    if (style.button(tr("Refresh", "Actualiser"))) remote_send(MR_REMOTE_REFRESH);
    ImGui::EndDisabled();
}

void connection(Style& style) {
    mr_link* link = g_setup.link;
    if (g_remote_on) {
        remote_connection(style);
        if (g_rows) g_rows(style);
        name_rows(style);
        return;
    }
    style.section(tr("Online game", "Partie en ligne"));
    const char* state = !link ? tr("Through the Hub", "Par le Hub") : hub_session() ? tr("Through the Hub", "Par le Hub")
        : connected() ? tr("Connected", "Connectée") : mr_link_open(link) ? tr("Connecting…", "Connexion…")
        : tr("Offline", "Hors ligne");
    style.readout(tr("State", "État"), MR_CONFIG_STRING, text_value(state));
    if (link && !hub_session()) {
        char server[MR_ENDPOINT_TEXT_SIZE + 24];
        char endpoint[MR_ENDPOINT_TEXT_SIZE];
        mr_format_endpoint(&link->endpoint, endpoint);
        if (mr_link_open(link)) {
            snprintf(server, sizeof server, "%s · %s %u", endpoint, tr("room", "salon"), unsigned(link->room));
            style.readout(tr("Server", "Serveur"), MR_CONFIG_STRING, text_value(server));
        } else {
            // The address itself asks for the keyboard, to change it without connecting.
            if (style.readout_button(tr("Server", "Serveur"), MR_CONFIG_STRING, text_value(endpoint)))
                mr_link_edit_address(link);
            style.description(tr("The server the next connection joins. Choose it to change its address.",
                                 "Le serveur de la prochaine connexion. Choisissez-le pour changer son adresse."));
            // The room the next connection joins; the Hub DLL's rooms start at 1 too.
            const Slider room{tr("Room", "Salon"), MR_CONFIG_INT, 0, 0, 1, RoomLimit, 0, "", true, false};
            mr_config_value value = mr_config_int(int32_t(link->room));
            const SliderResult result = style.slider(room, &value);
            style.description(tr("Players meet in the same room on the server.",
                                 "Les joueurs se retrouvent dans le même salon du serveur."));
            if (result == SliderResult::Reset) value.integer = 1;
            if (result != SliderResult::None && value.integer >= 1 && value.integer <= RoomLimit)
                mr_config_store(&link->room, uint32_t(value.integer));
        }
        if (connected()) {
            unsigned players = 1;
            for (unsigned i = 0; i < MR_BUS_PEERS; ++i) players += link->transport->peers[i] != 0;
            style.readout(tr("Players", "Joueurs"), MR_CONFIG_INT, mr_config_int(int32_t(players)));
        } else if (link->connect_attempts && link->connect_status != MR_TRANSFER_OK) {
            char error[16];
            snprintf(error, sizeof error, "E%08X", unsigned(link->connect_status));
            style.readout(tr("Last attempt", "Dernier essai"), MR_CONFIG_STRING, text_value(error));
        }
        style.end_section();
        // Disconnects, or asks for the address (the keyboard starts from the last one).
        if (style.button(mr_link_open(link) ? tr("Disconnect", "Se déconnecter") : tr("Connect…", "Se connecter…")))
            mr_link_toggle(link);
    } else {
        style.end_section();
    }
    if (g_rows) g_rows(style);
    name_rows(style);
}

// The mod's version (its profile's), at the bottom of the Connexion page.
void version_rows(Style& style) {
    const char* version = text(g_profile.root(), "version", "");
    if (!*version) return;
    style.section(tr("Mod", "Mod"));
    style.readout(tr("Version", "Version"), MR_CONFIG_STRING, text_value(version));
    style.end_section();
}

void page(const Frame& frame, const Page& page) {
    Style& style = *static_cast<Style*>(frame.user);
    if (page.tab) {
        g_view->set_language(language());
        g_view->controls(page.tab["controls"]);
    }
    else if (!strcmp(page.id, "chat")) chat(style);
    else {
        connection(style);
        version_rows(style);
    }
}

}

bool initialize(const Setup& setup) {
    g_setup = setup;
    if (!g_setup.language) g_setup.language = "fr";
    const auto* block = static_cast<const unsigned char*>(setup.profile ? setup.profile : modrelay_profile);
    g_ready = false;
    if (!block || !setup.config || !setup.style) return false;
    mr_profile_header header;
    memcpy(&header, block, sizeof header);
    if (header.magic[0] != MR_PROFILE_MAGIC_0 || header.magic[1] != MR_PROFILE_MAGIC_1 || header.abi != MR_PROFILE_ABI ||
        header.json_bytes < 3 || header.json_bytes > MR_PROFILE_LIMIT)
        return false;
    // The JSON stays where the mod keeps it; the nodes point at their own copies.
    const char* json = reinterpret_cast<const char*>(block + sizeof header);
    if (!g_profile.parse(json, header.json_bytes - 1, g_nodes, Nodes, g_strings, sizeof g_strings)) return false;
    g_view = new (g_view_memory) OptionsView(*setup.style, g_backend);
    g_view->set_language(g_setup.language);
    return g_ready = true;
}

void set_connection_rows(ConnectionRows rows) { g_rows = rows; }

void open() {
    if (!g_ready) return;
    g_open = g_guard = true;
    g_releasing = false;
    modrelay::imgui::set_pad_captured(true);
}

// The pad goes back to the game once the player lets go of every button.
void close() {
    if (!g_open) return;
    g_open = false;
    g_releasing = true;
}

bool is_open() { return g_open; }

bool keyboard_due() { return g_setup.keyboard && mr_config_load(&g_keyboard) != NoKeyboard; }

void update() {
    const uint32_t wanted = mr_config_load(&g_keyboard);
    if (!wanted) return;
    mr_config_store(&g_keyboard, NoKeyboard);
    if (!g_setup.keyboard) return;
    if (wanted == ChatKeyboard && g_setup.chat) {
        const mr_text_prompt prompt{tr("Message to the room", "Message au salon"),
                                    tr("Every player in the room reads it.", "Tous les joueurs du salon le liront."),
                                    tr("Message too long", "Message trop long"), nullptr, 200, nullptr, nullptr};
        static char text[MR_CHAT_TEXT];
        if (g_setup.keyboard(&prompt, text, sizeof text) == MR_TRANSFER_OK) mr_chat_queue(g_setup.chat, text);
        g_guard = true;
    } else if (wanted == ServerKeyboard && g_setup.remote) {
        char initial[MR_REMOTE_TEXT + 8];
        snprintf(initial, sizeof initial, "%.*s:%u", int(MR_REMOTE_TEXT - 1), g_remote.address, unsigned(g_remote.port));
        const mr_text_prompt prompt{tr("Server address", "Adresse du serveur"),
                                    tr("Its IPv4 address, and its port after a colon: 192.168.1.20:8000.",
                                       "Son adresse IPv4, et son port après deux-points : 192.168.1.20:8000."),
                                    tr("Address not valid", "Adresse invalide"), initial, 21, server_text, nullptr};
        char text[MR_REMOTE_TEXT];
        if (g_setup.keyboard(&prompt, text, sizeof text) == MR_TRANSFER_OK) remote_send(MR_REMOTE_SET_SERVER, 0, text);
        g_guard = true;
    } else if (wanted == RoomKeyboard && g_setup.remote) {
        const mr_text_prompt prompt{tr("Steam room's number", "Numéro du salon Steam"),
                                    tr("The number your friend's room shows.", "Le numéro qu'affiche le salon de votre ami."),
                                    tr("Numbers only", "Des chiffres seulement"), nullptr, 20, room_text, nullptr};
        char text[MR_REMOTE_TEXT];
        if (g_setup.keyboard(&prompt, text, sizeof text) == MR_TRANSFER_OK) remote_send(MR_REMOTE_JOIN, 0, text);
        g_guard = true;
    } else if (wanted == NameKeyboard) {
        mr_config_slot* custom = config_slot(MR_CUSTOM_NICKNAME_KEY);
        const mr_config_slot* name = config_slot(MR_SYSTEM_NICKNAME_KEY);
        if (!custom || !name) return;
        const mr_text_prompt prompt{tr("Your name", "Votre pseudo"),
                                    tr("Up to 24 characters.", "24 caractères au plus."),
                                    tr("Name too long", "Pseudo trop long"), name->applied.text, 24, nullptr, nullptr};
        mr_config_value value{};
        if (g_setup.keyboard(&prompt, value.text, sizeof value.text) == MR_TRANSFER_OK) mr_option_set(custom, value);
        g_guard = true;
    }
}

namespace {
// The pad's buttons, not its sticks: a stick held is no press (a recompiled
// game moves the right one with the mouse).
bool buttons_down(ImGuiID owner) {
    bool down = false;
    for (int key = ImGuiKey_GamepadStart; key <= ImGuiKey_GamepadR3; ++key)
        if (ImGui::IsKeyDown(ImGuiKey(key))) {
            down = true;
            if (owner) ImGui::SetKeyOwner(ImGuiKey(key), owner, ImGuiInputFlags_LockUntilRelease);
        }
    return down;
}
}

void draw() {
    if (!g_open) {
        if (g_releasing) {
            if (!buttons_down(0)) {
                g_releasing = false;
                modrelay::imgui::set_pad_captured(false);
            }
            return;
        }
        // The toggle chord gave ImGui the pad: the Hub opens, rather than the
        // game stopping with nothing on the screen.
        if (!modrelay::imgui::pad_captured()) return;
        open();
        if (!g_open) return;
    }
    // Back from the link's keyboard (the server address), as from the Hub's own:
    // the button that closed it may still be down.
    static bool link_keyboard;
    const bool due = g_setup.link && mr_link_keyboard_due(g_setup.link);
    if (link_keyboard && !due) g_guard = true;
    link_keyboard = due;
    if (g_guard) {
        // Nothing the opening press reached this frame is activated.
        ImGuiContext& context = *ImGui::GetCurrentContext();
        context.NavActivateId = context.NavActivateDownId = context.NavActivatePressedId = 0;
        g_guard = buttons_down(ImGui::GetID("##opening"));
    }
    // The player handed the pad back to the game (the toggle chord): the Hub closes.
    if (!modrelay::imgui::pad_captured()) {
        g_open = false;
        return;
    }
    // ImGui only activates the chosen item while its nav cursor shows, and
    // neither the Hub's own focus (opening, turning a page) nor a touch shows
    // it: A did nothing until the pad moved the choice. The style draws the
    // choice, so the cursor always counts as shown.
    ImGui::GetIO().ConfigNavCursorVisibleAlways = true;
    // A press whose release the Hub never saw (the system keyboard took the
    // pad) leaves its item active, and ImGui then ignores A on every other
    // item until the choice moves: let it go.
    ImGuiContext& context = *ImGui::GetCurrentContext();
    if (context.ActiveId && context.ActiveIdSource == ImGuiInputSource_Gamepad &&
        !ImGui::IsKeyDown(context.IO.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown))
        ImGui::ClearActiveID();
    // A touch on nothing the pad can choose drops the choice: ImGui gives the
    // focus to the window under it (the screen around the page, or none), where
    // the pad moves nothing that shows. The pad brings the page's choice back.
    static ImGuiID chosen_window;
    ImGuiWindow* chosen = ImGui::FindWindowByID(chosen_window);
    const bool lost = !context.NavWindow || !context.NavId ||
                      (chosen && chosen != context.NavWindow &&
                       ImGui::IsWindowChildOf(chosen, context.NavWindow, false, false));
    if (!lost) {
        if (!(context.NavWindow->Flags & ImGuiWindowFlags_Popup)) chosen_window = context.NavWindow->ID;
    } else if (chosen && chosen->WasActive) {
        static const ImGuiKey moves[] = {ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft,
                                         ImGuiKey_GamepadDpadRight};
        for (ImGuiKey key : moves)
            if (ImGui::IsKeyPressed(key, false)) {
                ImGui::FocusWindow(chosen);
                break;
            }
    }
    g_backend.age();
    read_remote();
    const Ref root = g_profile.root();
    Page pages[MaxPages];
    unsigned count = 0;
    pages[count++] = {"connection", tr("Connection", "Connexion"), "portal", false, {}, false, 0};
    for (Ref tab : root["tabs"])
        if (count < MaxPages)
            pages[count++] = {text(tab, "id", ""), label(tab, "label", language()), text(tab, "icon", ""), false, tab,
                              false, 0};
    if (g_setup.chat && count < MaxPages)
        pages[count++] = {"chat", tr("Chat", "Tchat"), "chat", mr_chat_written(g_setup.chat) != g_chat_seen, {}, false, 0};
    unsigned active = 0;
    for (unsigned i = 0; i < count; ++i)
        if (!strcmp(pages[i].id, g_active)) active = i;
    const bool was_chat = !strcmp(g_active, "chat");
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    Frame frame{size.x, size.y, text(root, "title", "ModRelay"), text(root, "brand", "MODRELAY"),
                root["version"] ? text(root, "version", "") : nullptr, online(),
                pages, count, pages[active].id, page, nullptr, g_setup.style, false};
    g_setup.style->frame(frame);
    // Down past the last row the pad can choose (up past the first) shows the
    // rest of the page: rows that only show a value (the version) take no focus,
    // so ImGui would never scroll to them.
    ImGuiContext& g = *ImGui::GetCurrentContext();
    if (g.NavMoveScoringItems && g.NavWindow && !g.NavMoveResultLocal.ID && !g.NavMoveResultOther.ID &&
        (g.NavMoveDir == ImGuiDir_Down || g.NavMoveDir == ImGuiDir_Up))
        ImGui::SetScrollY(g.NavWindow, g.NavMoveDir == ImGuiDir_Down ? g.NavWindow->ScrollMax.y : 0.f);
    for (unsigned i = 0; i < count; ++i)
        if (!strcmp(pages[i].id, frame.active)) active = i;
    // L and R turn the pages, as the game's own menus do, unless the style
    // locked them for itself this frame (to turn its nested pages); so does
    // the left stick, pushed well to a side, once until it comes back.
    const float side = ImGui::GetKeyData(ImGuiKey_GamepadLStickRight)->AnalogValue -
                       ImGui::GetKeyData(ImGuiKey_GamepadLStickLeft)->AnalogValue;
    const float scroll = ImGui::GetKeyData(ImGuiKey_GamepadLStickDown)->AnalogValue -
                         ImGui::GetKeyData(ImGuiKey_GamepadLStickUp)->AnalogValue;
    int turn = int(ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) - int(ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false));
    if (!g_stick_turned && ImFabs(side) > StickTurn && ImFabs(side) > ImFabs(scroll)) {
        g_stick_turned = true;
        turn = side > 0.f ? 1 : -1;
    } else if (ImFabs(side) < StickRest) {
        g_stick_turned = false;
    }
    if (turn) active = (active + count + unsigned(turn)) % count;
    // The left stick, up or down, scrolls the page, as fast as it is pushed.
    // (The pad's choice stays where it is; the D-pad moves it.)
    if (ImFabs(scroll) > ImFabs(side) && g.NavWindow)
        ImGui::SetScrollY(g.NavWindow, g.NavWindow->Scroll.y + scroll * ScrollSpeed * g.NavWindow->InnerRect.GetHeight() *
                                                                   ImGui::GetIO().DeltaTime);
    snprintf(g_active, sizeof g_active, "%s", pages[active].id);
    // Turning to the chat opens it on its newest line, on the next frame.
    if (!was_chat && !strcmp(g_active, "chat")) g_chat_entered = true;
    // B leaves, unless ImGui uses it (an open list, a text being typed).
    const bool cancel = ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false) && !ImGui::IsAnyItemActive() &&
                        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    if (frame.close || cancel) close();
}

}

