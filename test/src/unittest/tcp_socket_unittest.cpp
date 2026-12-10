// tcp_socket_unittest.cpp
//
// TcpSocket 的单元测试，目标是覆盖 tcp_socket.cpp 里全部可执行代码。
//
// 分两层：
//   1) 状态机 / 生命周期 / 错误分支：不依赖真实网络，毫秒级
//   2) 127.0.0.1 回环集成：connect / send / recv 的成功与失败路径
//
// 注意：winsock2.h 必须先于 windows.h，所以 tcp_socket.h 放在最前面。

#include "tcp_socket.h"

#include <gtest/gtest.h>

#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

namespace {

// ---------------- WSA 进程级初始化：整个进程只做一次 ----------------
class WsaEnvironment : public ::testing::Environment
{
public:
    void SetUp() override { TcpSocket::initWsa(); }
    void TearDown() override { TcpSocket::cleanupWsa(); }
};

// 静态注册，在 main() 的 RUN_ALL_TESTS() 之前生效，
// 保证 cleanupWsa 一定发生在所有测试和后台线程结束之后。
::testing::Environment* const g_wsa_env =
    ::testing::AddGlobalTestEnvironment(new WsaEnvironment());

// ---------------- 回环服务器 ----------------
enum class ServerMode
{
    Echo,         // 收到什么回什么，直到对端关闭
    GracefulClose, // accept 后正常关闭，客户端 recv 得到 0
    Abort          // accept 后用 SO_LINGER=0 关闭，发 RST，客户端 recv/send 报错
};

// 绑定 127.0.0.1 的临时端口（端口填 0 交给系统分配），
// 后台线程 accept 一个连接后按模式处理，避免写死端口造成偶发冲突。
class LoopbackServer
{
public:
    explicit LoopbackServer(ServerMode mode = ServerMode::Echo)
        : mode_(mode)
    {
        listen_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        EXPECT_NE(listen_, INVALID_SOCKET);

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        EXPECT_EQ(::bind(listen_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)), 0);
        EXPECT_EQ(::listen(listen_, SOMAXCONN), 0);

        int addrLen = sizeof(addr);
        EXPECT_EQ(::getsockname(listen_, reinterpret_cast<sockaddr*>(&addr), &addrLen), 0);
        port_ = ::ntohs(addr.sin_port);

        thread_ = std::thread([this] { serve(); });
    }

    ~LoopbackServer()
    {
        stop_ = true;
        if (thread_.joinable())
        {
            thread_.join();
        }
        if (listen_ != INVALID_SOCKET)
        {
            ::closesocket(listen_);
            listen_ = INVALID_SOCKET;
        }
    }

    uint16_t port() const { return port_; }

private:
    void serve()
    {
        // select 带超时轮询：没有客户端时也能按时退出，不会卡住 join。
        while (!stop_)
        {
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(listen_, &readSet);
            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 50 * 1000;
            if (::select(0, &readSet, nullptr, nullptr, &tv) <= 0)
            {
                continue;
            }

            SOCKET client = ::accept(listen_, nullptr, nullptr);
            if (client == INVALID_SOCKET)
            {
                return;
            }

            if (mode_ == ServerMode::GracefulClose)
            {
                ::closesocket(client);
                return;
            }

            if (mode_ == ServerMode::Abort)
            {
                linger lin{};
                lin.l_onoff = 1;
                lin.l_linger = 0; // 关闭时直接发 RST
                ::setsockopt(client, SOL_SOCKET, SO_LINGER,
                             reinterpret_cast<const char*>(&lin), sizeof(lin));
                ::closesocket(client);
                return;
            }

            char buf[4096];
            int n = 0;
            while (!stop_ && (n = ::recv(client, buf, sizeof(buf), 0)) > 0)
            {
                int offset = 0;
                while (offset < n)
                {
                    int sent = ::send(client, buf + offset, n - offset, 0);
                    if (sent <= 0)
                    {
                        break;
                    }
                    offset += sent;
                }
            }
            ::closesocket(client);
            return; // 只服务一个连接
        }
    }

    ServerMode mode_;
    SOCKET listen_ = INVALID_SOCKET;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

// 找一个"确定没人监听"的本机端口：先占位拿到端口号，再立刻关掉。
uint16_t pickClosedPort()
{
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    ::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    int addrLen = sizeof(addr);
    ::getsockname(s, reinterpret_cast<sockaddr*>(&addr), &addrLen);
    uint16_t port = ::ntohs(addr.sin_port);
    ::closesocket(s);
    return port;
}

// 给客户端设收发超时，任何一步卡住都会在限定时间内以错误返回，测试不会挂死。
// Windows 上 SO_RCVTIMEO / SO_SNDTIMEO 收 DWORD 毫秒数（Linux 是 timeval）。
void setIoTimeout(SOCKET s, int ms)
{
    DWORD timeout = static_cast<DWORD>(ms);
    ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<const char*>(&timeout), sizeof(timeout));
    ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO,
                 reinterpret_cast<const char*>(&timeout), sizeof(timeout));
}

// 循环 recv 直到收满 n 字节（单次 recv 不保证全量）。
void recvExactly(TcpSocket& sock, size_t n, std::string& out)
{
    out.assign(n, '\0');
    size_t got = 0;
    while (got < n)
    {
        int r = sock.recv(&out[got], static_cast<int>(n - got));
        ASSERT_GT(r, 0);
        got += static_cast<size_t>(r);
    }
}

// ==================== 第一层：状态机 / 生命周期 / 错误分支 ====================

TEST(TcpSocketStateTest, DefaultConstructedIsInvalid)
{
    TcpSocket sock;
    EXPECT_FALSE(sock.isValid());
    EXPECT_EQ(sock.nativeHandle(), INVALID_SOCKET);
}

TEST(TcpSocketStateTest, SendOnInvalidSocketThrows)
{
    TcpSocket sock;
    EXPECT_THROW(sock.send(std::string_view("x")), std::runtime_error);
}

TEST(TcpSocketStateTest, RecvOnInvalidSocketThrows)
{
    TcpSocket sock;
    char buf[8]{};
    EXPECT_THROW(sock.recv(buf, sizeof(buf)), std::runtime_error);
}

TEST(TcpSocketStateTest, CloseOnInvalidSocketIsNoop)
{
    TcpSocket sock;
    sock.close();
    sock.close();
    EXPECT_FALSE(sock.isValid());
}

TEST(TcpSocketStateTest, CreateAcquiresHandle)
{
    TcpSocket sock;
    sock.create();
    EXPECT_TRUE(sock.isValid());
    EXPECT_NE(sock.nativeHandle(), INVALID_SOCKET);
}

TEST(TcpSocketStateTest, CreateTwiceThrows)
{
    TcpSocket sock;
    sock.create();
    EXPECT_THROW(sock.create(), std::runtime_error);
    EXPECT_TRUE(sock.isValid()); // 抛异常不应破坏已创建的句柄
}

TEST(TcpSocketStateTest, CloseTwiceOnValidSocketIsNoop)
{
    TcpSocket sock;
    sock.create();
    sock.close();
    EXPECT_FALSE(sock.isValid());
    EXPECT_EQ(sock.nativeHandle(), INVALID_SOCKET);

    sock.close(); // 第二次 close 走 isValid==false 分支
    EXPECT_FALSE(sock.isValid());
}

TEST(TcpSocketStateTest, MoveConstructTransfersOwnership)
{
    TcpSocket a;
    a.create();
    SOCKET handle = a.nativeHandle();

    TcpSocket b(std::move(a));

    EXPECT_EQ(b.nativeHandle(), handle);
    EXPECT_TRUE(b.isValid());
    EXPECT_FALSE(a.isValid()); // 源对象被置空，析构不会重复关闭
}

TEST(TcpSocketStateTest, MoveAssignClosesPreviousSocket)
{
    TcpSocket a;
    a.create();
    TcpSocket b;
    b.create();
    SOCKET handleA = a.nativeHandle();

    b = std::move(a); // b 原有的 socket 应先被 close

    EXPECT_EQ(b.nativeHandle(), handleA);
    EXPECT_FALSE(a.isValid());
}

TEST(TcpSocketStateTest, MoveAssignToSelfIsNoop)
{
    TcpSocket sock;
    sock.create();
    SOCKET handle = sock.nativeHandle();

    TcpSocket& alias = sock;
    sock = std::move(alias); // this == &other 分支，应原样保留

    EXPECT_TRUE(sock.isValid());
    EXPECT_EQ(sock.nativeHandle(), handle);
}

TEST(TcpSocketStateTest, ConnectToUnresolvableHostThrows)
{
    TcpSocket sock;
    // .invalid 是保留域名，getaddrinfo 必定失败，覆盖 getaddrinfo 错误分支
    EXPECT_THROW(sock.connect("no-such-host.invalid", 80), std::runtime_error);
}

TEST(TcpSocketStateTest, ConnectToClosedPortThrows)
{
    TcpSocket sock;
    // 只测本机回环上的已关闭端口；外网/不可达地址会因 SYN 重试卡十几秒
    EXPECT_THROW(sock.connect("127.0.0.1", pickClosedPort()), std::runtime_error);
    // connect 失败后 sock_ 仍是已创建的 socket，不处于 INVALID_SOCKET
    EXPECT_TRUE(sock.isValid());
}

TEST(TcpSocketStateTest, ConnectAcceptsNonTerminatedStringView)
{
    LoopbackServer server;
    std::string text = "127.0.0.1--should-not-be-read";
    std::string_view host(text.data(), 9); // 只取 "127.0.0.1"，后面没有 '\0'

    TcpSocket sock;
    ASSERT_NO_THROW(sock.connect(host, server.port()));
    EXPECT_TRUE(sock.isValid());
}

// ==================== 第二层：127.0.0.1 回环集成 ====================

class TcpSocketTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        server_ = std::make_unique<LoopbackServer>();
    }

    uint16_t port() const { return server_->port(); }

    TcpSocket connectToServer()
    {
        TcpSocket sock;
        sock.connect("127.0.0.1", port());
        setIoTimeout(sock.nativeHandle(), 2000);
        return sock;
    }

    std::unique_ptr<LoopbackServer> server_;
};

TEST_F(TcpSocketTest, ConnectOnFreshSocketCreatesImplicitly)
{
    TcpSocket sock;
    EXPECT_FALSE(sock.isValid());

    sock.connect("127.0.0.1", port()); // 未 create，connect 内部应自动 create
    EXPECT_TRUE(sock.isValid());
    EXPECT_NE(sock.nativeHandle(), INVALID_SOCKET);
}

TEST_F(TcpSocketTest, ConnectAfterExplicitCreateSucceeds)
{
    TcpSocket sock;
    sock.create(); // 已创建，connect 内部的 create 分支应跳过
    EXPECT_NO_THROW(sock.connect("127.0.0.1", port()));
    EXPECT_TRUE(sock.isValid());
}

TEST_F(TcpSocketTest, SendAndRecvRoundTrip)
{
    TcpSocket sock = connectToServer();
    ASSERT_TRUE(sock.isValid());

    const std::string payload = "hello tcp_socket";
    EXPECT_EQ(sock.send(payload), static_cast<int>(payload.size()));

    std::string got;
    recvExactly(sock, payload.size(), got);
    EXPECT_EQ(got, payload);
}

TEST_F(TcpSocketTest, SendStringViewSendsOnlyViewRange)
{
    TcpSocket sock = connectToServer();

    const std::string text = "view-overload";
    std::string_view view(text.data(), 4); // 只发 "view"
    EXPECT_EQ(sock.send(view), 4);

    std::string got;
    recvExactly(sock, 4, got);
    EXPECT_EQ(got, "view");
}

TEST_F(TcpSocketTest, SendEmptyBufferReturnsZero)
{
    TcpSocket sock = connectToServer();
    EXPECT_EQ(sock.send(std::string_view()), 0);
}

TEST_F(TcpSocketTest, LargePayloadIsEchoedCompletely)
{
    TcpSocket sock = connectToServer();

    std::string payload(256 * 1024, 'a');
    for (size_t i = 0; i < payload.size(); ++i)
    {
        payload[i] = static_cast<char>('a' + i % 26);
    }

    // send 可能只发出一部分，必须循环发完
    size_t sent = 0;
    while (sent < payload.size())
    {
        int n = sock.send(std::string_view(payload).substr(sent));
        ASSERT_GT(n, 0);
        sent += static_cast<size_t>(n);
    }

    std::string got;
    recvExactly(sock, payload.size(), got);
    EXPECT_EQ(got, payload);
}

TEST_F(TcpSocketTest, RecvReturnsZeroAfterGracefulPeerClose)
{
    LoopbackServer closer(ServerMode::GracefulClose);

    TcpSocket sock;
    sock.connect("127.0.0.1", closer.port());
    setIoTimeout(sock.nativeHandle(), 2000);

    char buf[8]{};
    // 对端正常关闭（FIN）→ recv 返回 0，不应抛异常
    EXPECT_EQ(sock.recv(buf, sizeof(buf)), 0);
}

TEST_F(TcpSocketTest, RecvThrowsAfterPeerReset)
{
    LoopbackServer aborter(ServerMode::Abort);

    TcpSocket sock;
    sock.connect("127.0.0.1", aborter.port());
    setIoTimeout(sock.nativeHandle(), 2000);

    char buf[8]{};
    // 对端 RST → recv 返回 SOCKET_ERROR，抛 std::runtime_error
    EXPECT_THROW(sock.recv(buf, sizeof(buf)), std::runtime_error);
}

TEST_F(TcpSocketTest, SendThrowsAfterPeerReset)
{
    LoopbackServer aborter(ServerMode::Abort);

    TcpSocket sock;
    sock.connect("127.0.0.1", aborter.port());
    setIoTimeout(sock.nativeHandle(), 2000);

    char buf[8]{};
    EXPECT_THROW(sock.recv(buf, sizeof(buf)), std::runtime_error); // 先把 RST 收进来
    EXPECT_THROW(sock.send(std::string_view("x")), std::runtime_error);
}

TEST_F(TcpSocketTest, CloseInvalidatesHandle)
{
    TcpSocket sock = connectToServer();
    EXPECT_NE(sock.nativeHandle(), INVALID_SOCKET);

    sock.close();
    EXPECT_EQ(sock.nativeHandle(), INVALID_SOCKET);
    EXPECT_FALSE(sock.isValid());
}

} // namespace
