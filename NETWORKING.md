# Ultrantor native protocols

Use the CMake target `ultrantor::ultrantor` so include paths, dependencies and
compile definitions propagate to consumers. Include `<ultrantor/ultrantor.h>`.
The workflow in `.github/workflows/build-and-bench.yml` owns builds and tests.

| CMake setting | Default | Effect |
| --- | --- | --- |
| ULTRANTOR_ENABLE_FAST_JSON | ON | Bundled yyjson |
| ULTRANTOR_SECURITY_MODE | OFF | Enables OpenSSL, hardened HTTP defaults and optional security modules |
| ULTRANTOR_ENABLE_ARGON2 | ON | Requires security mode and libsodium |
| ULTRANTOR_ENABLE_SSH | ON | Requires security mode and libssh |
| ULTRANTOR_ENABLE_HTTP2 | OFF | nghttp2, h2c or encrypted h2 |
| ULTRANTOR_ENABLE_HTTP3 | OFF | Linux, security mode, GnuTLS, ngtcp2 with its GnuTLS adapter and nghttp3 |
| ULTRANTOR_BUILD_TESTS | OFF | CTest checks and enabled loopback protocols |

For plain HTTP/1.1 leave security, HTTP/2 and HTTP/3 off. The TCP and
WebSocket modules remain available. Switching security off skips the SSH,
Argon2 and OpenSSL dependencies. Explicitly requesting HTTP/3 in this
configuration fails at configure time. HTTP/3 requires TLS 1.3.

## HTTP/2 and HTTP/3

See `tests/Wire.cc` for complete client and server wiring.
The HTTP/2 server needs `HttpServer::setAsyncHandler`. Set a server policy
with `security::webServerTls(cert, key)` before starting. For encrypted HTTP/2,
use `security::webClientTls(hostname, true)` on TcpClient. Create the
Http2ClientSession on connection, feed it incoming bytes and notify it on
disconnect. For plain HTTP/2 use prior knowledge on a plaintext connection.

HTTP/3 uses a separate UDP socket. The CI target uses Debian bookworm's
ngtcp2 0.12 and nghttp3 0.8 APIs. Other major versions may require changes.
Set the server certificate before start. Send the first request with its
DNS host to start TLS with that name. Calling connect() before sending
a request selects the IP for verification. Use a separate client for each
host. The client accepts a custom CA file for private services.
Request and response views are borrowed. Copy values retained after callbacks.

## Security

Use `security::PasswordHash::hash(password)` and keep the returned encoded
Argon2id string in trusted storage. Use `PasswordHash::verify(encoded, password)`
for verification. Bound the worker count according to the available memory.
Keep hashing and blocking SSH work off event-loop threads.

`security::SshClient(host, port, user, knownHostsPath)` checks known hosts
before public-key authentication. Provision trusted keys independently.
The native libssh session returned by nativeHandle() is borrowed for
the lifetime of the client. This module covers client sessions only.

The main HTTP/1.1 server sets a 30-second partial-request deadline with
security enabled. Configure setMaxConnsPerIp and setRateLimit explicitly
according to deployment capacity. Do not assume these HTTP/1.1 limits
apply to multiplexed streams or FastHttpServer. FastHttpServer is plaintext.
Use a TLS endpoint and configure application authorization separately.

## JSON

```cpp
ultrantor::json::YyJsonMutDoc out;
auto *root = out.createObj();
auto *items = out.addArray(root, "items");
if (!items || !out.appendString(items, "hello") ||
    !out.addDouble(root, "rate", 1.25))
    throw std::runtime_error("JSON allocation failed");
auto value = out.stringify();
yyjson_read_err error{};
auto parsed = ultrantor::json::YyJsonDoc::parse(value, error);
if (!parsed)
    throw std::runtime_error("JSON error at byte " + std::to_string(error.pos));
```

Use `FastResponse::jsonOwned(out.stringify())` on a response instance for
generated JSON. The plain json() helper borrows its input. Keep pool buffers
alive until all documents and values using them are destroyed. Prefer
stringify() for an owned result. Release the raw write() result with std::free.

## Verification scope

CI runs release and sanitizer profiles. Tests exchange GET and POST data
over HTTP/1.1, HTTP/2 and HTTP/3, check body limits and reject untrusted
certificates and hostname mismatches. Plain HTTP/1.1 and h2c run separately.
The rate-limit test expects 429 on HTTP/1.1. IP tracking and Argon2id
have separate unit checks. The SSH test uses a temporary agent and a
loopback Paramiko endpoint with disposable keys. It checks that changing
the host key stops authentication. These tests do not establish general
production security or interoperability with all peers.

## Chttp-web benchmark

The arena job uses the Chttp-web perf/measure-http baseline at a13d12c.
Both servers run sequentially on one runner. Release builds use Ninja,
static linking, plaintext HTTP/1.1 and one worker per logical CPU.
Ultrantor uses performance mode with security off. Both JSON routes write
the response per request. The original Chttp-web Ultrantor adapter used a
literal, so previous JSON scores are not directly comparable.

Each wrk sample uses 256 connections and two load threads for five seconds.
The GitHub Actions summary reports plaintext throughput, mean and P99
latency, 16-request pipeline throughput, JSON throughput and sampled RSS.
Download arena-results for Markdown and JSON. Socket or HTTP errors fail
the job. Shared-runner scores vary and exclude TLS and HTTP/2 or HTTP/3.
