#include "remote_control.hpp"
#include <algorithm>
#include <charconv>
#include <cstring>

namespace modrelay::host {
namespace {
// The server's rooms, as the Hub's own form accepts them.
constexpr int room_limit = 999999;

bool parse_number(std::string_view text, uint64_t limit, uint64_t& value) {
    if (text.empty() || text.size() > 20) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && value <= limit;
}

// At most size bytes of UTF-8 text, cut before a partial character.
template<size_t N>
void copy_text(char (&out)[N], std::string_view text) {
    size_t size = std::min(text.size(), N - 1);
    if (size < text.size())
        while (size && (static_cast<uint8_t>(text[size]) & 0xc0) == 0x80) --size;
    std::memcpy(out, text.data(), size);
    out[size] = 0;
}
}

bool parse_server(std::string_view text, std::string& address, int& port) {
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
    int chosen = port;
    if (const auto colon = text.find(':'); colon != std::string_view::npos) {
        uint64_t value{};
        if (!parse_number(text.substr(colon + 1), 65535, value) || !value) return false;
        chosen = static_cast<int>(value);
        text = text.substr(0, colon);
    }
    std::string shown;
    for (int part = 0; part < 4; ++part) {
        const auto dot = part < 3 ? text.find('.') : text.size();
        uint64_t value{};
        if (dot == std::string_view::npos || dot > 3 || !parse_number(text.substr(0, dot), 255, value)) return false;
        shown += (part ? "." : "") + std::to_string(value);
        text.remove_prefix(std::min(text.size(), dot + 1));
    }
    if (!text.empty()) return false;
    address = std::move(shown);
    port = chosen;
    return true;
}

bool RemoteControl::busy() const {
    const auto status = actions_.status();
    return status == MR_HUB_DISCOVERING || status == MR_HUB_CONNECTING || status == MR_HUB_CONNECTED;
}

bool RemoteControl::handle(const mr_remote_command& command, uint32_t number) {
    bool done = false, changed = false;
    const std::string_view text(command.text, strnlen(command.text, sizeof(command.text)));
    switch (command.kind) {
    case MR_REMOTE_SET_SERVER: {
        auto address = settings_.address;
        auto port = settings_.port;
        done = !busy() && parse_server(text, address, port);
        if (done) {
            changed = address != settings_.address || port != settings_.port;
            settings_.address = std::move(address);
            settings_.port = port;
        }
        break;
    }
    case MR_REMOTE_SET_ROOM:
        done = !busy() && command.value >= 1 && command.value <= room_limit;
        if (done) {
            changed = settings_.room != static_cast<int>(command.value);
            settings_.room = static_cast<int>(command.value);
        }
        break;
    case MR_REMOTE_SET_MODE:
        done = command.value == MR_REMOTE_SERVER || (command.value == MR_REMOTE_STEAM && actions_.steam());
        if (done) {
            changed = settings_.mode != static_cast<int>(command.value);
            settings_.mode = static_cast<int>(command.value);
            // The rooms are there when the page turns to them.
            if (changed && settings_.mode == MR_REMOTE_STEAM && !busy()) actions_.refresh_rooms();
        }
        break;
    case MR_REMOTE_SET_PRIVATE:
        done = !busy();
        if (done) {
            changed = settings_.private_room != (command.value != 0);
            settings_.private_room = command.value != 0;
        }
        break;
    case MR_REMOTE_CONNECT:
        done = !busy() && (settings_.mode == MR_REMOTE_SERVER ?
            actions_.start_tcp(settings_.address.c_str(), static_cast<uint16_t>(settings_.port),
                               static_cast<uint32_t>(settings_.room)) :
            actions_.steam() && actions_.start_steam(0, settings_.private_room));
        break;
    case MR_REMOTE_JOIN: {
        uint64_t lobby = command.lobby[0] | static_cast<uint64_t>(command.lobby[1]) << 32;
        if (!text.empty() && !parse_number(text, UINT64_MAX, lobby)) lobby = 0;
        done = lobby && !busy() && actions_.steam() && actions_.start_steam(lobby, false);
        break;
    }
    case MR_REMOTE_REFRESH:
        done = actions_.steam() && actions_.refresh_rooms();
        break;
    case MR_REMOTE_INVITE:
        done = actions_.status() == MR_HUB_CONNECTED && actions_.lobby();
        if (done) actions_.invite();
        break;
    case MR_REMOTE_DISCONNECT:
        actions_.stop();
        done = true;
        break;
    default:
        break;
    }
    handled_ = number;
    result_ = done ? MR_REMOTE_DONE : MR_REMOTE_REFUSED;
    return changed;
}

mr_remote_state RemoteControl::state() const {
    // The Hub's statuses, in the same order.
    static_assert(int(MR_REMOTE_STOPPED) == int(MR_HUB_STOPPED) && int(MR_REMOTE_SEARCHING) == int(MR_HUB_DISCOVERING) &&
                  int(MR_REMOTE_CONNECTING) == int(MR_HUB_CONNECTING) && int(MR_REMOTE_ONLINE) == int(MR_HUB_CONNECTED) &&
                  int(MR_REMOTE_FAILED) == int(MR_HUB_FAILED));
    mr_remote_state state{};
    state.status = static_cast<uint32_t>(actions_.status());
    state.mode = static_cast<uint32_t>(settings_.mode);
    const bool steam = actions_.steam();
    state.flags = (steam ? MR_REMOTE_HAS_STEAM : 0u) | (settings_.private_room ? MR_REMOTE_PRIVATE : 0u) |
        (actions_.invite_result() < 0 ? MR_REMOTE_INVITE_FAILED : 0u);
    state.port = static_cast<uint32_t>(settings_.port);
    state.room = static_cast<uint32_t>(settings_.room);
    state.players = state.status == MR_HUB_CONNECTED ? actions_.players() : 0;
    state.limit = 1 + MR_BUS_PEERS;
    state.handled = handled_;
    state.result = result_;
    copy_text(state.address, settings_.address);
    if (const auto lobby = actions_.lobby()) copy_text(state.lobby, std::to_string(lobby));
    if (steam) {
        const auto browser = actions_.rooms();
        switch (browser.status) {
        case BrowseStatus::searching: state.rooms_status = MR_REMOTE_ROOMS_SEARCHING; break;
        case BrowseStatus::ready: state.rooms_status = MR_REMOTE_ROOMS_READY; break;
        case BrowseStatus::failed: state.rooms_status = MR_REMOTE_ROOMS_FAILED; break;
        default: state.rooms_status = MR_REMOTE_ROOMS_IDLE; break;
        }
        for (const auto& room : browser.rooms) {
            if (state.rooms == MR_REMOTE_ROOMS) break;
            auto& entry = state.list[state.rooms++];
            entry.lobby[0] = static_cast<uint32_t>(room.id);
            entry.lobby[1] = static_cast<uint32_t>(room.id >> 32);
            entry.players = room.players;
            entry.limit = room.limit;
            copy_text(entry.name, room.name);
        }
    }
    return state;
}
}
