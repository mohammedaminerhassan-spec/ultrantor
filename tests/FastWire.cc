#include <ultrantor/http/FastHttpServer.h>
#include <chrono>
#include <thread>
#include <string>

using namespace ultrantor::http;
using namespace std::chrono_literals;

static std::string exchangeHttp(std::string_view message)
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(28845);
    for (int i = 0; i < 100; ++i)
    {
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
            return {};
        if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)))
        {
            ::close(fd);
            std::this_thread::sleep_for(10ms);
            continue;
        }
        timeval timeout{2, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        for (auto part : {message.substr(0, message.size() - 1), message.substr(message.size() - 1)})
        {
            if (::send(fd, part.data(), part.size(), MSG_NOSIGNAL) != static_cast<ssize_t>(part.size()))
            {
                ::close(fd);
                return {};
            }
            std::this_thread::sleep_for(5ms);
        }
        std::string result;
        char data[1024];
        for (;;)
        {
            auto count = ::recv(fd, data, sizeof(data), 0);
            if (count <= 0)
                break;
            result.append(data, count);
        }
        ::close(fd);
        return result;
    }
    return {};
}

int main()
{
    FastHttpServer::Config cfg;
    cfg.port = 28845;
    cfg.maxBodyBytes = 8;
    FastHttpServer server(cfg);
    server.post("/echo", [](const FastRequest &req, FastResponse &res) {
        res.jsonOwned(std::string(req.body));
    });
    std::thread worker([&] { server.run(); });
    const std::string head = "POST /echo HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n";
    const auto body = exchangeHttp(head + "Content-Length: 7\r\n\r\n{\"x\":1}");
    const auto chunks = exchangeHttp(head + "Transfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n");
    const auto large = exchangeHttp(head + "Content-Length: 9\r\n\r\n");
    server.requestStop();
    worker.join();
    return body.starts_with("HTTP/1.1 200 ") && body.ends_with("{\"x\":1}") &&
           chunks.ends_with("\r\n\r\n{}") && large.starts_with("HTTP/1.1 413 ") ? 0 : 1;
}
