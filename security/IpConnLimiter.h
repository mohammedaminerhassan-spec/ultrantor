#pragma once

// ============================================================================
// Bounded Per-IP Connection Limiter (DoS Protection)
// Ported from Chttp-web for ultrantor::security.
// Uses SipHash-2-4 to resist hash-collision attacks + 16 cache-line shards.
// When ULTRANTOR_SECURITY_MODE=0, compiles to a zero-overhead always-allow stub.
// ============================================================================

#include <ultrantor/security/SipHash.h>
#include <ultrantor/utils/Config.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace ultrantor
{
namespace security
{

#if ULTRANTOR_SECURITY_MODE

class IpConnLimiter
{
  public:
    static constexpr std::size_t kShards = 16;

    explicit IpConnLimiter(std::uint32_t maxConnsPerIp = 64,
                           std::size_t maxTrackedIps = 65536) noexcept
        : maxPerIp_(maxConnsPerIp),
          maxPerShard_(maxTrackedIps >= kShards ? maxTrackedIps / kShards : 1)
    {
    }

    [[nodiscard]] bool tryAcquire(std::string_view ip) noexcept
    {
        if (maxPerIp_ == 0)
            return false;
        const std::uint64_t h = siphash24(ip);
        Shard &s = shards_[h & (kShards - 1)];
        std::lock_guard<std::mutex> lock(s.mu);
        auto it = s.counts.find(ip);
        if (it == s.counts.end())
        {
            if (ULTRANTOR_UNLIKELY(s.counts.size() >= maxPerShard_))
                return false;
            s.counts.emplace(std::string(ip), 1u);
            return true;
        }
        if (it->second >= maxPerIp_)
            return false;
        ++it->second;
        return true;
    }

    void release(std::string_view ip) noexcept
    {
        const std::uint64_t h = siphash24(ip);
        Shard &s = shards_[h & (kShards - 1)];
        std::lock_guard<std::mutex> lock(s.mu);
        auto it = s.counts.find(ip);
        if (it == s.counts.end())
            return;
        if (it->second <= 1)
        {
            s.counts.erase(it);
        }
        else
        {
            --it->second;
        }
    }

    [[nodiscard]] std::uint32_t current(std::string_view ip) const noexcept
    {
        const std::uint64_t h = siphash24(ip);
        const Shard &s = shards_[h & (kShards - 1)];
        std::lock_guard<std::mutex> lock(s.mu);
        auto it = s.counts.find(ip);
        return it == s.counts.end() ? 0u : it->second;
    }

    [[nodiscard]] std::size_t trackedIps() const noexcept
    {
        std::size_t total = 0;
        for (const auto &s : shards_)
        {
            std::lock_guard<std::mutex> lock(s.mu);
            total += s.counts.size();
        }
        return total;
    }

  private:
    struct TransparentEq
    {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept
        {
            return a == b;
        }
    };

    struct alignas(config::kCacheLineSize) Shard
    {
        mutable std::mutex mu;
        std::unordered_map<std::string,
                           std::uint32_t,
                           SecureStringHash,
                           TransparentEq>
            counts;
    };

    std::uint32_t maxPerIp_;
    std::size_t maxPerShard_;
    std::array<Shard, kShards> shards_;
};

#else  // ULTRANTOR_SECURITY_MODE == 0 (zero-overhead stub)

class IpConnLimiter
{
  public:
    explicit IpConnLimiter(std::uint32_t = 0, std::size_t = 0) noexcept {}
    [[nodiscard]] ULTRANTOR_FORCE_INLINE bool tryAcquire(
        std::string_view) noexcept
    {
        return true;
    }
    ULTRANTOR_FORCE_INLINE void release(std::string_view) noexcept {}
    [[nodiscard]] ULTRANTOR_FORCE_INLINE std::uint32_t current(
        std::string_view) const noexcept
    {
        return 0u;
    }
    [[nodiscard]] ULTRANTOR_FORCE_INLINE std::size_t trackedIps() const noexcept
    {
        return 0u;
    }
};

#endif  // ULTRANTOR_SECURITY_MODE

}  // namespace security
}  // namespace ultrantor
