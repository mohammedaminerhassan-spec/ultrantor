#pragma once

// ============================================================================
// ultrantor::json::FastJson — Zero-Malloc yyjson DOM Parser & Writer Wrapper
// Ported from Chttp-web's yyjson_wrapper.hpp.
// Enabled via CMake option ULTRANTOR_ENABLE_FAST_JSON=ON.
// ============================================================================

#include <ultrantor/utils/Config.h>

#if ULTRANTOR_ENABLE_FAST_JSON

#include <yyjson.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ultrantor
{
namespace json
{

class YyJsonDoc
{
  public:
    YyJsonDoc() noexcept = default;
    explicit YyJsonDoc(yyjson_doc *doc) noexcept : doc_(doc) {}
    ~YyJsonDoc() noexcept
    {
        if (doc_)
            yyjson_doc_free(doc_);
    }

    YyJsonDoc(const YyJsonDoc &) = delete;
    YyJsonDoc &operator=(const YyJsonDoc &) = delete;

    YyJsonDoc(YyJsonDoc &&other) noexcept : doc_(other.doc_)
    {
        other.doc_ = nullptr;
    }
    YyJsonDoc &operator=(YyJsonDoc &&other) noexcept
    {
        if (this != &other)
        {
            if (doc_)
                yyjson_doc_free(doc_);
            doc_ = other.doc_;
            other.doc_ = nullptr;
        }
        return *this;
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE explicit operator bool() const noexcept
    {
        return doc_ != nullptr;
    }
    [[nodiscard]] ULTRANTOR_FORCE_INLINE yyjson_doc *get() const noexcept
    {
        return doc_;
    }
    [[nodiscard]] ULTRANTOR_FORCE_INLINE yyjson_val *root() const noexcept
    {
        return doc_ ? yyjson_doc_get_root(doc_) : nullptr;
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE static YyJsonDoc parse(
        std::string_view sv) noexcept
    {
        return YyJsonDoc(yyjson_read(sv.data(), sv.size(), 0));
    }

    // Zero-malloc parse using caller-supplied stack/arena buffer.
    [[nodiscard]] ULTRANTOR_FORCE_INLINE static YyJsonDoc parseWithPool(
        std::string_view sv,
        void *poolBuf,
        std::size_t poolSize) noexcept
    {
        yyjson_alc alc;
        if (!yyjson_alc_pool_init(&alc, poolBuf, poolSize))
            return {};
        return YyJsonDoc(yyjson_read_opts(
            const_cast<char *>(sv.data()), sv.size(), 0, &alc, nullptr));
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE std::string_view getStr(
        const char *key) const noexcept
    {
        yyjson_val *r = root();
        if (!r)
            return {};
        yyjson_val *v = yyjson_obj_get(r, key);
        if (!v || !yyjson_is_str(v))
            return {};
        return {yyjson_get_str(v), yyjson_get_len(v)};
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE std::int64_t getInt(
        const char *key,
        std::int64_t def = 0) const noexcept
    {
        yyjson_val *r = root();
        if (!r)
            return def;
        yyjson_val *v = yyjson_obj_get(r, key);
        return (v && yyjson_is_int(v)) ? yyjson_get_sint(v) : def;
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE bool getBool(
        const char *key,
        bool def = false) const noexcept
    {
        yyjson_val *r = root();
        if (!r)
            return def;
        yyjson_val *v = yyjson_obj_get(r, key);
        return (v && yyjson_is_bool(v)) ? yyjson_get_bool(v) : def;
    }

  private:
    yyjson_doc *doc_{nullptr};
};

class YyJsonMutDoc
{
  public:
    YyJsonMutDoc() noexcept : doc_(yyjson_mut_doc_new(nullptr)) {}
    YyJsonMutDoc(void *poolBuf, std::size_t poolSize) noexcept
    {
        if (yyjson_alc_pool_init(&alc_, poolBuf, poolSize))
        {
            doc_ = yyjson_mut_doc_new(&alc_);
        }
    }
    ~YyJsonMutDoc() noexcept
    {
        if (doc_)
            yyjson_mut_doc_free(doc_);
    }

    YyJsonMutDoc(const YyJsonMutDoc &) = delete;
    YyJsonMutDoc &operator=(const YyJsonMutDoc &) = delete;

    [[nodiscard]] ULTRANTOR_FORCE_INLINE explicit operator bool() const noexcept
    {
        return doc_ != nullptr;
    }
    [[nodiscard]] ULTRANTOR_FORCE_INLINE yyjson_mut_doc *get() const noexcept
    {
        return doc_;
    }

    ULTRANTOR_FORCE_INLINE yyjson_mut_val *createObj() noexcept
    {
        yyjson_mut_val *obj = yyjson_mut_obj(doc_);
        yyjson_mut_doc_set_root(doc_, obj);
        return obj;
    }

    bool addStrCopy(yyjson_mut_val *obj, const char *k, const char *v) noexcept
    {
        if (!doc_ || !obj || !k || !v)
            return false;
        auto *key = yyjson_mut_strcpy(doc_, k);
        auto *val = yyjson_mut_strcpy(doc_, v);
        return key && val && yyjson_mut_obj_add(obj, key, val);
    }

    ULTRANTOR_FORCE_INLINE bool addStr(yyjson_mut_val *obj,
                                       const char *k,
                                       const char *v) noexcept
    {
        return yyjson_mut_obj_add_str(doc_, obj, k, v);
    }
    ULTRANTOR_FORCE_INLINE void addInt(yyjson_mut_val *obj,
                                       const char *k,
                                       std::int64_t v) noexcept
    {
        yyjson_mut_obj_add_sint(doc_, obj, k, v);
    }
    ULTRANTOR_FORCE_INLINE void addBool(yyjson_mut_val *obj,
                                        const char *k,
                                        bool v) noexcept
    {
        yyjson_mut_obj_add_bool(doc_, obj, k, v);
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE char *write(
        std::size_t &outLen) const noexcept
    {
        return yyjson_mut_write(doc_, 0, &outLen);
    }

    [[nodiscard]] ULTRANTOR_FORCE_INLINE char *writeWithPool(
        std::size_t &outLen,
        void *poolBuf,
        std::size_t poolSize) const noexcept
    {
        yyjson_alc walc;
        if (!yyjson_alc_pool_init(&walc, poolBuf, poolSize))
            return nullptr;
        return yyjson_mut_write_opts(doc_, 0, &walc, &outLen, nullptr);
    }

  private:
    yyjson_alc alc_{};
    yyjson_mut_doc *doc_{nullptr};
};

}  // namespace json
}  // namespace ultrantor

#endif  // ULTRANTOR_ENABLE_FAST_JSON
