#include <ultrantor/ultrantor.h>
#include <cmath>
#include <thread>
#include <limits>
#include <stdexcept>

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (false)

int main()
{
    using namespace ultrantor;
    constexpr auto largest = SlabAllocator::kMaxPooledBlockSize;
    void *block = nullptr;
    std::thread producer([&] { block = SlabAllocator::allocate(largest); });
    producer.join();
    static_cast<char *>(block)[largest - 1] = 1;
    SlabAllocator::deallocate(block, largest);
    block = SlabAllocator::allocate(largest);
    SlabAllocator::deallocate(block, largest);
#if ULTRANTOR_ENABLE_FAST_JSON
    json::YyJsonMutDoc doc;
    auto *obj = doc.createObj();
    CHECK(obj && doc.addDouble(obj, "rate", 2.5));
    CHECK(!doc.addDouble(obj, "bad", std::numeric_limits<double>::infinity()));
    auto *meta = doc.addObject(obj, "meta");
    CHECK(meta && doc.addBool(meta, "ok", true) && doc.addNull(meta, "next"));
    auto *items = doc.addArray(obj, "items");
    CHECK(items && doc.appendString(items, std::string_view("a\0b", 3)));
    const auto text = doc.stringify();
    yyjson_read_err error{};
    auto parsed = json::YyJsonDoc::parse(text, error);
    CHECK(parsed && parsed.getDouble("rate") == 2.5);
    CHECK(yyjson_is_null(yyjson_obj_get(parsed.find("meta"), "next")));
    CHECK(yyjson_get_len(yyjson_arr_get(parsed.find("items"), 0)) == 3);
    CHECK(!json::YyJsonDoc::parse("{", error) && error.code);
    alignas(std::max_align_t) char pool[4096];
    CHECK(json::YyJsonDoc::parseWithPool(text, pool, sizeof(pool)));
#endif
#ifdef ULTRANTOR_HAS_ARGON2
    using security::PasswordHash;
    const auto first = PasswordHash::hash("test password");
    CHECK(first != PasswordHash::hash("test password"));
    CHECK(PasswordHash::verify(first, "test password"));
    CHECK(!PasswordHash::verify(first, "wrong"));
    CHECK(!PasswordHash::verify("invalid", "test password"));
#endif
#ifdef ULTRANTOR_HAS_SSH
    bool rejected = false;
    try { security::SshClient bad("", 22, "test", "known_hosts"); }
    catch (const std::invalid_argument &) { rejected = true; }
    CHECK(rejected);
#endif
#if ULTRANTOR_SECURITY_MODE
    security::IpConnLimiter ips(1);
    CHECK(ips.tryAcquire("127.0.0.1"));
    CHECK(!ips.tryAcquire("127.0.0.1"));
    CHECK(ips.current("127.0.0.1") == 1);
    ips.release("127.0.0.1");
    CHECK(ips.trackedIps() == 0 && ips.tryAcquire("127.0.0.1"));
    security::TokenBucketLimiter rate(1, 2);
    const auto now = rate.steadyNowNs();
    CHECK(rate.allowAt(now, 2) && !rate.allowAt(now));
    CHECK(rate.allowAt(now + 1000000000));
    http::HttpRequestParser strict;
    http::HttpRequestView invalid;
    MsgBuffer missingHost;
    missingHost.append("GET / HTTP/1.1\r\n\r\n");
    std::size_t bytes = 0;
    CHECK(strict.parse(missingHost, invalid, bytes) == http::ParseStatus::kError);
#endif
    http::HttpRequestParser parser;
    http::HttpRequestView req;
    MsgBuffer buf;
    std::size_t consumed = 0;
    buf.append("POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 2\r\n\r\n{");
    CHECK(parser.parse(buf, req, consumed) == http::ParseStatus::kIncomplete);
    buf.append("}GET /next HTTP/1.1\r\nHost: localhost\r\n\r\n");
    CHECK(parser.parse(buf, req, consumed) == http::ParseStatus::kComplete);
    CHECK(req.body == "{}");
    buf.retrieve(consumed);
    parser.reset();
    CHECK(parser.parse(buf, req, consumed) == http::ParseStatus::kComplete);
    CHECK(req.path == "/next");
}
