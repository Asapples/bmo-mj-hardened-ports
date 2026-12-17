#include "tcp_link.hpp"
#include "socket_platform.hpp"
#include <algorithm>
#include <chrono>

namespace modrelay::host {
namespace {
using Clock = std::chrono::steady_clock;
constexpr size_t header_size = relay::WireHeader{}.size();

class TcpLink final : public LoopbackLink {
public:
    TcpLink(uint32_t game, uint32_t protocol, uint32_t room, std::string title = {})
        : identity_{relay::Type::hello, game, protocol, room}, title_(std::move(title)) {}
    ~TcpLink() override {
        if (socket_ != INVALID_SOCKET) closesocket(socket_);
        if (started_) WSACleanup();
    }
    bool start(const char* ipv4, uint16_t port) {
        if (!ipv4 || !port || !identity_.room || (!identity_.game != !identity_.protocol)) return false;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        WSADATA data{};
        started_ = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!started_ || inet_pton(AF_INET, ipv4, &address.sin_addr) != 1) return false;
        socket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (socket_ == INVALID_SOCKET) return false;
        u_long enabled = 1;
        if (ioctlsocket(socket_, FIONBIO, &enabled)) return false;
        const BOOL option = TRUE;
        setsockopt(socket_, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&option), sizeof(option));
        setsockopt(socket_, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<const char*>(&option), sizeof(option));
        const int result = connect(socket_, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
        if (result && WSAGetLastError() != WSAEWOULDBLOCK) return false;
        connecting_ = result != 0;
        deadline_ = Clock::now() + std::chrono::seconds(5);
        if (identity_.game) queue(identity_);
        else refresh();
        return true;
    }
    bool tick(const std::function<void(const Delivery&)>& receive) override {
        if (!ready() && (identity_.game || chosen_ || refreshing_) && Clock::now() >= deadline_) return false;
        if (connecting_) {
            fd_set output{}, errors{};
            FD_SET(socket_, &output);
            FD_SET(socket_, &errors);
            timeval timeout{};
            if (select(static_cast<int>(socket_) + 1, nullptr, &output, &errors, &timeout) == SOCKET_ERROR ||
                FD_ISSET(socket_, &errors)) return false;
            if (!FD_ISSET(socket_, &output)) return true;
            connecting_ = false;
        }
        if (!output_.empty()) {
            const int count = ::send(socket_, reinterpret_cast<const char*>(output_.data() + offset_),
                                     static_cast<int>(output_.size() - offset_), SocketSendFlags);
            if (!count || (count < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) return false;
            if (count > 0) offset_ += count;
            if (offset_ == output_.size()) { output_.clear(); offset_ = 0; }
        }
        for (unsigned i = 0; i < 8; ++i) {
            uint8_t buffer[32768];
            const int count = recv(socket_, reinterpret_cast<char*>(buffer), sizeof(buffer), 0);
            if (count < 0) return WSAGetLastError() == WSAEWOULDBLOCK;
            if (!count) return false;
            input_.insert(input_.end(), buffer, buffer + count);
            if (!parse(receive)) return false;
        }
        return true;
    }
    bool ready() const override { return self_ != 0; }
    bool send(uint32_t kind, std::span<const uint8_t> payload) override {
        if (!ready() || !output_.empty() || !kind || payload.empty() ||
            payload.size() > relay::max_payload) return false;
        auto header = identity_;
        header.type = relay::Type::data;
        header.kind = kind;
        // Lane snapshots are mostly zero words. Pack them when that saves bytes.
        if ((kind >> 24) < MR_BUS_LANES) {
            packed_.resize(payload.size() - 1);
            const auto size = mr_relay_pack(payload.data(), static_cast<uint32_t>(payload.size()),
                                            packed_.data(), static_cast<uint32_t>(packed_.size()));
            if (size) {
                header.kind |= MR_RELAY_PACKED;
                payload = std::span(packed_).first(size);
            }
        }
        header.size = static_cast<uint32_t>(payload.size());
        const auto wire = relay::encode(header);
        output_.assign(wire.begin(), wire.end());
        output_.insert(output_.end(), payload.begin(), payload.end());
        return true;
    }
    bool refresh() override {
        if (identity_.game || chosen_ || refreshing_ || !output_.empty()) return false;
        pending_.clear();
        refreshing_ = true;
        deadline_ = Clock::now() + std::chrono::seconds(5);
        queue({relay::Type::discover, 0, 0, identity_.room});
        return true;
    }
    bool choose(uint32_t peer) override {
        if (identity_.game || chosen_ || refreshing_ || !output_.empty()) return false;
        auto found = std::find_if(sources_.begin(), sources_.end(),
            [peer](const LoopbackSource& source) { return source.peer == peer; });
        if (found == sources_.end()) return false;
        chosen_ = peer;
        identity_.game = found->game;
        identity_.protocol = found->protocol;
        deadline_ = Clock::now() + std::chrono::seconds(5);
        queue({relay::Type::follow, 0, 0, identity_.room, peer});
        return true;
    }
    const std::vector<LoopbackSource>& sources() const override { return sources_; }
    uint32_t catalog_revision() const override { return catalog_revision_; }

private:
    void queue(const relay::Header& header) {
        const auto bytes = relay::encode(header);
        output_.assign(bytes.begin(), bytes.end());
    }
    bool discover(const relay::Header& header, std::span<const uint8_t> payload) {
        if (!refreshing_ || header.kind) return false;
        if (header.type == relay::Type::catalogue_end && !header.peer && payload.empty()) {
            sources_ = std::move(pending_);
            refreshing_ = false;
            ++catalog_revision_;
            return true;
        }
        if (header.type != relay::Type::source || !header.peer ||
            payload.size() > 2 * relay::max_source_name + 1 || pending_.size() >= relay::max_sources) return false;
        const std::string_view label(reinterpret_cast<const char*>(payload.data()), payload.size());
        const auto separator = label.find('\0');
        if (separator == std::string_view::npos) return false;
        pending_.push_back({header.peer, header.game, header.protocol, display_nickname(label.substr(0, separator)),
                            display_nickname(label.substr(separator + 1))});
        return true;
    }
    bool parse(const std::function<void(const Delivery&)>& receive) {
        size_t cursor = 0;
        while (input_.size() - cursor >= header_size) {
            const auto bytes = std::span(input_).subspan(cursor);
            relay::Header header;
            if (!relay::decode(bytes, header) || header.room != identity_.room ||
                (identity_.game && (!relay::same_room(header, identity_) || !header.peer))) return false;
            if (bytes.size() < header_size + header.size) break;
            if (!identity_.game) {
                if (!discover(header, bytes.subspan(header_size, header.size))) return false;
            } else if (header.type == relay::Type::welcome && !self_ && !header.size && !header.kind) {
                self_ = header.peer;
                if (!title_.empty())
                    send(relay::source_kind,
                         {reinterpret_cast<const uint8_t*>(title_.data()), title_.size()});
            } else if (self_ && header.peer != self_ &&
                       (((header.type == relay::Type::arrived || header.type == relay::Type::left) &&
                         !header.size && !header.kind) ||
                        (header.type == relay::Type::data && header.size && header.kind))) {
                auto payload = bytes.subspan(header_size, header.size);
                if (mr_relay_packed(header.kind)) {
                    const auto total = mr_relay_unpacked_size(payload.data(), header.size);
                    if (!total || total > relay::max_payload) return false;
                    unpacked_.resize(total);
                    mr_relay_unpack(payload.data(), unpacked_.data(), total);
                    payload = unpacked_;
                }
                receive({header.type, header.peer, relay::plain_kind(header.kind), payload});
            } else return false;
            cursor += header_size + header.size;
        }
        if (cursor) input_.erase(input_.begin(), input_.begin() + cursor);
        return true;
    }
    relay::Header identity_;
    SOCKET socket_ = INVALID_SOCKET;
    bool started_ = false, connecting_ = false;
    uint32_t self_ = 0, chosen_ = 0;
    bool refreshing_{};
    uint32_t catalog_revision_{};
    std::string title_;
    std::vector<LoopbackSource> sources_, pending_;
    size_t offset_ = 0;
    Clock::time_point deadline_;
    std::vector<uint8_t> input_, output_, packed_, unpacked_;
};
}

std::unique_ptr<Link> connect_tcp(const char* ipv4, uint16_t port, uint32_t game,
                                  uint32_t protocol, uint32_t room, std::string title) {
    auto link = std::make_unique<TcpLink>(game, protocol, room, std::move(title));
    if (!link->start(ipv4, port)) return {};
    return link;
}
std::unique_ptr<LoopbackLink> connect_loopback_tcp(const char* ipv4, uint16_t port, uint32_t room) {
    auto link = std::make_unique<TcpLink>(0, 0, room);
    if (!link->start(ipv4, port)) return {};
    return link;
}

}
