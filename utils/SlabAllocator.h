#pragma once

#include <ultrantor/utils/Config.h>

#if defined(__has_include) && __has_include(<bit>) && \
    (__cplusplus >= 202002L || (defined(_MSVC_LANG) && _MSVC_LANG >= 202002L))
#include <bit>
#define ULTRANTOR_SLAB_HAS_BIT 1
#endif
#include <cstddef>
#include <new>

namespace ultrantor
{

class SlabAllocator final
{
  public:
    static constexpr std::size_t kMinBlockSize = 16;
    static constexpr std::size_t kMaxPooledBlockSize =
        config::kSlabMaxPooledBlockSize;
    static constexpr std::size_t kRegionBytes = config::kSlabRegionBytes;
    static_assert(kRegionBytes >= kMaxPooledBlockSize,
                  "SlabAllocator: kRegionBytes must be >= kMaxPooledBlockSize");

    static void *allocate(std::size_t bytes)
    {
        if (bytes > kMaxPooledBlockSize)
        {
            return ::operator new[](bytes != 0 ? bytes : 1);
        }
        const std::size_t classBytes =
            bytes < kMinBlockSize ? kMinBlockSize : classSizeOf(bytes);
        if (retired_)
            return ::operator new[](classBytes);
        Tls &t = tls();
        void *&head = t.freeLists[classIndexOf(classBytes)];
        if (head != nullptr)
        {
            void *const block = head;
            head = *static_cast<void **>(block);
            t.cachedBytes -= classBytes;
            return block;
        }
        return ::operator new[](classBytes);
    }

    // CONTRACT: `bytes` MUST be the exact size originally passed to
    // allocate() for this block, and the block must never be freed with
    // operator delete. The size class is recomputed from `bytes` (it is
    // not stored in the block); a mismatch would push the block onto the
    // wrong free list and later hand out an undersized block. Each block is individually owned so it can
    // outlive its allocating thread and be released on another thread.
    static void deallocate(void *ptr, std::size_t bytes) noexcept
    {
        if (ptr == nullptr)
        {
            return;
        }
        if (bytes > kMaxPooledBlockSize)
        {
            ::operator delete[](ptr);
            return;
        }
        const std::size_t classBytes =
            bytes < kMinBlockSize ? kMinBlockSize : classSizeOf(bytes);
        if (retired_ || tls().cachedBytes > kRegionBytes - classBytes)
        {
            ::operator delete[](ptr);
            return;
        }
        Tls &t = tls();
        t.cachedBytes += classBytes;
        void *&head = t.freeLists[classIndexOf(classBytes)];
        *static_cast<void **>(ptr) = head;
        head = ptr;
    }

  private:
    SlabAllocator() = delete;

    static_assert((kMaxPooledBlockSize & (kMaxPooledBlockSize - 1)) == 0);
    static constexpr std::size_t kNumClasses = [] {
        std::size_t count = 1;
        for (auto n = kMaxPooledBlockSize; n > kMinBlockSize; n >>= 1)
            ++count;
        return count;
    }();
    // Other thread-local destructors may still release buffers after Tls.
    inline static thread_local bool retired_ = false;

    struct Tls
    {
        void *freeLists[kNumClasses] = {nullptr};
        std::size_t cachedBytes = 0;
        ~Tls()
        {
            retired_ = true;
            for (auto &head : freeLists)
            {
                while (head)
                {
                    void *block = head;
                    head = *static_cast<void **>(block);
                    ::operator delete[](block);
                }
            }
        }
    };

    static Tls &tls() noexcept
    {
        static thread_local Tls t;
        return t;
    }

    static std::size_t classSizeOf(std::size_t bytes) noexcept
    {
#ifdef ULTRANTOR_SLAB_HAS_BIT
        return std::bit_ceil<std::size_t>(bytes);
#else
        std::size_t v = bytes - 1;
        v |= v >> 1;
        v |= v >> 2;
        v |= v >> 4;
        v |= v >> 8;
        v |= v >> 16;
        return v + 1;
#endif
    }

    static std::size_t classIndexOf(std::size_t classBytes) noexcept
    {
#ifdef ULTRANTOR_SLAB_HAS_BIT
        return std::countr_zero(classBytes) - 4;
#else
        std::size_t idx = 0;
        std::size_t v = classBytes >> 4;
        while ((v & 1u) == 0u)
        {
            v >>= 1;
            ++idx;
        }
        return idx;
#endif
    }
};

}