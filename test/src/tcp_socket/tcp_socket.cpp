#include "tcp_socket.h"
#include <cstring>

TcpSocket::TcpSocket(TcpSocket&& other) noexcept
    : sock_(other.sock_)
{
    other.sock_ = INVALID_SOCKET;
}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept
{
    if (this != &other)
    {
        close();
        sock_ = other.sock_;
        other.sock_ = INVALID_SOCKET;
    }
    return *this;
}

TcpSocket::~TcpSocket()
{
    close();
}

void TcpSocket::initWsa()
{
    WSADATA wsaData{};
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        throw std::runtime_error("WSAStartup failed");
    }
}

void TcpSocket::cleanupWsa()
{
    WSACleanup();
}

void TcpSocket::create()
{
    if (sock_ != INVALID_SOCKET)
    {
        throw std::runtime_error("socket already created");
    }
    sock_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock_ == INVALID_SOCKET)
    {
        throw std::runtime_error("socket create failed, err: " + std::to_string(WSAGetLastError()));
    }
}

void TcpSocket::connect(std::string_view host, uint16_t port)
{
    if (sock_ == INVALID_SOCKET)
    {
        create();
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;

    addrinfo* result = nullptr;
    // string_view 不保证以 '\0' 结尾，先拷贝成 string 再取 c_str()
    std::string hostStr(host);
    std::string portStr = std::to_string(port);
    int ret = getaddrinfo(hostStr.c_str(), portStr.c_str(), &hints, &result);
    if (ret != 0)
    {
        throw std::runtime_error("getaddrinfo failed: " + std::to_string(ret));
    }

    bool ok = false;
    for (addrinfo* ptr = result; ptr != nullptr; ptr = ptr->ai_next)
    {
        if (::connect(sock_, ptr->ai_addr, static_cast<int>(ptr->ai_addrlen)) == 0)
        {
            ok = true;
            break;
        }
    }
    freeaddrinfo(result);

    if (!ok)
    {
        throw std::runtime_error("connect failed, err: " + std::to_string(WSAGetLastError()));
    }
}

int TcpSocket::send(const void* data, int len)
{
    if (sock_ == INVALID_SOCKET)
    {
        throw std::runtime_error("invalid socket");
    }
    int sent = ::send(sock_, static_cast<const char*>(data), len, 0);
    if (sent == SOCKET_ERROR)
    {
        throw std::runtime_error("send error: " + std::to_string(WSAGetLastError()));
    }
    return sent;
}

int TcpSocket::send(std::string_view buf)
{
    return send(buf.data(), static_cast<int>(buf.size()));
}

int TcpSocket::recv(void* buffer, int bufLen)
{
    if (sock_ == INVALID_SOCKET)
    {
        throw std::runtime_error("invalid socket");
    }
    int r = ::recv(sock_, static_cast<char*>(buffer), bufLen, 0);
    if (r == SOCKET_ERROR)
    {
        throw std::runtime_error("recv error: " + std::to_string(WSAGetLastError()));
    }
    return r;
}

void TcpSocket::close() noexcept
{
    if (sock_ != INVALID_SOCKET)
    {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }
}

bool TcpSocket::isValid() const noexcept
{
    return sock_ != INVALID_SOCKET;
}

SOCKET TcpSocket::nativeHandle() const noexcept
{
    return sock_;
}
