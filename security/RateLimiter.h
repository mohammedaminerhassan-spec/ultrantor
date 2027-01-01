#pragma once

// ============================================================================
// Lock-Free Token Bucket Rate Limiter (Zero-Allocation, Wait-Free Read Check)
// Ported from Chttp-web for ultrantor::security.
// When ULTRANTOR_SECURITY_MODE=0, compiles to a zero-overhead always-allow stub.
// ============================================================================

#include <ultrantor/utils/Config.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>

namespace ultrantor
{
namespace security
{

#if ULTRANTOR_SECURITY_MODE

class alignas(config::kCacheLineSize) TokenBucketLimiter
{
  public:
    explicit TokenBucketLimiter(double ratePerSec, std::uint32_t burst) noexcept
    {
        configure(ratePerSec, burst);
    }

    void configure(double ratePerSec, std::uint32_t burst) noexcept
    {
        if (ratePerSec <= 0.0 || burst == 0)
        {
            nsPerToken_ = 0;
            burstNs_ = 0;
            nextFreeNs_.store(0, std::memory_order_release);
            return;
        }
        const double nsTok = 1e9 / ratePerSec;
        constexpr double kMaxNs =
            static_cast<double>((std::numeric_limits<std::int64_t>::max)() / 4);
        nsPerToken_ =
            (nsTok < 1.0)
                ? 1
                : (nsTok > kMaxNs ? static_cast<std::int64_t>(kMaxNs)
                                  : static_cast<std::int64_t>(nsTok));
        const double burstD =
            static_cast<double>(burst) * static_cast<double>(nsPerToken_);
        burstNs_ = burstD > kMaxNs ? static_cast<std::int64_t>(kMaxNs)
                                   : static_cast<std::int64_t>(burstD);
        const std::int64_t now = steadyNowNs();
        nextFreeNs_.store(now - burstNs_, std::memory_order_release);
    }

    [[nodiscard]] bool allow(std::uint32_t tokens = 1) noexcept
    {
        return allowAt(steadyNowNs(), tokens);
    }

    [[nodiscard]] bool allowAt(std::int64_t nowNs,
                               std::uint32_t tokens = 1) noexcept
    {
        if (ULTRANTOR_UNLIKELY(tokens == 0))
            return true;
        if (ULTRANTOR_UNLIKELY(nsPerToken_ <= 0))
            return false;
        if (ULTRANTOR_UNLIKELY(
                tokens > static_cast<std::uint64_t>(
                             (std::numeric_limits<std::int64_t>::max)() /
                             nsPerToken_)))
        {
            return false;
        }
        const std::int64_t costNs =
            static_cast<std::int64_t>(tokens) * nsPerToken_;
        if (ULTRANTOR_UNLIKELY(costNs > burstNs_))
            return false;

        const std::int64_t minLast = nowNs - burstNs_;
        std::int64_t oldLast = nextFreeNs_.load(std::memory_order_relaxed);
        for (;;)
        {
            const std::int64_t start = oldLast > minLast ? oldLast : minLast;
            if (start > (std::numeric_limits<std::int64_t>::max)() - costNs)
                return false;
            const std::int64_t updated = start + costNs;
            if (updated > nowNs)
                return false;
            if (nextFreeNs_.compare_exchange_weak(oldLast,
                                                  updated,
                                                  std::memory_order_acq_rel,
                                                  std::memory_order_relaxed))
            {
                return true;
            }
        }
    }

    [[nodiscard]] std::int64_t retryAfterNs(
        std::int64_t nowNs,
        std::uint32_t tokens = 1) const noexcept
    {
        if (tokens == 0)
            return 0;
        if (nsPerToken_ <= 0)
            return (std::numeric_limits<std::int64_t>::max)();
        if (tokens > static_cast<std::uint64_t>(
                         (std::numeric_limits<std::int64_t>::max)() /
                         nsPerToken_))
        {
            return (std::numeric_limits<std::int64_t>::max)();
        }
        const std::int64_t costNs =
            static_cast<std::int64_t>(tokens) * nsPerToken_;
        const std::int64_t minLast = nowNs - burstNs_;
        const std::int64_t oldLast =
            nextFreeNs_.load(std::memory_order_relaxed);
        const std::int64_t start = oldLast > minLast ? oldLast : minLast;
        if (start > (std::numeric_limits<std::int64_t>::max)() - costNs)
            return (std::numeric_limits<std::int64_t>::max)();
        const std::int64_t updated = start + costNs;
        return updated > nowNs ? (updated - nowNs) : 0;
    }

    [[nodiscard]] static std::int64_t steadyNowNs() noexcept
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

  private:
    std::int64_t nsPerToken_{0};
    std::int64_t burstNs_{0};
    alignas(config::kCacheLineSize) std::atomic<std::int64_t> nextFreeNs_{0};
};

#else  // ULTRANTOR_SECURITY_MODE == 0 (zero-overhead stub)

class TokenBucketLimiter
{
  public:
    explicit TokenBucketLimiter(double, std::uint32_t) noexcept {}
    void configure(double, std::uint32_t) noexcept {}
    [[nodiscard]] ULTRANTOR_FORCE_INLINE bool allow(
        std::uint32_t = 1) noexcept
    {
        return true;
    }
    [[nodiscard]] ULTRANTOR_FORCE_INLINE bool allowAt(
        std::int64_t,
        std::uint32_t = 1) noexcept
    {
        return true;
    }
    [[nodiscard]] ULTRANTOR_FORCE_INLINE std::int64_t retryAfterNs(
        std::int64_t,
        std::uint32_t = 1) const noexcept
    {
        return 0;
    }
};

#endif  // ULTRANTOR_SECURITY_MODE

}  // namespace security
}  // namespace ultrantor
