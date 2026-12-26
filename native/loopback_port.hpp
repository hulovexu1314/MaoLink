#pragma once
#include <winsock2.h>
#include <stdexcept>

namespace ml {
// Reserve a local port for the lifetime of the probe. A bind never sends a packet.
class LoopbackPort {
    SOCKET fd = INVALID_SOCKET;
    int bound = 0;

  public:
    LoopbackPort(int type, int port) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data))
            throw std::runtime_error("网络组件初始化失败");
        fd = socket(AF_INET, type, 0);
        BOOL exclusive = TRUE;
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = htons(static_cast<u_short>(port));
        int len = sizeof address;
        if (fd != INVALID_SOCKET &&
            setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&exclusive),
                       sizeof exclusive) == 0 &&
            bind(fd, reinterpret_cast<sockaddr*>(&address), len) == 0 &&
            getsockname(fd, reinterpret_cast<sockaddr*>(&address), &len) == 0)
            bound = ntohs(address.sin_port);
    }
    ~LoopbackPort() {
        if (fd != INVALID_SOCKET)
            closesocket(fd);
        WSACleanup();
    }
    LoopbackPort(const LoopbackPort&) = delete;
    LoopbackPort& operator=(const LoopbackPort&) = delete;
    int port() const { return bound; }
};
} // namespace ml
