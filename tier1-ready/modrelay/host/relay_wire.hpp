#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <modrelay/relay_protocol.h>

namespace modrelay::relay {
constexpr uint32_t magic = MR_RELAY_MAGIC; // MRL1, network byte order
constexpr uint32_t max_payload = 1024 * 1024;
constexpr unsigned max_members = 4;
constexpr unsigned max_sources = 48;
constexpr unsigned max_source_name = MR_RELAY_SOURCE_TITLE_MAX;
constexpr uint32_t source_kind = MR_RELAY_SOURCE_KIND;
constexpr uint32_t profile_kind = MR_RELAY_PROFILE_KIND;
constexpr uint32_t loopback_kind = 0x00ffffff;
enum class Type : uint32_t { hello = 1, data, welcome, arrived, left, discover, source, catalogue_end, follow };
struct Header {
    Type type{};
    uint32_t game{}, protocol{}, room{}, peer{}, kind{}, size{};
};
using WireHeader = std::array<uint8_t, MR_RELAY_HEADER_SIZE>;

inline WireHeader encode(const Header& header) {
    WireHeader wire{};
    const uint32_t words[]{magic, static_cast<uint32_t>(header.type), header.game,
        header.protocol, header.room, header.peer, header.kind, header.size};
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j)
            wire[4 * i + j] = static_cast<uint8_t>(words[i] >> (24 - 8 * j));
    return wire;
}

inline bool decode(std::span<const uint8_t> wire, Header& header) {
    if (wire.size() < WireHeader{}.size()) return false;
    uint32_t words[8]{};
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j)
            words[i] = (words[i] << 8) | wire[4 * i + j];
    if (words[0] != magic || words[1] < 1 || words[1] > static_cast<uint32_t>(Type::follow) ||
        !words[4] || words[7] > max_payload) return false;
    const auto type = static_cast<Type>(words[1]);
    const bool unbound = type == Type::discover || type == Type::catalogue_end || type == Type::follow;
    if (unbound ? (words[2] || words[3]) : (!words[2] || !words[3])) return false;
    header = {static_cast<Type>(words[1]), words[2], words[3], words[4],
              words[5], words[6], words[7]};
    return true;
}
// Packed and plain snapshots of one lane share the same kind.
inline uint32_t plain_kind(uint32_t kind) {
    return mr_relay_packed(kind) ? kind & ~MR_RELAY_PACKED : kind;
}
inline bool same_room(const Header& first, const Header& second) {
    return first.game == second.game && first.protocol == second.protocol && first.room == second.room;
}
}
