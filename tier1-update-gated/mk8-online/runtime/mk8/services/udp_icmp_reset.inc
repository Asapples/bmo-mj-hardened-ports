// Winsock reports ICMP errors on unconnected UDP sockets, which the console's socket service never does.
// PIA lowers IP_TTL on its NAT probes. ICMP "time exceeded" then surfaces as WSAENETRESET and "port
// unreachable" as WSAECONNRESET on the next recvfrom. The game treats that as a broken matchmaking socket
// and stops with error 2618-0006 (#252, #271, #303). Turn both reports off and drop any that still arrive.
#include <stdatomic.h>
#ifdef _WIN32
#ifndef IOC_VENDOR
#define IOC_VENDOR 0x18000000
#endif
#ifndef _WSAIOW
#define _WSAIOW(x, y) (IOC_IN | (x) | (y))
#endif
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#ifndef SIO_UDP_NETRESET
#define SIO_UDP_NETRESET _WSAIOW(IOC_VENDOR, 15)
#endif
#endif

static void mk8_udp_ignore_icmp(hsock_t h) {
#ifdef _WIN32
    BOOL off = FALSE;
    DWORD unused = 0;
    WSAIoctl(h, SIO_UDP_CONNRESET, &off, sizeof off, NULL, 0, &unused, NULL, NULL);
    WSAIoctl(h, SIO_UDP_NETRESET, &off, sizeof off, NULL, 0, &unused, NULL, NULL);
#else
    (void)h;
#endif
}

static bool mk8_udp_icmp_error(int host_errno) {
#ifdef _WIN32
    return host_errno == WSAENETRESET || host_errno == WSAECONNRESET;
#else
    (void)host_errno;
    return false;
#endif
}
