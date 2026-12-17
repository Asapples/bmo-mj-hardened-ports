#include "steam_link.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include <dlfcn.h>
#endif
#include <steam/steam_api.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <thread>

namespace modrelay::host {
namespace {
constexpr int channel = 15942;
constexpr size_t lobby_size = sizeof(uint64_t);
constexpr size_t header_size = lobby_size + relay::WireHeader{}.size();
constexpr size_t fragment_size = 192 * 1024;
constexpr size_t max_unfragmented = k_cbMaxSteamNetworkingSocketsMessageSizeSend - header_size;
// Steam's default rate (about 256 KiB/s per player) is below a detailed
// Switch pose at 30 Hz. Steam still adapts to the connection between these.
constexpr int32 send_rate_min = 512 * 1024;
constexpr int32 send_rate_max = 16 * 1024 * 1024;
constexpr int32 send_buffer = 8 * 1024 * 1024;
// Lane frames are latest values: past this backlog for a player, the newest
// frame of each lane waits here instead of queueing behind older ones.
constexpr size_t pending_limit = 64 * 1024;
using Clock = std::chrono::steady_clock;

#ifdef _WIN32
class Environment {
public:
    Environment(const wchar_t* name, const std::wstring& value) : name_(name) {
        const auto size = GetEnvironmentVariableW(name_, nullptr, 0);
        if (size) {
            old_.resize(size);
            GetEnvironmentVariableW(name_, old_.data(), size);
        }
        SetEnvironmentVariableW(name_, value.c_str());
    }
    ~Environment() { SetEnvironmentVariableW(name_, old_.empty() ? nullptr : old_.c_str()); }
private:
    const wchar_t* name_;
    std::wstring old_;
};
#else
class Environment {
public:
    Environment(const wchar_t* name,const std::wstring& value) {
        for(;*name;++name)name_+=static_cast<char>(*name);
        if(const auto old=std::getenv(name_.c_str())){had_=true;old_=old;}
        const std::string text(value.begin(),value.end());setenv(name_.c_str(),text.c_str(),1);
    }
    ~Environment(){if(had_)setenv(name_.c_str(),old_.c_str(),1);else unsetenv(name_.c_str());}
private: std::string name_,old_;bool had_=false;
};
#endif

class SteamLink final : public Link {
public:
    SteamLink(uint32_t game, uint32_t protocol, uint64_t lobby)
        : game_(game), protocol_(protocol), wanted_lobby_(lobby),
          game_text_(std::to_string(game)), protocol_text_(std::to_string(protocol)) {}
    ~SteamLink() override {
        if (!initialized_) return;
        requests_.Unregister();
        for (const auto& [id, token] : peers_) close(id);
        if (lobby_.IsValid()) SteamMatchmaking()->LeaveLobby(lobby_);
        for (const auto& setting : settings_)
            if (setting.changed)
                SteamNetworkingUtils()->SetGlobalConfigValueInt32(setting.key, setting.previous);
        SteamAPI_Shutdown();
    }
    bool initialize(const std::filesystem::path& directory, uint32_t app) {
#ifdef _WIN32
        const auto dll = directory / L"steam_api64.dll";
        HMODULE module = LoadLibraryExW(dll.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module) return false;
        // Delay-import thunks remain bound after leaving a room.
        HMODULE pinned = nullptr;
        const bool pinned_ok = GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(module), &pinned) != FALSE;
        FreeLibrary(module);
        if (!pinned_ok) return false;
#else
        // The linked redistributable is found beside Hub.so through $ORIGIN.
        (void)directory;
#endif
        {
            const auto id = std::to_wstring(app);
            const Environment app_id(L"SteamAppId", id), game_id(L"SteamGameId", id);
            SteamErrMsg error{};
            if (SteamAPI_InitEx(&error) != k_ESteamAPIInitResult_OK) return false;
        }
        initialized_ = true;
        if (!SteamUtils() || SteamUtils()->GetAppID() != app || !SteamMatchmaking() ||
            !SteamUser() || !SteamNetworkingMessages() || !SteamNetworkingUtils()) return false;
        return true;
    }
    bool start(const std::filesystem::path& directory, uint32_t app, bool private_room) {
        if (!initialize(directory, app)) return false;
        raise_send_rate();
        requests_.Register(this, &SteamLink::accept);
        SteamNetworkingUtils()->InitRelayNetworkAccess();
        if (wanted_lobby_) {
            const CSteamID requested(static_cast<uint64>(wanted_lobby_));
            if (!requested.IsValid() || !requested.IsLobby()) return false;
            pending_ = SteamMatchmaking()->JoinLobby(requested);
        } else {
            pending_ = SteamMatchmaking()->CreateLobby(private_room ? k_ELobbyTypePrivate
                : k_ELobbyTypePublic, relay::max_members);
        }
        deadline_ = Clock::now() + std::chrono::seconds(15);
        return pending_ != k_uAPICallInvalid;
    }
    std::optional<std::vector<SteamRoom>> browse(const std::atomic<bool>& cancel) {
        using namespace std::chrono_literals;
        auto* match = SteamMatchmaking();
        match->AddRequestLobbyListStringFilter("modrelay_game", game_text_.c_str(), k_ELobbyComparisonEqual);
        match->AddRequestLobbyListStringFilter("modrelay_protocol", protocol_text_.c_str(), k_ELobbyComparisonEqual);
        match->AddRequestLobbyListDistanceFilter(k_ELobbyDistanceFilterWorldwide);
        match->AddRequestLobbyListFilterSlotsAvailable(1);
        match->AddRequestLobbyListResultCountFilter(50);
        const auto request = match->RequestLobbyList();
        if (request == k_uAPICallInvalid) return std::nullopt;
        const auto deadline = Clock::now() + 10s;
        while (!cancel && Clock::now() < deadline) {
            SteamAPI_RunCallbacks();
            bool failed = false;
            if (!SteamUtils()->IsAPICallCompleted(request, &failed)) {
                if (failed) break;
                std::this_thread::sleep_for(30ms);
                continue;
            }
            LobbyMatchList_t result{};
            if (failed || !SteamUtils()->GetAPICallResult(request, &result, sizeof(result),
                    result.k_iCallback, &failed) || failed) break;
            std::vector<SteamRoom> rooms;
            for (uint32_t i = 0; i < std::min<uint32_t>(50, result.m_nLobbiesMatching); ++i) {
                const auto room = match->GetLobbyByIndex(i);
                if (!room.IsValid() || match->GetLobbyData(room, "modrelay_game") != game_text_ ||
                    match->GetLobbyData(room, "modrelay_protocol") != protocol_text_) continue;
                const int limit = match->GetLobbyMemberLimit(room);
                const int count = match->GetNumLobbyMembers(room);
                if (limit != relay::max_members || count < 1 || count >= limit) continue;
                rooms.push_back({room.ConvertToUint64(), static_cast<uint32_t>(count), static_cast<uint32_t>(limit),
                    display_nickname(match->GetLobbyData(room, "modrelay_host"))});
            }
            return rooms;
        }
        return std::nullopt;
    }
    bool ready() const override { return ready_; }
    bool invite() override {
        if (!ready_ || !SteamFriends() || !SteamUtils()->IsOverlayEnabled()) return false;
        SteamFriends()->ActivateGameOverlayInviteDialog(lobby_);
        return true;
    }
    uint64_t room_id() const override { return lobby_.ConvertToUint64(); }
    std::string nickname() const override {
        return initialized_ && SteamFriends() ? SteamFriends()->GetPersonaName() : "";
    }

    bool tick(const std::function<void(const Delivery&)>& receive) override {
        SteamAPI_RunCallbacks();
        if (!ready_) {
            bool failed = false;
            if (!SteamUtils()->IsAPICallCompleted(pending_, &failed))
                return !failed && Clock::now() < deadline_;
            if (failed || !finish_join()) return false;
            ready_ = true;
        }
        // A lost transport leaves the roster in place while Steam reconnects.
        if (!SteamUser()->BLoggedOn()) return true;
        if (!compatible()) return false;
        if (!update_roster(receive)) return false;
        for (auto it = outbound_.begin(); it != outbound_.end();) {
            auto& frame = it->second;
            const auto chunk = std::span(frame.bytes).subspan(frame.offset).first(
                std::min(fragment_size, frame.bytes.size() - frame.offset));
            if (send_frame(it->first, frame.kind, frame.bytes.size(), frame.offset + 1, chunk))
                frame.offset += chunk.size();
            if (frame.offset == frame.bytes.size()) it = outbound_.erase(it);
            else ++it;
        }
        for (auto& [peer, lanes] : waiting_) {
            for (auto it = lanes.begin(); it != lanes.end();) {
                auto& frame = it->second;
                if (outbound_.contains(peer) || congested(peer, frame.bytes.size()) ||
                    !send_frame(peer, frame.kind, frame.bytes.size(), 0, frame.bytes)) break;
                it = lanes.erase(it);
            }
        }
        SteamNetworkingMessage_t* messages[32]{};
        const int count = SteamNetworkingMessages()->ReceiveMessagesOnChannel(channel, messages, 32);
        for (int i = 0; i < count; ++i) {
            auto* message = messages[i];
            const auto sender = message->m_identityPeer.GetSteamID64();
            const auto peer = peers_.find(sender);
            if (peer != peers_.end() && message->m_cbSize >= static_cast<int>(header_size)) {
                const std::span bytes(static_cast<const uint8_t*>(message->m_pData),
                                      static_cast<size_t>(message->m_cbSize));
                uint64_t lobby = 0;
                for (uint8_t byte : bytes.first(lobby_size)) lobby = (lobby << 8) | byte;
                relay::Header header;
                if (lobby == room_id() && relay::decode(bytes.subspan(lobby_size), header) &&
                    header.type == relay::Type::data && header.game == game_ &&
                    header.protocol == protocol_ && header.room == 1 && header.kind && header.size) {
                    auto payload = bytes.subspan(header_size);
                    if (!header.peer && payload.size() == header.size) {
                        receive({relay::Type::data, peer->second, header.kind, payload});
                    } else if (header.peer) {
                        receive_fragment(sender, peer->second, header, payload, receive);
                    }
                }
            }
            message->Release();
        }
        return true;
    }
    bool send(uint32_t kind, std::span<const uint8_t> bytes) override {
        if (!ready_ || !kind || bytes.empty() || bytes.size() > relay::max_payload ||
            !SteamUser()->BLoggedOn()) return false;
        bool sent = peers_.empty();
        const bool latest = (kind >> 24) < MR_BUS_LANES;
        for (const auto& [peer, token] : peers_) {
            if (outbound_.contains(peer) && bytes.size() > max_unfragmented) continue;
            if (bytes.size() > max_unfragmented) {
                outbound_.emplace(peer, Fragment{kind, 0, std::vector<uint8_t>(bytes.begin(), bytes.end())});
                sent = true;
                continue;
            }
            auto lanes = waiting_.find(peer);
            const bool behind = latest && lanes != waiting_.end() && lanes->second.contains(kind >> 24);
            if (latest && (behind || outbound_.contains(peer) || congested(peer, bytes.size()) ||
                           !send_frame(peer, kind, bytes.size(), 0, bytes))) {
                // Replaces an older frame of this lane that has not left yet.
                auto& frame = waiting_[peer][kind >> 24];
                frame.kind = kind;
                frame.bytes.assign(bytes.begin(), bytes.end());
                sent = true;
            } else if (!latest) {
                sent |= send_frame(peer, kind, bytes.size(), 0, bytes);
            } else {
                sent = true;
            }
        }
        return sent;
    }
    std::vector<LinkPeer> peer_stats() const override {
        std::vector<LinkPeer> result;
        if (!ready_) return result;
        for (const auto& [id, token] : peers_) {
            SteamNetworkingIdentity target{};
            target.SetSteamID64(id);
            SteamNetConnectionRealTimeStatus_t status{};
            LinkPeer peer{token};
            if (SteamNetworkingMessages()->GetSessionConnectionInfo(target, nullptr, &status) ==
                    k_ESteamNetworkingConnectionState_Connected) {
                peer.ping_ms = status.m_nPing;
                peer.send_rate = static_cast<uint32_t>(std::max(0, status.m_nSendRateBytesPerSecond));
                peer.pending_bytes = static_cast<uint32_t>(std::max(0, status.m_cbPendingReliable) +
                                                           std::max(0, status.m_cbPendingUnreliable));
            }
            const auto lanes = waiting_.find(id);
            if (lanes != waiting_.end()) peer.waiting_frames = static_cast<uint32_t>(lanes->second.size());
            result.push_back(peer);
        }
        return result;
    }
private:
    struct Fragment { uint32_t kind{}; size_t offset{}; std::vector<uint8_t> bytes; };
    struct Waiting { uint32_t kind{}; std::vector<uint8_t> bytes; };
    struct Setting { ESteamNetworkingConfigValue key; int32 wanted, previous = 0; bool changed = false; };

    // Best effort: a setting Steam refuses keeps its default.
    void raise_send_rate() {
        for (auto& setting : settings_) {
            int32 value = 0;
            size_t size = sizeof(value);
            ESteamNetworkingConfigDataType type{};
            if (SteamNetworkingUtils()->GetConfigValue(setting.key, k_ESteamNetworkingConfig_Global, 0,
                    &type, &value, &size) < k_ESteamNetworkingGetConfigValue_OK ||
                type != k_ESteamNetworkingConfig_Int32 || size != sizeof(value) || value >= setting.wanted) continue;
            setting.previous = value;
            setting.changed = SteamNetworkingUtils()->SetGlobalConfigValueInt32(setting.key, setting.wanted);
        }
    }
    bool congested(uint64_t peer, size_t next) const {
        SteamNetworkingIdentity target{};
        target.SetSteamID64(peer);
        SteamNetConnectionRealTimeStatus_t status{};
        SteamNetworkingMessages()->GetSessionConnectionInfo(target, nullptr, &status);
        const auto pending = static_cast<size_t>(std::max(0, status.m_cbPendingReliable) +
                                                 std::max(0, status.m_cbPendingUnreliable));
        return pending > std::max(pending_limit, next);
    }

    bool send_frame(uint64_t peer, uint32_t kind, uint32_t size, uint32_t fragment,
                    std::span<const uint8_t> bytes) {
        SteamNetworkingIdentity target{};
        target.SetSteamID64(peer);
        auto* network = SteamNetworkingMessages();
        const auto wire = relay::encode({relay::Type::data, game_, protocol_, 1, fragment, kind, size});
        buffer_.resize(header_size + bytes.size());
        for (unsigned i = 0; i < lobby_size; ++i)
            buffer_[i] = static_cast<uint8_t>(room_id() >> (56 - i * 8));
        std::copy(wire.begin(), wire.end(), buffer_.begin() + lobby_size);
        std::copy(bytes.begin(), bytes.end(), buffer_.begin() + header_size);
        return network->SendMessageToUser(target, buffer_.data(), static_cast<uint32_t>(buffer_.size()),
            k_nSteamNetworkingSend_ReliableNoNagle | k_nSteamNetworkingSend_AutoRestartBrokenSession,
            channel) == k_EResultOK;
    }

    void receive_fragment(uint64_t sender, uint32_t peer, const relay::Header& header,
                          std::span<const uint8_t> bytes, const std::function<void(const Delivery&)>& receive) {
        const size_t offset = header.peer - 1;
        if (header.size <= max_unfragmented || offset >= header.size || offset % fragment_size ||
            bytes.size() != std::min(fragment_size, size_t(header.size) - offset)) return;
        if (!offset) inbound_[sender] = {header.kind, 0, std::vector<uint8_t>(header.size)};
        auto found = inbound_.find(sender);
        if (found == inbound_.end()) return;
        auto& frame = found->second;
        if (frame.kind != header.kind || frame.bytes.size() != header.size || frame.offset != offset) {
            inbound_.erase(found);
            return;
        }
        std::copy(bytes.begin(), bytes.end(), frame.bytes.begin() + offset);
        frame.offset += bytes.size();
        if (frame.offset == frame.bytes.size()) {
            receive({relay::Type::data, peer, frame.kind, frame.bytes});
            inbound_.erase(found);
        }
    }
    bool finish_join() {
        bool failed = false;
        if (wanted_lobby_) {
            LobbyEnter_t result{};
            if (!SteamUtils()->GetAPICallResult(pending_, &result, sizeof(result), result.k_iCallback, &failed) ||
                failed || result.m_EChatRoomEnterResponse != k_EChatRoomEnterResponseSuccess) return false;
            lobby_ = CSteamID(result.m_ulSteamIDLobby);
            return compatible();
        }
        LobbyCreated_t result{};
        if (!SteamUtils()->GetAPICallResult(pending_, &result, sizeof(result), result.k_iCallback, &failed) ||
            failed || result.m_eResult != k_EResultOK) return false;
        lobby_ = CSteamID(result.m_ulSteamIDLobby);
        return SteamMatchmaking()->SetLobbyData(lobby_, "modrelay_game", game_text_.c_str()) &&
            SteamMatchmaking()->SetLobbyData(lobby_, "modrelay_protocol", protocol_text_.c_str()) &&
            SteamMatchmaking()->SetLobbyData(lobby_, "modrelay_host", display_nickname(nickname()).c_str());
    }
    bool compatible() const {
        return lobby_.IsValid() &&
            SteamMatchmaking()->GetLobbyMemberLimit(lobby_) == relay::max_members &&
            SteamMatchmaking()->GetLobbyData(lobby_, "modrelay_game") == game_text_ &&
            SteamMatchmaking()->GetLobbyData(lobby_, "modrelay_protocol") == protocol_text_;
    }
    bool update_roster(const std::function<void(const Delivery&)>& receive) {
        const auto self = SteamUser()->GetSteamID().ConvertToUint64();
        const int members = SteamMatchmaking()->GetNumLobbyMembers(lobby_);
        if (members < 1 || members > relay::max_members) return false;
        std::array<uint64_t, relay::max_members> ids{};
        for (int i = 0; i < members; ++i)
            ids[i] = SteamMatchmaking()->GetLobbyMemberByIndex(lobby_, i).ConvertToUint64();
        if (std::find(ids.begin(), ids.end(), self) == ids.end()) return false;
        for (auto it = peers_.begin(); it != peers_.end();) {
            if (std::find(ids.begin(), ids.end(), it->first) != ids.end()) { ++it; continue; }
            receive({relay::Type::left, it->second, 0, {}});
            close(it->first);
            outbound_.erase(it->first);
            inbound_.erase(it->first);
            waiting_.erase(it->first);
            it = peers_.erase(it);
        }
        for (const auto id : ids) {
            if (!id || id == self || peers_.contains(id)) continue;
            if (++next_peer_ == 0) ++next_peer_;
            peers_.emplace(id, next_peer_);
            receive({relay::Type::arrived, next_peer_, 0, {}});
        }
        return true;
    }
    void accept(SteamNetworkingMessagesSessionRequest_t* event) {
        if (!ready_ || !lobby_.IsValid()) return;
        const auto sender = event->m_identityRemote.GetSteamID();
        if (!sender.IsValid()) return;
        const int count = SteamMatchmaking()->GetNumLobbyMembers(lobby_);
        for (int i = 0; i < std::min<int>(count, relay::max_members); ++i)
            if (SteamMatchmaking()->GetLobbyMemberByIndex(lobby_, i) == sender) {
                SteamNetworkingMessages()->AcceptSessionWithUser(event->m_identityRemote);
                return;
            }
    }
    static void close(uint64_t peer) {
        SteamNetworkingIdentity target{};
        target.SetSteamID64(peer);
        SteamNetworkingMessages()->CloseSessionWithUser(target);
    }
    uint32_t game_, protocol_;
    uint64_t wanted_lobby_;
    std::string game_text_, protocol_text_;
    bool initialized_ = false, ready_ = false;
    CSteamID lobby_;
    SteamAPICall_t pending_ = k_uAPICallInvalid;
    CCallbackManual<SteamLink, SteamNetworkingMessagesSessionRequest_t> requests_;
    Clock::time_point deadline_;
    std::map<uint64_t, uint32_t> peers_;
    uint32_t next_peer_ = 0;
    std::map<uint64_t, Fragment> inbound_, outbound_;
    std::map<uint64_t, std::map<unsigned, Waiting>> waiting_;
    std::array<Setting, 3> settings_{{
        {k_ESteamNetworkingConfig_SendRateMin, send_rate_min},
        {k_ESteamNetworkingConfig_SendRateMax, send_rate_max},
        {k_ESteamNetworkingConfig_SendBufferSize, send_buffer}}};
    std::vector<uint8_t> buffer_;
};
}

std::optional<std::vector<SteamRoom>> list_steam(const std::filesystem::path& directory,
    uint32_t app, uint32_t game, uint32_t protocol, const std::atomic<bool>& cancel) {
    SteamLink backend(game, protocol, 0);
    if (!backend.initialize(directory, app)) return std::nullopt;
    return backend.browse(cancel);
}

std::unique_ptr<Link> connect_steam(const std::filesystem::path& directory, uint32_t app,
    uint32_t game, uint32_t protocol, uint64_t lobby, bool private_room) {
    auto link = std::make_unique<SteamLink>(game, protocol, lobby);
    if (!link->start(directory, app, private_room)) return {};
    return link;
}
}
