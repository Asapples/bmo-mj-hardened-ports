#include <modrelay/link.h>

enum { LinkIdle, LinkConnect, LinkDisconnect };
// What the keyboard is asked for: an address to connect to, or a new address only.
enum { KeyboardConnect = 1, KeyboardAddress = 2 };

static uint32_t take(uint32_t* address) {
#if defined(_MSC_VER)
    return (uint32_t)_InterlockedExchange((volatile long*)address, LinkIdle);
#else
    return __atomic_exchange_n(address, LinkIdle, __ATOMIC_ACQ_REL);
#endif
}

void mr_link_init(mr_link* link, mr_transport* transport, const mr_config_slot* session,
                  const mr_memory_bus* keepalive) {
    uint8_t* bytes = (uint8_t*)link;
    for (size_t i = 0; i < sizeof(*link); ++i) bytes[i] = 0;
    link->transport = transport;
    link->session = session;
    link->keepalive = keepalive;
    link->endpoint = (mr_endpoint){{127, 0, 0, 1}, 8000};
    link->room = 1;
}

bool mr_link_hub_session(const mr_link* link) {
    return mr_config_session(link->session) != 0;
}

bool mr_link_open(const mr_link* link) {
    return link->transport && (link->transport->opened || link->transport->retry_pending);
}

bool mr_link_connected(const mr_link* link) {
    return link->transport && link->transport->mode == MR_TRANSPORT_NETWORK;
}

void mr_link_toggle(mr_link* link) {
    if (!link->transport) return;
    // Only a connected link disconnects. An attempt still under way, or a
    // reconnection waiting after a loss, gives way to a new address at once.
    if (mr_link_open(link)) mr_config_store(&link->request, LinkDisconnect);
    if (!mr_link_connected(link) && !mr_link_hub_session(link))
        mr_config_store(&link->keyboard_requested, KeyboardConnect);
}

void mr_link_edit_address(mr_link* link) {
    if (!link->transport || mr_link_open(link) || mr_link_hub_session(link)) return;
    mr_config_store(&link->keyboard_requested, KeyboardAddress);
}

void mr_link_frame(mr_link* link) {
    mr_config_store(&link->frames, link->frames + 1);
}

bool mr_link_keyboard_due(const mr_link* link) {
    return mr_config_load(&link->keyboard_requested) != 0;
}

mr_transfer_status mr_link_keyboard(mr_link* link) {
    const uint32_t wanted = take(&link->keyboard_requested);
    if (mr_link_hub_session(link)) return MR_TRANSFER_CANCELLED;
    mr_endpoint entered;
    const mr_transfer_status status = mr_open_connection_keyboard(&link->transport->driver, &link->endpoint, &entered);
    if (status == MR_TRANSFER_OK) {
        link->endpoint = entered;
        if (wanted != KeyboardAddress) mr_config_store(&link->request, LinkConnect);
    }
    return status;
}

bool mr_link_poll(mr_link* link) {
    mr_transport* transport = link->transport;
    if (mr_config_load(&link->exit_request)) {
        mr_transport_set_mode(transport, MR_TRANSPORT_MEMORY);
        mr_config_store(&link->exited, 1);
        return false;
    }
    const uint32_t request = take(&link->request);
    if (request == LinkConnect) {
        // The keyboard may have replaced the request that closed the last attempt.
        if (mr_link_open(link)) mr_transport_set_mode(transport, MR_TRANSPORT_MEMORY);
        link->connect_status = mr_transport_connect(transport, &link->endpoint, link->room);
        /* Another thread reads connect_status once it sees the new count. */
        mr_config_store(&link->connect_attempts, link->connect_attempts + 1);
    }
    if (mr_link_open(link) && (request == LinkDisconnect || mr_link_hub_session(link)))
        mr_transport_set_mode(transport, MR_TRANSPORT_MEMORY);
    // Peers drop a player whose pose stops arriving. A suspended game
    // publishes nothing, so repeat its last pose several times a second.
    if (link->keepalive) {
        const uint32_t activity = link->activity ? *link->activity : mr_config_load(&link->frames);
        if (activity != link->seen_activity) {
            link->seen_activity = activity;
            link->idle_polls = 0;
        } else if (++link->idle_polls >= MR_LINK_SUSPENDED_POLLS) {
            link->idle_polls = 0;
            mr_transport_refresh(transport, link->keepalive);
        }
    }
    if (mr_link_open(link)) mr_transport_poll(transport);
    return true;
}

void mr_link_request_exit(mr_link* link) {
    mr_config_store(&link->exit_request, 1);
}

bool mr_link_exited(const mr_link* link) {
    return mr_config_load(&link->exited) != 0;
}
