#include <ultrantor/ultrantor.h>
#include <string_view>
#include <type_traits>

using namespace ultrantor;

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    const bool untrusted = argc > 2;
    EventLoop loop;
    bool passed = false;
    bool delivered = false;
    http::HttpClientRequest request;
    request.host = "localhost";
    request.method = "POST";
    request.path = "/echo";
    request.body = R"({"ok":true})";
    request.timeoutSeconds = 5;
    auto echo = [&](const http::HttpRequestView &r,
                    std::shared_ptr<http::HttpResponseWriter> w) {
        delivered = true;
        if (r.path == request.path && r.methodStr == "POST" && r.body == request.body)
            w->sendJson(r.body);
        else
            w->sendEmpty(400);
    };
    auto finish = [&](auto err, const http::HttpResponseView *r) {
        using Error = decltype(err);
#ifdef USE_HTTP3
        if constexpr (std::is_same_v<Error, http3::ClientError>)
        {
            if (untrusted)
            {
                passed = !delivered && !r && err == Error::kCertificateRejected;
                loop.quit();
                return;
            }
        }
#endif
        passed = delivered && err == Error::kOk && r &&
                     r->statusCode == 200 && r->body == request.body;
        loop.quit();
    };
    loop.runAfter(9.0, [&] { loop.quit(); });
#ifdef USE_HTTP2
    if (std::string_view(argv[1]) == "2")
    {
        InetAddress addr("127.0.0.1", 28842);
        http::HttpServer server(&loop, addr, "h2-test");
        server.setAsyncHandler([&](const auto &r, auto w, const auto &) { echo(r, w); });
        std::shared_ptr<http2::Http2ClientSession> session;
        auto tcp = std::make_shared<TcpClient>(&loop, addr, "h2-client");
#ifdef USE_OPENSSL
        server.enableSSL(security::webServerTls("localhost.pem", "localhost.key"));
        auto policy = security::webClientTls("localhost", true);
        policy->setUseSystemCertStore(false).setCaPath("localhost.pem");
        tcp->enableSSL(policy);
#endif
        tcp->setConnectionCallback([&](const TcpConnectionPtr &c) {
            if (!c->connected())
            {
                if (session)
                    session->onDisconnect();
                return;
            }
#ifdef USE_OPENSSL
            if (!c->isSSLConnection() || c->applicationProtocol() != "h2")
            {
                loop.quit();
                return;
            }
#endif
            session = http2::Http2ClientSession::create(c);
            if (session)
                session->sendRequest(request, finish);
            else
                loop.quit();
        });
        tcp->setMessageCallback([&](const TcpConnectionPtr &, MsgBuffer *buf) {
            if (session)
                session->onMessage(buf);
        });
        server.start();
        loop.runAfter(0.05, [&] { tcp->connect(); });
        loop.loop();
        return passed ? 0 : 1;
    }
#endif
#ifdef USE_HTTP3
    if (std::string_view(argv[1]) == "3")
    {
        InetAddress addr("127.0.0.1", untrusted ? 28844 : 28843);
        http3::Http3Server server(&loop, addr, "h3-test");
        server.enableTls("localhost.pem", "localhost.key");
        server.setHandler(echo);
        server.start();
        auto client = http3::Http3Client::create(&loop, addr);
        client->setTlsCredentials("", "", untrusted ? "unrelated.pem" : "localhost.pem");
        loop.runAfter(0.05, [&] { client->sendRequest(request, finish); });
        loop.loop();
        server.stop();
        return passed ? 0 : 1;
    }
#endif
    return 2;
}
