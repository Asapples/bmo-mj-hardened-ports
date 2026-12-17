#include "relay_wire.hpp"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <deque>
#include <list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace relay = modrelay::relay;
using Bytes = std::vector<uint8_t>;
using Clock = std::chrono::steady_clock;
constexpr size_t max_connections = relay::max_sources;
constexpr size_t max_queue = 2 * relay::max_payload + 4096;
constexpr size_t header_size = relay::WireHeader{}.size();

#ifdef _WIN32
using SocketId = SOCKET;
constexpr SocketId invalid_socket = INVALID_SOCKET;
constexpr int send_flags = 0;
void close_socket(SocketId socket) { closesocket(socket); }
int socket_error() { return WSAGetLastError(); }
bool wait_again() { return socket_error() == WSAEWOULDBLOCK; }
bool nonblocking(SocketId socket) {
    u_long enabled = 1;
    return ioctlsocket(socket, FIONBIO, &enabled) == 0;
}
int wait_ready(SocketId, fd_set& input, fd_set& output, timeval& timeout) {
    return select(0, &input, &output, nullptr, &timeout);
}
#else
using SocketId = int;
constexpr SocketId invalid_socket = -1;
constexpr int send_flags = MSG_NOSIGNAL;
void close_socket(SocketId socket) { close(socket); }
int socket_error() { return errno; }
bool wait_again() {
    const int error = socket_error();
    return error == EINTR || error == EAGAIN || error == EWOULDBLOCK;
}
bool nonblocking(SocketId socket) {
    if (socket >= FD_SETSIZE) return false;
    const int flags = fcntl(socket, F_GETFL);
    return flags >= 0 && fcntl(socket, F_SETFL, flags | O_NONBLOCK) == 0;
}
int wait_ready(SocketId highest, fd_set& input, fd_set& output, timeval& timeout) {
    return select(highest + 1, &input, &output, nullptr, &timeout);
}
#endif
struct Socket {
    SocketId value = invalid_socket;
    ~Socket() { if (value != invalid_socket) close_socket(value); }
    Socket() = default;
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
};
struct Client {
    struct Packet {
        std::shared_ptr<const Bytes> bytes;
        uint32_t peer{}, kind{};
    };
    Socket socket;
    relay::Header identity;
    Clock::time_point activity = Clock::now();
    Bytes input;
    std::deque<Packet> output;
    size_t offset = 0, queued = 0;
    bool closing = false;
    uint32_t followed{};
    std::string name, game_title;
    Clock::time_point last_catalogue{};
};

class Server {
public:
    bool open(const char* bind_address, uint16_t port) {
        listener_.value = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener_.value == invalid_socket) return false;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        if (inet_pton(AF_INET, bind_address, &address.sin_addr) != 1) return false;
#ifdef _WIN32
        constexpr int reuse = SO_EXCLUSIVEADDRUSE;
#else
        constexpr int reuse = SO_REUSEADDR;
#endif
        const int exclusive = 1;
        if (setsockopt(listener_.value, SOL_SOCKET, reuse,
                       reinterpret_cast<const char*>(&exclusive), sizeof(exclusive))) return false;
        return !bind(listener_.value, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) &&
            !listen(listener_.value, SOMAXCONN) && nonblocking(listener_.value);
    }
    bool tick() {
        fd_set input{}, output{};
        FD_SET(listener_.value, &input);
        auto highest = listener_.value;
        for (const auto& client : clients_) {
            highest = std::max(highest, client.socket.value);
            FD_SET(client.socket.value, &input);
            if (!client.output.empty()) FD_SET(client.socket.value, &output);
        }
        timeval timeout{0, 200000};
        if (wait_ready(highest, input, output, timeout) < 0) return wait_again();
        if (FD_ISSET(listener_.value, &input)) accept_client();
        const auto now = Clock::now();
        for (auto& client : clients_) {
            if (!client.identity.peer && now - client.activity > std::chrono::seconds(5))
                client.closing = true;
            if (!client.closing && FD_ISSET(client.socket.value, &input)) read(client);
            if (!client.closing && FD_ISSET(client.socket.value, &output)) write(client);
        }
        for (auto it = clients_.begin(); it != clients_.end();) {
            if (!it->closing) { ++it; continue; }
            if (it->identity.peer) {
                log_membership(*it, "Disconnected");
                broadcast(*it, relay::Type::left, 0, {});
            }
            it = clients_.erase(it);
        }
        return true;
    }
private:
    static void log_membership(const Client& client, const char* event) {
        const auto& id = client.identity;
        std::printf("%s %s #%u (game %08x, protocol %u, room %u)\n",
                    event, client.followed ? "loopback" : "player", id.peer,
                    id.game, id.protocol, id.room);
        std::fflush(stdout);
    }

    void accept_client() {
        const auto socket = accept(listener_.value, nullptr, nullptr);
        if (socket == invalid_socket) return;
        if (clients_.size() >= max_connections || !nonblocking(socket)) {
            close_socket(socket);
            return;
        }
        const int enabled = 1;
        setsockopt(socket, IPPROTO_TCP, TCP_NODELAY,
                   reinterpret_cast<const char*>(&enabled), sizeof(enabled));
        setsockopt(socket, SOL_SOCKET, SO_KEEPALIVE,
                   reinterpret_cast<const char*>(&enabled), sizeof(enabled));
        clients_.emplace_back().socket.value = socket;
    }
    static std::shared_ptr<const Bytes> pack(relay::Header header, std::span<const uint8_t> payload) {
        auto bytes = std::make_shared<Bytes>(header_size + payload.size());
        header.size = static_cast<uint32_t>(payload.size());
        const auto wire = relay::encode(header);
        std::copy(wire.begin(), wire.end(), bytes->begin());
        std::copy(payload.begin(), payload.end(), bytes->begin() + header_size);
        return bytes;
    }
    static void queue(Client& client, const std::shared_ptr<const Bytes>& message,
                      uint32_t peer = 0, uint32_t kind = 0) {
        if (client.closing) return;
        if (kind) {
            // An unsent snapshot is superseded by the next one from the same lane.
            // Keep the partially sent frame and preserve ordering with control packets.
            auto first = client.output.begin();
            if (client.offset) ++first;
            const auto stale = std::find_if(first, client.output.end(), [&](const Client::Packet& packet) {
                return packet.peer == peer && packet.kind == kind;
            });
            if (stale != client.output.end()) {
                client.queued -= stale->bytes->size();
                client.output.erase(stale);
            }
        }
        if (client.queued + message->size() > max_queue) {
            client.closing = true;
            return;
        }
        client.queued += message->size();
        client.output.push_back({message, peer, kind});
    }
    void broadcast(const Client& source, relay::Type type, uint32_t kind,
                   std::span<const uint8_t> payload) {
        auto header = source.identity;
        header.type = type;
        header.kind = kind;
        auto packet = pack(header, payload);
        const uint32_t lane_kind = relay::plain_kind(kind);
        const bool snapshot = type == relay::Type::data && (lane_kind >> 24) < 16;
        for (auto& client : clients_)
            if (&client != &source && client.identity.peer && relay::same_room(client.identity, header) &&
                (type != relay::Type::data || !client.followed || client.followed == source.identity.peer))
                queue(client, packet, header.peer, snapshot ? lane_kind : 0);
    }
    bool handle(Client& client, relay::Header header, std::span<const uint8_t> payload) {
        if (client.identity.peer) {
            if (header.peer || header.type != relay::Type::data || !header.kind || payload.empty() ||
                !relay::same_room(client.identity, header)) return false;
            if (client.followed && header.kind != relay::profile_kind &&
                relay::plain_kind(header.kind) != relay::loopback_kind) return false;
            if (header.kind == relay::source_kind) {
                if (!client.followed && payload.size() <= relay::max_source_name)
                    client.game_title.assign(reinterpret_cast<const char*>(payload.data()), payload.size());
                return true;
            }
            if (header.kind == relay::profile_kind && payload.size() <= relay::max_source_name)
                client.name.assign(reinterpret_cast<const char*>(payload.data()), payload.size());
            broadcast(client, relay::Type::data, header.kind, payload);
            return true;
        }
        if (header.kind || !payload.empty()) return false;
        if (header.type == relay::Type::discover && !header.peer) {
            const auto now = Clock::now();
            if (now - client.last_catalogue < std::chrono::milliseconds(250)) return false;
            client.activity = client.last_catalogue = now;
            for (const auto& other : clients_) {
                if (!other.identity.peer || other.closing || other.followed || other.game_title.empty() ||
                    other.identity.room != header.room) continue;
                auto source = other.identity;
                source.type = relay::Type::source;
                auto label = other.name;
                label.push_back('\0');
                label += other.game_title;
                queue(client, pack(source, {reinterpret_cast<const uint8_t*>(label.data()), label.size()}));
            }
            header.type = relay::Type::catalogue_end;
            queue(client, pack(header, {}));
            return true;
        }
        if (header.type == relay::Type::follow && header.peer && client.last_catalogue != Clock::time_point{}) {
            const auto source = std::find_if(clients_.begin(), clients_.end(), [&](const Client& other) {
                return other.identity.peer == header.peer && other.identity.room == header.room &&
                    !other.closing && !other.followed && !other.game_title.empty();
            });
            if (source == clients_.end()) return false;
            client.followed = header.peer;
            header = source->identity;
            header.peer = 0;
        } else if (header.type != relay::Type::hello || header.peer) return false;
        unsigned members = 0;
        for (const auto& other : clients_)
            if (other.identity.peer && !other.closing && relay::same_room(other.identity, header))
                ++members;
        if (members >= relay::max_members) return false;
        if (++peer_ == 0) ++peer_;
        header.peer = peer_;
        client.identity = header;
        log_membership(client, "Connected");
        header.type = relay::Type::welcome;
        queue(client, pack(header, {}));
        for (const auto& other : clients_) {
            if (&other == &client || !other.identity.peer || other.closing ||
                !relay::same_room(other.identity, header)) continue;
            auto arrived = other.identity;
            arrived.type = relay::Type::arrived;
            queue(client, pack(arrived, {}));
        }
        broadcast(client, relay::Type::arrived, 0, {});
        return true;
    }
    void read(Client& client) {
        uint8_t buffer[32768];
        const int size = recv(client.socket.value, reinterpret_cast<char*>(buffer), sizeof(buffer), 0);
        if (size <= 0) { if (!size || !wait_again()) client.closing = true; return; }
        client.input.insert(client.input.end(), buffer, buffer + size);
        size_t offset = 0;
        while (client.input.size() - offset >= header_size) {
            const auto input = std::span(client.input).subspan(offset);
            relay::Header header;
            if (!relay::decode(input, header)) { client.closing = true; break; }
            if (input.size() < header_size + header.size) break;
            if (!handle(client, header, input.subspan(header_size, header.size))) {
                client.closing = true;
                break;
            }
            offset += header_size + header.size;
        }
        if (offset) client.input.erase(client.input.begin(), client.input.begin() + offset);
    }
    static void write(Client& client) {
        if (client.output.empty()) return;
        const auto& bytes = *client.output.front().bytes;
        const int count = send(client.socket.value, reinterpret_cast<const char*>(bytes.data() + client.offset),
                               static_cast<int>(bytes.size() - client.offset), send_flags);
        if (count <= 0) { if (!count || !wait_again()) client.closing = true; return; }
        client.offset += count;
        client.queued -= count;
        if (client.offset == bytes.size()) { client.offset = 0; client.output.pop_front(); }
    }
    Socket listener_;
    std::list<Client> clients_;
    uint32_t peer_ = 0;
};
}

int main(int argc, char** argv) {
    const char* bind_address = "0.0.0.0";
    unsigned port = 8000;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--bind" && i + 1 < argc) bind_address = argv[++i];
        else if (argument == "--port" && i + 1 < argc) {
            const std::string_view text = argv[++i];
            const auto result = std::from_chars(text.data(), text.data() + text.size(), port);
            if (result.ec == std::errc{} && result.ptr == text.data() + text.size() &&
                port && port <= 65535) continue;
            return 2;
        } else {
            std::fprintf(stderr, "Usage: Server.exe [--bind IPv4] [--port 1-65535]\n");
            return 2;
        }
    }
#ifdef _WIN32
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 1;
#endif
    const int result = [&] {
        Server server;
        if (!server.open(bind_address, static_cast<uint16_t>(port))) {
            std::fprintf(stderr, "Unable to listen on %s:%u (socket error %d)\n",
                         bind_address, port, socket_error());
            return 1;
        }
        std::printf("ModRelay listening on %s:%u (TCP)\n", bind_address, port);
        std::fflush(stdout);
        while (server.tick()) {}
        return 1;
    }();
#ifdef _WIN32
    WSACleanup();
#endif
    return result;
}
