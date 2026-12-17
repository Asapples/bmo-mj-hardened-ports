#pragma once
#include <cstdint>
#include "transport.h"

namespace modrelay {
enum class TransportMode { memory = MR_TRANSPORT_MEMORY, network = MR_TRANSPORT_NETWORK };
enum class TransferStatus {
    ok = MR_TRANSFER_OK, unavailable = MR_TRANSFER_UNAVAILABLE,
    invalid_argument = MR_TRANSFER_INVALID_ARGUMENT, pending = MR_TRANSFER_PENDING,
    cancelled = MR_TRANSFER_CANCELLED, disconnected = MR_TRANSFER_DISCONNECTED
};

using Endpoint = mr_endpoint;
inline TransferStatus open_connection_keyboard(Endpoint&) { return TransferStatus::unavailable; }

inline TransferStatus open_connection_keyboard(const mr_transport_driver& driver, Endpoint& endpoint,
                                              const Endpoint* initial = nullptr) {
    return static_cast<TransferStatus>(mr_open_connection_keyboard(&driver, initial, &endpoint));
}
}
