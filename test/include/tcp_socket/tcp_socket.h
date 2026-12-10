#ifndef TCP_SOCKET_H
#define TCP_SOCKET_H

#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <cstdint>

#pragma comment(lib, "ws2_32.lib")

class TcpSocket
{
public:
    TcpSocket() = default;

    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;

    ~TcpSocket();

    static void initWsa();
    static void cleanupWsa();

    void create();
    void connect(std::string_view host, uint16_t port);

private:
    int send(const void* data, int len);
    
public:
    int send(std::string_view buf);

    int recv(void* buffer, int bufLen);

    void close() noexcept;
    [[nodiscard]] bool isValid() const noexcept;
    [[nodiscard]] SOCKET nativeHandle() const noexcept;

private:
    SOCKET sock_ = INVALID_SOCKET;
};

#endif
