#pragma once
#ifdef ULTRANTOR_HAS_ARGON2
#include <sodium.h>
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ultrantor::security
{
// Run on a bounded worker pool, outside the networking event loop.
class PasswordHash
{
    static void init()
    {
        static const int ready = sodium_init();
        if (ready < 0)
            throw std::runtime_error("libsodium initialization failed");
    }
  public:
    static std::string hash(std::string_view password)
    {
        init();
        std::array<char, crypto_pwhash_STRBYTES> encoded{};
        if (crypto_pwhash_str_alg(encoded.data(), password.empty() ? "" : password.data(),
                password.size(), crypto_pwhash_OPSLIMIT_INTERACTIVE,
                crypto_pwhash_MEMLIMIT_INTERACTIVE, crypto_pwhash_ALG_ARGON2ID13))
            throw std::runtime_error("Argon2id hashing failed");
        return encoded.data();
    }

    // encoded must come from the application's trusted password database.
    static bool verify(const std::string &encoded, std::string_view password)
    {
        init();
        return encoded.starts_with("$argon2id$") &&
               encoded.size() < crypto_pwhash_STRBYTES &&
               encoded.find('\0') == std::string::npos &&
               crypto_pwhash_str_verify(encoded.c_str(),
                   password.empty() ? "" : password.data(), password.size()) == 0;
    }
};
}
#endif
