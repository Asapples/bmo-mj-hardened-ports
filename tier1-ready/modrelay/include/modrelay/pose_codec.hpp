#pragma once

// Wire format of a pose: its header up to the first part, then each active
// part as the game transfers it. Values are native little-endian words.
// The game describes its format with a codec:
//   template<bool Write, class Model> static bool model(ByteBuffer<Write>&, Model&);
//   static bool valid(const Pose&);
// Pose needs part_count, seq (nonzero, even when complete) and a parts array.
#include "byte_buffer.hpp"
#include <cstddef>
#include <type_traits>

namespace modrelay::pose_codec {

template<class Codec, bool Write, class Pose>
bool transfer_pose(ByteBuffer<Write>& wire, Pose& pose) {
    using Plain = std::remove_const_t<Pose>;
    constexpr size_t capacity = sizeof(pose.parts) / sizeof(pose.parts[0]);
    auto* prefix = reinterpret_cast<typename ByteBuffer<Write>::ValueByte*>(&pose);
    if (!wire.transfer(prefix, offsetof(Plain, parts)) ||
        pose.part_count > capacity || !pose.seq || (pose.seq & 1)) return false;
    for (unsigned i = 0; i < pose.part_count; ++i)
        if (!Codec::model(wire, pose.parts[i])) return false;
    return true;
}

template<class Codec, class Pose>
size_t encode(uint8_t* bytes, size_t capacity, const Pose& pose) {
    if (!Codec::valid(pose)) return 0;
    ByteBuffer<true> wire(bytes, capacity);
    return transfer_pose<Codec>(wire, pose) ? wire.size() : 0;
}

template<class Codec, class Pose>
bool decode(const uint8_t* bytes, size_t size, Pose& pose) {
    ByteBuffer<false> wire(bytes, size);
    return transfer_pose<Codec>(wire, pose) && wire.size() == size && Codec::valid(pose);
}

}
