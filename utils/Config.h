#pragma once

// ============================================================================
// Ultrantor Compile-Time Mode & Tuning Configuration
// ----------------------------------------------------------------------------
// Controlled via CMake options:
//   - ULTRANTOR_PERFORMANCE_MODE (ON/OFF):
//       OFF (default): Eco / Low-RAM mode (targets minimal RSS like Chttp-web)
//       ON:            Beast mode (larger pools/buffers, spin-poll, max RPS)
//   - ULTRANTOR_SECURITY_MODE (ON/OFF):
//       OFF: Zero OpenSSL / rate-limit / strict-check overhead on hot path
//       ON:  Full TLS hardening, strict HTTP/1.1 checks, SipHash, RateLimiter
//   - ULTRANTOR_ENABLE_FAST_JSON (ON/OFF):
//       ON:  Enables vendored yyjson zero-malloc fast DOM/writer wrapper
// ============================================================================

#include <cstddef>
#include <cstdint>

#ifndef ULTRANTOR_PERFORMANCE_MODE
#define ULTRANTOR_PERFORMANCE_MODE 0
#endif

#ifndef ULTRANTOR_SECURITY_MODE
#define ULTRANTOR_SECURITY_MODE 0
#endif

#ifndef ULTRANTOR_ENABLE_FAST_JSON
#define ULTRANTOR_ENABLE_FAST_JSON 0
#endif

// ============================================================================
// Compiler Hints & Hot-Path Macros
// ============================================================================
#if defined(__GNUC__) || defined(__clang__)
#define ULTRANTOR_LIKELY(x) __builtin_expect(!!(x), 1)
#define ULTRANTOR_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define ULTRANTOR_FORCE_INLINE inline __attribute__((always_inline))
#define ULTRANTOR_NOINLINE __attribute__((noinline))
#define ULTRANTOR_HOT __attribute__((hot))
#define ULTRANTOR_COLD __attribute__((cold))
#define ULTRANTOR_PREFETCH_R(addr) __builtin_prefetch((addr), 0, 3)
#define ULTRANTOR_PREFETCH_W(addr) __builtin_prefetch((addr), 1, 3)
#else
#define ULTRANTOR_LIKELY(x) (x)
#define ULTRANTOR_UNLIKELY(x) (x)
#define ULTRANTOR_FORCE_INLINE inline
#define ULTRANTOR_NOINLINE
#define ULTRANTOR_HOT
#define ULTRANTOR_COLD
#define ULTRANTOR_PREFETCH_R(addr) (void)(addr)
#define ULTRANTOR_PREFETCH_W(addr) (void)(addr)
#endif

namespace ultrantor
{
namespace config
{

inline constexpr std::size_t kCacheLineSize = 64;

#if ULTRANTOR_PERFORMANCE_MODE
// ---- BEAST / MAX PERFORMANCE MODE (high RPS, lowest latency, higher RAM) ----
inline constexpr bool kPerformanceMode = true;
inline constexpr std::size_t kSlabRegionBytes = 256 * 1024;
inline constexpr std::size_t kSlabMaxPooledBlockSize = 128 * 1024;
inline constexpr int kEpollInitEventListSize = 512;
inline constexpr std::size_t kEpollMaxEventListSize = 16384;
inline constexpr int kEpollSpinIters = 16;
inline constexpr std::size_t kMsgBufferDefaultLen = 4096;
inline constexpr std::size_t kMsgBufferShrinkMinBytes = 256 * 1024;
inline constexpr std::size_t kWriteHighWaterMarkBytes = 1024 * 1024;
inline constexpr std::size_t kOutBufShrinkBytes = 64 * 1024;
inline constexpr std::size_t kMaxPooledConnContexts = 4096;
inline constexpr std::size_t kNodeQueueRetainSlots = 256;
inline constexpr std::size_t kMaxPooledMemBufferNodes = 1024;
inline constexpr std::size_t kMaxPooledNodeBytes = 256 * 1024;
inline constexpr std::size_t kIoUringBufRingEntries = 256;
inline constexpr std::size_t kIoUringBufRingBufferSize = 16 * 1024;
#else
// ---- ECO / LOW-RAM MODE (minimal RSS like Chttp-web, fast & stable RPS) -----
inline constexpr bool kPerformanceMode = false;
inline constexpr std::size_t kSlabRegionBytes = 16 * 1024;
inline constexpr std::size_t kSlabMaxPooledBlockSize = 16 * 1024;
inline constexpr int kEpollInitEventListSize = 64;
inline constexpr std::size_t kEpollMaxEventListSize = 1024;
inline constexpr int kEpollSpinIters = 0;
inline constexpr std::size_t kMsgBufferDefaultLen = 512;
inline constexpr std::size_t kMsgBufferShrinkMinBytes = 4 * 1024;
inline constexpr std::size_t kWriteHighWaterMarkBytes = 32 * 1024;
inline constexpr std::size_t kOutBufShrinkBytes = 2 * 1024;
inline constexpr std::size_t kMaxPooledConnContexts = 32;
inline constexpr std::size_t kNodeQueueRetainSlots = 8;
inline constexpr std::size_t kMaxPooledMemBufferNodes = 32;
inline constexpr std::size_t kMaxPooledNodeBytes = 16 * 1024;
inline constexpr std::size_t kIoUringBufRingEntries = 32;
inline constexpr std::size_t kIoUringBufRingBufferSize = 4 * 1024;
#endif

#if ULTRANTOR_SECURITY_MODE
// ---- HARDENED SECURITY MODE -------------------------------------------------
inline constexpr bool kSecurityMode = true;
inline constexpr std::size_t kDefaultMaxStartLineBytes = 4096;
inline constexpr std::size_t kDefaultMaxHeaderBytes = 16 * 1024;
inline constexpr std::size_t kDefaultMaxHeadersCount = 64;
inline constexpr std::size_t kDefaultMaxBodyBytes = 1 * 1024 * 1024;
inline constexpr bool kDefaultRequireHostHttp11 = true;
inline constexpr bool kDefaultValidateAbsoluteFormHost = true;
inline constexpr std::uint64_t kDefaultHeaderTimeoutMs = 10000;
inline constexpr std::uint64_t kDefaultRequestTimeoutMs = 30000;
inline constexpr std::size_t kDefaultMaxTotalPartialBytes = 32 * 1024 * 1024;
#else
// ---- LEAN / SECURITY-OFF MODE (zero overhead on trusted/benchmark paths) ----
inline constexpr bool kSecurityMode = false;
inline constexpr std::size_t kDefaultMaxStartLineBytes = 8192;
inline constexpr std::size_t kDefaultMaxHeaderBytes = 32 * 1024;
inline constexpr std::size_t kDefaultMaxHeadersCount = 128;
inline constexpr std::size_t kDefaultMaxBodyBytes = 16 * 1024 * 1024;
inline constexpr bool kDefaultRequireHostHttp11 = false;
inline constexpr bool kDefaultValidateAbsoluteFormHost = false;
inline constexpr std::uint64_t kDefaultHeaderTimeoutMs = 0;
inline constexpr std::uint64_t kDefaultRequestTimeoutMs = 0;
inline constexpr std::size_t kDefaultMaxTotalPartialBytes = 0;
#endif

}  // namespace config
}  // namespace ultrantor
