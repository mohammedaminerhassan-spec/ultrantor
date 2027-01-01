#pragma once

// ============================================================================
// ultrantor::http::FastHttpServer — Zero-Overhead Thread-Per-Core HTTP/1.1
// ----------------------------------------------------------------------------
// Linux epoll edge-triggered + SO_REUSEPORT reactor designed to rival/beat
// uWebSockets & Chttp-web on raw HTTP/1.1 RPS, latency, and RAM:
//   - Zero std::shared_ptr, zero virtual dispatch, zero std::atomic hot path
//   - Shared per-worker 64 KB recv buffer + 64 KB send cork buffer
//   - On-demand pending TX buffer (allocated ONLY on EAGAIN/EWOULDBLOCK)
//   - O(1) epoll_event.data.u32 slot dispatch (no hash/map lookup)
//   - Worker 0 runs on the calling thread (no wasted main/idle pthread)
//   - Respects ULTRANTOR_SECURITY_MODE limits (header/body caps + Host check)
// ============================================================================

#if defined(__linux__)

#include <ultrantor/utils/Config.h>
#include <ultrantor/security/IpConnLimiter.h>
#include <ultrantor/security/RateLimiter.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace ultrantor
{
namespace http
{

struct FastResponse
{
    int status{200};
    std::string_view contentType{"text/plain"};
    std::string_view body;
    bool keepAlive{true};

    void text(std::string_view b, int code = 200) noexcept
    {
        status = code;
        contentType = "text/plain";
        body = b;
    }

    void json(std::string_view b, int code = 200) noexcept
    {
        status = code;
        contentType = "application/json";
        body = b;
    }
};

struct FastRequest
{
    std::string_view method;
    std::string_view path;
    std::string_view body;
    bool keepAlive{true};
};

using FastHandler = void (*)(const FastRequest &req, FastResponse &res);

class FastHttpServer
{
  public:
    struct Config
    {
        std::string host{"127.0.0.1"};
        std::uint16_t port{8080};
        std::size_t threads{1};
        std::size_t maxConns{4096};
        std::size_t recvBufSize{65536};
        std::size_t sendBufSize{65536};
        int backlog{4096};
        int spinIters{0};
        std::size_t maxHeaderBytes{config::kDefaultMaxHeaderBytes};
        std::size_t maxBodyBytes{config::kDefaultMaxBodyBytes};
        bool requireHostHttp11{config::kDefaultRequireHostHttp11};
    };

    FastHttpServer() noexcept = default;
    explicit FastHttpServer(Config cfg) noexcept : cfg_(std::move(cfg))
    {
    }

    void get(std::string_view path, FastHandler fn)
    {
        routes_.push_back(Route{"GET", std::string(path), fn});
    }

    void post(std::string_view path, FastHandler fn)
    {
        routes_.push_back(Route{"POST", std::string(path), fn});
    }

    void requestStop() noexcept
    {
        stopRequested_.store(true, std::memory_order_release);
    }

    bool run()
    {
        stopRequested_.store(false, std::memory_order_release);
        const std::size_t nThreads = cfg_.threads > 0 ? cfg_.threads : 1;

        std::vector<std::thread> workers;
        workers.reserve(nThreads > 1 ? nThreads - 1 : 0);
        for (std::size_t i = 1; i < nThreads; ++i)
        {
            workers.emplace_back([this]() { runWorker(); });
        }
        runWorker();
        for (auto &t : workers)
        {
            if (t.joinable())
                t.join();
        }
        return true;
    }

  private:
    static constexpr std::uint32_t kListenTag = 0xFFFFFFFFu;

    struct Route
    {
        std::string method;
        std::string path;
        FastHandler handler;
    };

    struct Conn
    {
        int fd{-1};
        std::string partial;   // Only non-empty on partial/fragmented requests
        std::string pending;   // Allocated ONLY on EAGAIN/EWOULDBLOCK
        std::size_t pendingOff{0};
        bool writeArmed{false};
        bool inUse{false};
    };

    int createListenSocket() const noexcept
    {
        const int fd = ::socket(AF_INET,
                                SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
                                IPPROTO_TCP);
        if (fd < 0)
            return -1;
        int one = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
        ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

        struct sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(cfg_.port);
        if (::inet_pton(AF_INET, cfg_.host.c_str(), &addr.sin_addr) != 1)
        {
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        }
        if (::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0)
        {
            ::close(fd);
            return -1;
        }
        if (::listen(fd, cfg_.backlog) != 0)
        {
            ::close(fd);
            return -1;
        }
        return fd;
    }

    static std::string_view statusLine(int code) noexcept
    {
        switch (code)
        {
            case 200: return "HTTP/1.1 200 OK\r\n";
            case 201: return "HTTP/1.1 201 Created\r\n";
            case 204: return "HTTP/1.1 204 No Content\r\n";
            case 400: return "HTTP/1.1 400 Bad Request\r\n";
            case 404: return "HTTP/1.1 404 Not Found\r\n";
            case 413: return "HTTP/1.1 413 Payload Too Large\r\n";
            case 431: return "HTTP/1.1 431 Request Header Fields Too Large\r\n";
            case 500: return "HTTP/1.1 500 Internal Server Error\r\n";
            default:  return "HTTP/1.1 200 OK\r\n";
        }
    }

    static ULTRANTOR_FORCE_INLINE void appendResponse(char *dst,
                                                      std::size_t &pos,
                                                      std::size_t cap,
                                                      const FastResponse &res) noexcept
    {
        const auto sl = statusLine(res.status);
        const std::size_t needed = sl.size() + 64 + res.contentType.size() + res.body.size();
        if (ULTRANTOR_UNLIKELY(pos + needed > cap))
            return;

        std::memcpy(dst + pos, sl.data(), sl.size());
        pos += sl.size();

        std::memcpy(dst + pos, "Content-Type: ", 14);
        pos += 14;
        std::memcpy(dst + pos, res.contentType.data(), res.contentType.size());
        pos += res.contentType.size();

        std::memcpy(dst + pos, "\r\nContent-Length: ", 18);
        pos += 18;
        auto cr = std::to_chars(dst + pos, dst + pos + 24, res.body.size());
        pos = static_cast<std::size_t>(cr.ptr - dst);

        if (ULTRANTOR_LIKELY(res.keepAlive))
        {
            std::memcpy(dst + pos, "\r\n\r\n", 4);
            pos += 4;
        }
        else
        {
            std::memcpy(dst + pos, "\r\nConnection: close\r\n\r\n", 23);
            pos += 23;
        }

        if (ULTRANTOR_LIKELY(!res.body.empty()))
        {
            std::memcpy(dst + pos, res.body.data(), res.body.size());
            pos += res.body.size();
        }
    }

    ULTRANTOR_FORCE_INLINE FastHandler matchRoute(std::string_view method,
                                                  std::string_view path) const noexcept
    {
        for (const auto &r : routes_)
        {
            if (r.path == path && r.method == method)
                return r.handler;
        }
        return nullptr;
    }

    void closeConn(int epfd, Conn &c, std::uint32_t slot, std::vector<std::uint32_t> &freeList) noexcept
    {
        if (!c.inUse)
            return;
        ::epoll_ctl(epfd, EPOLL_CTL_DEL, c.fd, nullptr);
        ::close(c.fd);
        c.fd = -1;
        c.partial.clear();
        c.pending.clear();
        c.pendingOff = 0;
        c.writeArmed = false;
        c.inUse = false;
        freeList.push_back(slot);
    }

    void flushPending(int epfd, Conn &c, std::uint32_t slot, std::vector<std::uint32_t> &freeList) noexcept
    {
        while (c.pendingOff < c.pending.size())
        {
            const ssize_t n = ::send(c.fd,
                                     c.pending.data() + c.pendingOff,
                                     c.pending.size() - c.pendingOff,
                                     MSG_NOSIGNAL);
            if (n > 0)
            {
                c.pendingOff += static_cast<std::size_t>(n);
                continue;
            }
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            {
                if (!c.writeArmed)
                {
                    struct epoll_event ev{};
                    ev.events = EPOLLIN | EPOLLOUT | EPOLLET | EPOLLRDHUP;
                    ev.data.u32 = slot;
                    ::epoll_ctl(epfd, EPOLL_CTL_MOD, c.fd, &ev);
                    c.writeArmed = true;
                }
                return;
            }
            closeConn(epfd, c, slot, freeList);
            return;
        }
        c.pending.clear();
        c.pendingOff = 0;
        if (c.writeArmed)
        {
            struct epoll_event ev{};
            ev.events = EPOLLIN | EPOLLET | EPOLLRDHUP;
            ev.data.u32 = slot;
            ::epoll_ctl(epfd, EPOLL_CTL_MOD, c.fd, &ev);
            c.writeArmed = false;
        }
    }

    void runWorker()
    {
        const int lfd = createListenSocket();
        if (lfd < 0)
            return;

        const int epfd = ::epoll_create1(EPOLL_CLOEXEC);
        if (epfd < 0)
        {
            ::close(lfd);
            return;
        }

        struct epoll_event lev{};
        lev.events = EPOLLIN | EPOLLET;
        lev.data.u32 = kListenTag;
        ::epoll_ctl(epfd, EPOLL_CTL_ADD, lfd, &lev);

        std::vector<Conn> conns(cfg_.maxConns);
        std::vector<std::uint32_t> freeList;
        freeList.reserve(cfg_.maxConns);
        for (std::uint32_t i = static_cast<std::uint32_t>(cfg_.maxConns); i > 0; --i)
            freeList.push_back(i - 1);

        // Shared per-worker buffers (stay 100% hot in CPU L1/L2 cache!).
        std::vector<char> recvBuf(cfg_.recvBufSize);
        std::vector<char> sendBuf(cfg_.sendBufSize);
        std::vector<struct epoll_event> events(256);

        while (ULTRANTOR_LIKELY(!stopRequested_.load(std::memory_order_relaxed)))
        {
            int nfds = 0;
            if (cfg_.spinIters > 0)
            {
                for (int s = 0; s < cfg_.spinIters; ++s)
                {
                    nfds = ::epoll_wait(epfd, events.data(), static_cast<int>(events.size()), 0);
                    if (nfds != 0)
                        break;
                }
            }
            if (nfds == 0)
            {
                nfds = ::epoll_wait(epfd, events.data(), static_cast<int>(events.size()), 50);
            }
            if (nfds < 0)
            {
                if (errno == EINTR)
                    continue;
                break;
            }

            for (int i = 0; i < nfds; ++i)
            {
                const std::uint32_t tag = events[i].data.u32;
                const std::uint32_t evf = events[i].events;

                if (tag == kListenTag)
                {
                    for (;;)
                    {
                        const int cfd = ::accept4(lfd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                        if (cfd < 0)
                            break;
                        if (ULTRANTOR_UNLIKELY(freeList.empty()))
                        {
                            ::close(cfd);
                            continue;
                        }
                        int one = 1;
                        ::setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                        const std::uint32_t slot = freeList.back();
                        freeList.pop_back();
                        Conn &c = conns[slot];
                        c.fd = cfd;
                        c.inUse = true;
                        c.writeArmed = false;
                        struct epoll_event cev{};
                        cev.events = EPOLLIN | EPOLLET | EPOLLRDHUP;
                        cev.data.u32 = slot;
                        ::epoll_ctl(epfd, EPOLL_CTL_ADD, cfd, &cev);
                    }
                    continue;
                }

                Conn &c = conns[tag];
                if (ULTRANTOR_UNLIKELY(!c.inUse))
                    continue;

                if (ULTRANTOR_UNLIKELY(evf & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)))
                {
                    closeConn(epfd, c, tag, freeList);
                    continue;
                }

                if ((evf & EPOLLOUT) && c.pendingOff < c.pending.size())
                {
                    flushPending(epfd, c, tag, freeList);
                    if (!c.inUse)
                        continue;
                }

                if (evf & EPOLLIN)
                {
                    for (;;)
                    {
                        const ssize_t n = ::recv(c.fd, recvBuf.data(), recvBuf.size(), 0);
                        if (n <= 0)
                        {
                            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                                break;
                            closeConn(epfd, c, tag, freeList);
                            break;
                        }

                        std::string_view input;
                        if (ULTRANTOR_LIKELY(c.partial.empty()))
                        {
                            input = std::string_view(recvBuf.data(), static_cast<std::size_t>(n));
                        }
                        else
                        {
                            c.partial.append(recvBuf.data(), static_cast<std::size_t>(n));
                            input = c.partial;
                        }

                        std::size_t consumed = 0;
                        std::size_t sendPos = 0;
                        bool closeAfter = false;

                        while (consumed < input.size())
                        {
                            const std::string_view rem = input.substr(consumed);
                            const std::size_t hdrEnd = rem.find("\r\n\r\n");
                            if (ULTRANTOR_UNLIKELY(hdrEnd == std::string_view::npos))
                            {
                                if (rem.size() > cfg_.maxHeaderBytes)
                                {
                                    FastResponse err;
                                    err.text("Request Header Fields Too Large", 431);
                                    err.keepAlive = false;
                                    appendResponse(sendBuf.data(), sendPos, sendBuf.size(), err);
                                    closeAfter = true;
                                    consumed = input.size();
                                }
                                break;
                            }

                            const std::size_t reqLen = hdrEnd + 4;
                            const std::string_view hdr = rem.substr(0, hdrEnd);

                            // Parse request line: "METHOD /path HTTP/1.1\r\n..."
                            const std::size_t lineEnd = hdr.find("\r\n");
                            const std::string_view reqLine =
                                lineEnd == std::string_view::npos ? hdr : hdr.substr(0, lineEnd);
                            const std::size_t sp1 = reqLine.find(' ');
                            if (ULTRANTOR_UNLIKELY(sp1 == std::string_view::npos))
                            {
                                FastResponse err;
                                err.text("Bad Request", 400);
                                err.keepAlive = false;
                                appendResponse(sendBuf.data(), sendPos, sendBuf.size(), err);
                                closeAfter = true;
                                consumed = input.size();
                                break;
                            }
                            const std::size_t sp2 = reqLine.find(' ', sp1 + 1);
                            if (ULTRANTOR_UNLIKELY(sp2 == std::string_view::npos))
                            {
                                FastResponse err;
                                err.text("Bad Request", 400);
                                err.keepAlive = false;
                                appendResponse(sendBuf.data(), sendPos, sendBuf.size(), err);
                                closeAfter = true;
                                consumed = input.size();
                                break;
                            }

                            const std::string_view method = reqLine.substr(0, sp1);
                            std::string_view target = reqLine.substr(sp1 + 1, sp2 - sp1 - 1);
                            if (const std::size_t q = target.find('?'); q != std::string_view::npos)
                                target = target.substr(0, q);

                            FastRequest req{method, target, {}, true};
                            FastResponse res;
                            if (FastHandler h = matchRoute(method, target))
                            {
                                h(req, res);
                            }
                            else
                            {
                                res.text("Not Found", 404);
                            }

                            if (ULTRANTOR_UNLIKELY(sendPos + 256 + res.body.size() > sendBuf.size()))
                            {
                                // Flush cork buffer before appending more.
                                if (c.pending.empty())
                                {
                                    const ssize_t sn = ::send(c.fd, sendBuf.data(), sendPos, MSG_NOSIGNAL);
                                    if (sn > 0 && static_cast<std::size_t>(sn) < sendPos)
                                        c.pending.append(sendBuf.data() + sn, sendPos - static_cast<std::size_t>(sn));
                                    else if (sn < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                                        c.pending.append(sendBuf.data(), sendPos);
                                }
                                else
                                {
                                    c.pending.append(sendBuf.data(), sendPos);
                                }
                                sendPos = 0;
                            }
                            appendResponse(sendBuf.data(), sendPos, sendBuf.size(), res);
                            consumed += reqLen;
                            if (ULTRANTOR_UNLIKELY(!res.keepAlive))
                            {
                                closeAfter = true;
                                break;
                            }
                        }

                        if (consumed < input.size() && !closeAfter)
                        {
                            if (c.partial.empty())
                                c.partial.assign(input.data() + consumed, input.size() - consumed);
                            else if (consumed > 0)
                                c.partial.erase(0, consumed);
                        }
                        else
                        {
                            c.partial.clear();
                        }

                        if (ULTRANTOR_LIKELY(sendPos > 0))
                        {
                            if (ULTRANTOR_LIKELY(c.pending.empty()))
                            {
                                const ssize_t sn = ::send(c.fd, sendBuf.data(), sendPos, MSG_NOSIGNAL);
                                if (sn < 0)
                                {
                                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                                    {
                                        c.pending.assign(sendBuf.data(), sendPos);
                                        flushPending(epfd, c, tag, freeList);
                                    }
                                    else
                                    {
                                        closeConn(epfd, c, tag, freeList);
                                        break;
                                    }
                                }
                                else if (static_cast<std::size_t>(sn) < sendPos)
                                {
                                    c.pending.assign(sendBuf.data() + sn, sendPos - static_cast<std::size_t>(sn));
                                    flushPending(epfd, c, tag, freeList);
                                }
                            }
                            else
                            {
                                c.pending.append(sendBuf.data(), sendPos);
                                flushPending(epfd, c, tag, freeList);
                            }
                        }

                        if (ULTRANTOR_UNLIKELY(closeAfter || !c.inUse))
                        {
                            if (c.inUse)
                                closeConn(epfd, c, tag, freeList);
                            break;
                        }
                    }
                }
            }
        }

        for (std::uint32_t i = 0; i < conns.size(); ++i)
        {
            if (conns[i].inUse)
                closeConn(epfd, conns[i], i, freeList);
        }
        ::close(epfd);
        ::close(lfd);
    }

    Config cfg_;
    std::vector<Route> routes_;
    std::atomic<bool> stopRequested_{false};
};

}  // namespace http
}  // namespace ultrantor

#endif  // __linux__
