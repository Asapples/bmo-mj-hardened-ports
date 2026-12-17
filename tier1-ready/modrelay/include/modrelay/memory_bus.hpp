#pragma once
#include <cstddef>
#include "memory_bus.h"
#include "transport.hpp"

namespace modrelay {
template<std::uint32_t Capacity> class SharedBus {
    static_assert(Capacity && Capacity <= MR_BUS_LIMIT && Capacity % 4 == 0);
public:
#ifdef MODRELAY_NATIVE_TRANSPORT
    bool bind_transport(mr_transport& session, void* mailboxes, std::size_t size) {
        if (!mr_transport_bind(&session, &storage_.header, mailboxes, size)) return false;
        transport_ = &session;
        return true;
    }
    TransportMode mode() const {
        return transport_ ? static_cast<TransportMode>(transport_->mode) : TransportMode::memory;
    }
    TransferStatus set_mode(TransportMode requested) {
        if (transport_)
            return static_cast<TransferStatus>(mr_transport_set_mode(transport_, static_cast<mr_transport_mode>(requested)));
        return requested == TransportMode::memory ? TransferStatus::ok : TransferStatus::unavailable;
    }
#else
    static constexpr TransportMode mode() { return TransportMode::memory; }
    static constexpr TransferStatus set_mode(TransportMode requested) {
        return requested == mode() ? TransferStatus::ok : TransferStatus::unavailable;
    }
#endif
    bool initialize(const char* mod_id, std::uint32_t protocol,
                    std::uint32_t lane = 0, std::uint32_t aux_mask = 0) {
        return mr_bus_init_channel(&storage_, sizeof(storage_), mod_id, protocol,
                                   Capacity, lane, aux_mask);
    }
    TransferStatus send(std::uint32_t kind, const void* bytes, std::uint32_t size) {
#ifdef MODRELAY_NATIVE_TRANSPORT
        if (transport_)
            return static_cast<TransferStatus>(mr_transport_send(transport_, &storage_.header, kind, bytes, size));
#endif
        return mr_bus_write(&storage_.header, 0, 0, kind, bytes, size)
            ? TransferStatus::ok : TransferStatus::invalid_argument;
    }
    TransferStatus receive(unsigned peer_slot, std::uint32_t after, mr_message& result,
                           void* bytes, std::uint32_t capacity) const {
#ifdef MODRELAY_NATIVE_TRANSPORT
        if (transport_)
            return static_cast<TransferStatus>(mr_transport_receive(transport_, &storage_.header, peer_slot,
                                                                 after, &result, bytes, capacity));
#endif
        if (peer_slot >= MR_BUS_PEERS) return TransferStatus::invalid_argument;
        return mr_bus_read(&storage_.header, peer_slot + 1, after, &result, bytes, capacity)
            ? TransferStatus::ok : TransferStatus::unavailable;
    }
private:
    struct alignas(64) Storage {
        mr_memory_bus header;
        std::uint8_t mailboxes[MR_BUS_BYTES(Capacity) - sizeof(mr_memory_bus)];
    } storage_{};
#ifdef MODRELAY_NATIVE_TRANSPORT
    mr_transport* transport_{};
#endif
};
}
