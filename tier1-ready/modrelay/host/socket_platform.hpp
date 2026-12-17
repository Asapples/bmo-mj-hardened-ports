#pragma once
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
inline constexpr int SocketSendFlags = 0;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
using BOOL = int;
inline constexpr SOCKET INVALID_SOCKET = -1;
inline constexpr int SOCKET_ERROR = -1, TRUE = 1;
inline constexpr int WSAEWOULDBLOCK = EAGAIN;
inline constexpr int SocketSendFlags = MSG_NOSIGNAL;
struct WSADATA {};
inline int MAKEWORD(int, int) { return 0; }
inline int WSAStartup(int, WSADATA*) { return 0; }
inline void WSACleanup() {}
inline int WSAGetLastError() { return errno == EINPROGRESS || errno == EINTR ? EAGAIN : errno; }
inline int closesocket(int fd) { return close(fd); }
inline int ioctlsocket(int fd, unsigned long request, unsigned long* value) { return ioctl(fd, request, value); }
#endif
