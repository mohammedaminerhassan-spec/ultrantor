#include <ultrantor/ultrantor.h>
#include <string_view>
#include <type_traits>
#include <iostream>

using namespace ultrantor;

int main(int argc, char **argv)
{
    if (argc < 2)
        return 2;
    const std::string_view mode = argc > 2 ? argv[2] : "tls";
    const bool untrusted = mode == "untrusted";
    const bool mismatch = mode == "mismatch";
    const bool oversized = mode == "limit";
    const bool batch = mode == "batch";
    const bool rate = mode == "rate";
    http::HttpParserLimits limits;
    if (oversized)
        limits.maxBodyBytes = 4;
    const bool reject = mismatch || untrusted;
    const bool tls = mode != "plain";
    Logger::setLogLevel(Logger::kTrace);
    EventLoop loop;
    bool passed = false;
    int delivered = 0;
    unsigned responses = 0;
    bool batchFailed = false;
    int completed = 0;
    http::HttpClientRequest request;
    request.host = mismatch ? "wrong.example" : "localhost";
    request.method = "POST";
    request.path = "/echo";
    request.body = R"({"ok":true})";
    request.timeoutSeconds = 5;
    auto echo = [&](const http::HttpRequestView &r,
                    std::shared_ptr<http::HttpResponseWriter> w) {
        ++delivered;
        if (batch && r.path == "/echo")
        {
            if (r.methodStr == "GET" && r.body.empty())
                w->sendJson(R"({"get":true})");
            else if (r.methodStr == "POST")
                w->sendJson(r.body);
            else
                w->sendEmpty(400);
            return;
        }
        if (r.path == request.path && r.methodStr == "POST" && r.body == request.body)
            w->sendJson(r.body);
        else
            w->sendEmpty(400);
    };
    auto finish = [&](auto err, const http::HttpResponseView *r) {
        using Error = decltype(err);
        ++completed;
        std::cerr << "mode=" << mode << " callback=" << completed
                  << " err=" << static_cast<int>(err)
                  << " status=" << (r ? r->statusCode : 0)
                  << " delivered=" << delivered << std::endl;
        if (oversized || (rate && completed == 2))
        {
            passed = err == Error::kOk && r && r->statusCode == (rate ? 429 : 413)
                     && delivered == (rate ? 1 : 0);
            loop.quit();
            return;
        }
#ifdef USE_HTTP3
        if constexpr (std::is_same_v<Error, http3::ClientError>)
        {
            if (reject)
            {
                passed = !delivered && !r && err == Error::kCertificateRejected;
                loop.quit();
                return;
            }
        }
#endif
        if (reject)
        {
            if constexpr (std::is_same_v<Error, http::ClientError>)
                passed = !delivered && !r && err == Error::kCertificateRejected;
            loop.quit();
            return;
        }
        passed = delivered && err == Error::kOk && r &&
                     r->statusCode == 200 && r->body == request.body;
        if (rate && passed)
        {
            passed = false;
            return;
        }
        loop.quit();
    };
    // Queue distinct messages before any response. A callback receiving
    // another stream's bytes, or firing twice, must fail the whole batch.
    auto submit = [&](auto &client) {
        if (!batch)
        {
            client.sendRequest(request, finish);
            if (rate)
                client.sendRequest(request, finish);
            return;
        }
        for (unsigned i = 0; i < 5; ++i)
        {
            auto msg = request;
            msg.method = i ? "POST" : "GET";
            msg.body = i ? "{\"data\":\"" + std::string(i * 2048, 'a' + i) + "\"}" : "";
            std::string expected = i ? msg.body : R"({"get":true})";
            client.sendRequest(std::move(msg), [&, i, expected](auto err, const auto *r) {
                const unsigned bit = 1u << i;
                ++completed;
                if ((responses & bit) || err != decltype(err)::kOk || !r ||
                    r->statusCode != 200 || r->body != expected)
                    batchFailed = true;
                responses |= bit;
                if (batchFailed || completed >= 5)
                {
                    passed = !batchFailed && responses == 31 && delivered == 5;
                    loop.quit();
                }
            });
        }
    };
    loop.runAfter(9.0, [&] { loop.quit(); });
    if (std::string_view(argv[1]) == "1")
    {
        InetAddress addr("127.0.0.1", 28841);
        http::HttpServer server(&loop, addr, "h1-test");
        server.setAsyncHandler([&](const auto &r, auto w, const auto &) { echo(r, w); });
        TLSPolicyPtr policy;
#ifdef USE_OPENSSL
        if (tls)
        {
            server.enableSSL(security::webServerTls("localhost.pem", "localhost.key"));
            policy = security::webClientTls(request.host);
            policy->setUseSystemCertStore(false).setCaPath(untrusted ? "unrelated.pem" : "localhost.pem");
        }
#endif
        if (rate)
            server.setRateLimit(0.01, 1);
        auto client = http::HttpClient::newHttpClient(&loop, addr, tls, policy);
        server.setParserLimits(limits);
        server.start();
        client->setPipeliningEnabled(batch);
        loop.runAfter(0.05, [&] { submit(*client); });
        loop.loop();
        return passed ? 0 : 1;
    }
#ifdef USE_HTTP2
    if (std::string_view(argv[1]) == "2")
    {
        InetAddress addr("127.0.0.1", 28842);
        http::HttpServer server(&loop, addr, "h2-test");
        server.setAsyncHandler([&](const auto &r, auto w, const auto &) { echo(r, w); });
        std::shared_ptr<http2::Http2ClientSession> session;
        auto tcp = std::make_shared<TcpClient>(&loop, addr, "h2-client");
#ifdef USE_OPENSSL
        if (tls)
        {
            server.enableSSL(security::webServerTls("localhost.pem", "localhost.key"));
            auto policy = security::webClientTls(request.host, true);
            policy->setUseSystemCertStore(false).setCaPath(untrusted ? "unrelated.pem" : "localhost.pem");
            tcp->enableSSL(policy);
            tcp->setSSLErrorCallback([&](SSLError error) {
                passed = reject && !delivered && error == SSLError::kSSLInvalidCertificate;
                loop.quit();
            });
        }
#endif
        tcp->setConnectionCallback([&](const TcpConnectionPtr &c) {
            if (!c->connected())
            {
                if (session)
                    session->onDisconnect();
                return;
            }
#ifdef USE_OPENSSL
            if (tls && (!c->isSSLConnection() || c->applicationProtocol() != "h2"))
            {
                loop.quit();
                return;
            }
#endif
            session = http2::Http2ClientSession::create(c);
            if (session)
                submit(*session);
            else
                loop.quit();
        });
        tcp->setMessageCallback([&](const TcpConnectionPtr &, MsgBuffer *buf) {
            if (session)
                session->onMessage(buf);
        });
        server.setParserLimits(limits);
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
        server.setParserLimits(limits);
        server.start();
        auto client = http3::Http3Client::create(&loop, addr);
        client->setTlsCredentials("", "", untrusted ? "unrelated.pem" : "localhost.pem");
        loop.runAfter(0.05, [&] { submit(*client); });
        loop.loop();
        server.stop();
        return passed ? 0 : 1;
    }
#endif
    return 2;
}
