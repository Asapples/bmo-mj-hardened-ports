#include "../system/sdk_symbol.hpp"
#include <modrelay/native.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <switch/arm/counter.h>

namespace {
using modrelay::switch_native::sdk_symbol;

bool accept_endpoint(void* endpoint, const char* text) {
    return mr_parse_endpoint(text, static_cast<mr_endpoint*>(endpoint));
}

// The server address, typed on the system keyboard.
mr_transfer_status open_keyboard(void*, const char* initial, mr_endpoint* result) {
    char text[MR_ENDPOINT_TEXT_SIZE];
    const mr_text_prompt prompt{"ModRelay - Adresse du serveur", "IPv4:port (ex. 192.168.1.10:8000)",
                                "Adresse IPv4 ou port invalide", initial, MR_ENDPOINT_TEXT_SIZE - 1,
                                accept_endpoint, result};
    return mr_switch_text_keyboard(&prompt, text, sizeof(text));
}

struct SocketApi {
    bool (*initialized)() = sdk_symbol<decltype(initialized)>("_ZN2nn6socket13IsInitializedEv");
    uint32_t (*initialize)(void*, size_t, size_t, int) =
        sdk_symbol<decltype(initialize)>("_ZN2nn6socket10InitializeEPvmmi");
    int (*socket)(int, int, int) = sdk_symbol<decltype(socket)>("_ZN2nn6socket6SocketEiii");
    int (*connect)(int, const sockaddr*, socklen_t) =
        sdk_symbol<decltype(connect)>("_ZN2nn6socket7ConnectEiPK8sockaddrj");
    int (*fcntl)(int, int, ...) = sdk_symbol<decltype(fcntl)>("_ZN2nn6socket5FcntlEiiz");
    int (*close)(int) = sdk_symbol<decltype(close)>("_ZN2nn6socket5CloseEi");
    int (*error)() = sdk_symbol<decltype(error)>("_ZN2nn6socket12GetLastErrnoEv");
    ssize_t (*send)(int, const void*, size_t, int) = sdk_symbol<decltype(send)>("_ZN2nn6socket4SendEiPKvmi");
    ssize_t (*recv)(int, void*, size_t, int) = sdk_symbol<decltype(recv)>("_ZN2nn6socket4RecvEiPvmi");

    bool available() const {
        return initialized && initialize && socket && connect && fcntl && close && error && send && recv;
    }
};

// The SDK retains this workspace for the lifetime of its socket subsystem.
alignas(0x1000) unsigned char socketMemory[0x100000];
constexpr size_t allocatorSize = 0x20000;
constexpr int socketConcurrency = 4;
// The integer Fcntl overload uses the Horizon BSD flags and error numbers.
constexpr int nonblocking = 0x800;
constexpr int interrupted = 4, wouldBlock = 11, notConnected = 107, inProgress = 115;
int socketFd = -1;
bool connecting = false;
uint32_t networkError = 0;
// Lazy resolution on the game thread without a C++ local-static guard.
constinit SocketApi sockets{nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};

void close_socket(void*) {
    if (socketFd < 0) return;
    sockets.close(socketFd);
    socketFd = -1;
    connecting = false;
}

bool open_socket(void* context, const mr_endpoint* endpoint) {
    networkError = 0;
    if (socketFd >= 0) return false;
    if (!sockets.available()) sockets = SocketApi{};
    if (!sockets.available()) {
        networkError = 0x40000001;
        return false;
    }
    // The game SDK owns the service manager and may already own the socket subsystem.
    if (!sockets.initialized()) {
        const uint32_t result = sockets.initialize(socketMemory, sizeof(socketMemory),
                                                   allocatorSize, socketConcurrency);
        if (result) {
            networkError = 0x40000000 | result;
            return false;
        }
    }
    socketFd = sockets.socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (socketFd < 0) {
        networkError = 0x50000000 | static_cast<uint32_t>(sockets.error());
        return false;
    }
    if (sockets.fcntl(socketFd, F_SETFL, nonblocking) < 0) {
        networkError = 0x60000000 | static_cast<uint32_t>(sockets.error());
        close_socket(context);
        return false;
    }
    sockaddr_in address{};
    address.sin_len = sizeof(address);
    address.sin_family = AF_INET;
    address.sin_port = __builtin_bswap16(endpoint->port);
    std::memcpy(&address.sin_addr, endpoint->address, sizeof(endpoint->address));
    if (sockets.connect(socketFd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
        return true;
    const int error = sockets.error();
    if (error == inProgress || error == wouldBlock || error == interrupted) {
        connecting = true;
        return true;
    }
    networkError = 0x70000000 | static_cast<uint32_t>(error);
    close_socket(context);
    return false;
}

int transfer_result(ssize_t result) {
    if (result > 0) {
        connecting = false;
        return static_cast<int>(result);
    }
    if (result < 0) {
        const int error = sockets.error();
        if (error == wouldBlock || error == interrupted ||
            (connecting && (error == notConnected || error == inProgress)))
            return MR_IO_AGAIN;
        networkError = 0x80000000 | static_cast<uint32_t>(error);
    }
    return MR_IO_FAILED;
}

// Below 0x8000: Ryujinx reads the size of a receive-list buffer as a signed
// 16-bit value, and a 0x8000-byte recv fails inside the emulator.
constexpr unsigned maxRead = 0x7000;

int read_socket(void*, void* data, unsigned size) {
    return transfer_result(sockets.recv(socketFd, data, size > maxRead ? maxRead : size, 0));
}

int write_socket(void*, const void* data, unsigned size) {
    return transfer_result(sockets.send(socketFd, data, size > 0x8000 ? 0x8000 : size, 0));
}

uint32_t clock_ms(void*) {
    return static_cast<uint32_t>(armTicksToNs(armGetSystemTick()) / 1000000);
}
}

extern "C" uint32_t mr_switch_network_error() {
    return networkError;
}

extern "C" mr_transport_driver mr_switch_transport_driver() {
    return {nullptr, open_keyboard, open_socket, close_socket, read_socket, write_socket, clock_ms, true};
}
