#include <ultrantor/ultrantor.h>

#include <csignal>
#include <cstdlib>
#include <string>
#include <thread>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

using namespace ultrantor::http;

namespace
{
FastHttpServer *g_server = nullptr;

void onStopSignal(int) noexcept
{
    if (g_server)
        g_server->requestStop();
}

void onPlaintext(const FastRequest &, FastResponse &res)
{
    res.text("Hello, World!");
}

void onJson(const FastRequest &, FastResponse &res)
{
    // Match Chttp's per-request JSON writer. The response borrows this
    // thread-local buffer only until FastHttpServer appends the response.
    alignas(std::max_align_t) char pool[4096];
    alignas(std::max_align_t) thread_local char output[1024];
    ultrantor::json::YyJsonMutDoc doc(pool, sizeof(pool));
    auto *root = doc.createObj();
    std::size_t size = 0;
    if (root && doc.addStr(root, "message", "Hello, World!"))
    {
        if (auto *data = doc.writeWithPool(size, output, sizeof(output)))
        {
            res.json(std::string_view(data, size));
            return;
        }
    }
    res.text("JSON writer error", 500);
}
}  // namespace

int main()
{
#if defined(__GLIBC__)
    // Single malloc arena avoids per-thread arena RSS overhead on Linux glibc.
    ::mallopt(M_ARENA_MAX, 1);
#endif

    FastHttpServer::Config cfg;
    cfg.host = std::getenv("BIND_ALL") ? "0.0.0.0" : "127.0.0.1";
    cfg.port = 8080;
    if (const char *p = std::getenv("PORT"))
    {
        const int pv = std::atoi(p);
        if (pv > 0 && pv <= 65535)
            cfg.port = static_cast<std::uint16_t>(pv);
    }

    cfg.threads = std::thread::hardware_concurrency();
    if (cfg.threads == 0)
        cfg.threads = 1;
    if (const char *t = std::getenv("THREADS"))
    {
        const int tv = std::atoi(t);
        if (tv > 0)
            cfg.threads = static_cast<std::size_t>(tv);
    }
    cfg.maxConns = std::getenv("BIND_ALL") ? 16384 : 512;
    cfg.recvBufSize = 65536;
    cfg.sendBufSize = 65536;
    cfg.spinIters = 0;

    FastHttpServer server(std::move(cfg));
    server.get("/plaintext", &onPlaintext);
    server.get("/json", &onJson);

    g_server = &server;
    std::signal(SIGINT, onStopSignal);
    std::signal(SIGTERM, onStopSignal);
    const bool ok = server.run();
    g_server = nullptr;
    return ok ? 0 : 1;
}
