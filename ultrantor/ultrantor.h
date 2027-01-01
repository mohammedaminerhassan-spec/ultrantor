#pragma once

// ============================================================================
// ultrantor — All-In-One Umbrella Header
// ----------------------------------------------------------------------------
// Include <ultrantor/ultrantor.h> to pull in the entire configured framework:
//   - Compile-time modes & tuning (Config.h)
//   - Core utilities (MsgBuffer, SlabAllocator, NumaArena, LockFreeQueue,
//     TimingWheel, Logger, Date)
//   - Networking (EventLoop, EventLoopThreadPool, InetAddress, TcpClient,
//     TcpServer, TcpConnection, TLSPolicy)
//   - HTTP/1.1 (HttpParser, PicoScan, RadixRouter, HttpServer, HttpClient)
//   - Optional HTTP/2 (USE_HTTP2) & HTTP/3 (USE_HTTP3)
//   - WebSocket (WebSocketCodec, WebSocketSession)
//   - Fast JSON via yyjson (ULTRANTOR_ENABLE_FAST_JSON)
//   - Security (SipHash-2-4, TokenBucketLimiter, IpConnLimiter — zero-cost
//     stubs when ULTRANTOR_SECURITY_MODE=0)
// ============================================================================

#include <ultrantor/exports.h>
#include <ultrantor/utils/Config.h>

// Core Utilities
#include <ultrantor/utils/Date.h>
#include <ultrantor/utils/LockFreeQueue.h>
#include <ultrantor/utils/Logger.h>
#include <ultrantor/utils/MsgBuffer.h>
#include <ultrantor/utils/NonCopyable.h>
#include <ultrantor/utils/NumaArena.h>
#include <ultrantor/utils/ObjectPool.h>
#include <ultrantor/utils/SlabAllocator.h>
#include <ultrantor/utils/ThreadAffinity.h>
#include <ultrantor/utils/TimingWheel.h>
#include <ultrantor/utils/Utilities.h>

// Networking
#include <ultrantor/net/EventLoop.h>
#include <ultrantor/net/EventLoopThread.h>
#include <ultrantor/net/EventLoopThreadPool.h>
#include <ultrantor/net/InetAddress.h>
#include <ultrantor/net/TLSPolicy.h>
#include <ultrantor/net/TcpClient.h>
#include <ultrantor/net/TcpConnection.h>
#include <ultrantor/net/TcpServer.h>

// HTTP/1.1
#include <ultrantor/http/FastHttpServer.h>
#include <ultrantor/http/HttpClient.h>
#include <ultrantor/http/HttpParser.h>
#include <ultrantor/http/HttpServer.h>
#include <ultrantor/http/PicoScan.h>
#include <ultrantor/http/RadixRouter.h>

// Optional HTTP/2
#ifdef USE_HTTP2
#include <ultrantor/http2/Http2Client.h>
#include <ultrantor/http2/Http2Server.h>
#endif

// Optional HTTP/3
#ifdef USE_HTTP3
#include <ultrantor/http3/Http3Client.h>
#include <ultrantor/http3/Http3Server.h>
#endif

// WebSocket
#include <ultrantor/websocket/WebSocketCodec.h>
#include <ultrantor/websocket/WebSocketSession.h>

// Fast JSON (yyjson zero-malloc DOM/Writer)
#if ULTRANTOR_ENABLE_FAST_JSON
#include <ultrantor/json/FastJson.h>
#endif

// Security (SipHash-2-4, TokenBucketLimiter, IpConnLimiter)
#include <ultrantor/security/IpConnLimiter.h>
#include <ultrantor/security/RateLimiter.h>
#include <ultrantor/security/SipHash.h>

#ifdef ULTRANTOR_HAS_ARGON2
#include <ultrantor/security/PasswordHash.h>
#endif
#ifdef ULTRANTOR_HAS_SSH
#include <ultrantor/security/SshClient.h>
#endif
#ifdef USE_OPENSSL
#include <ultrantor/security/WebTls.h>
#endif
