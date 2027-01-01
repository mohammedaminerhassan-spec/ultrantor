#pragma once
#ifdef USE_OPENSSL
#include <ultrantor/net/TLSPolicy.h>
#include <stdexcept>
#include <vector>

namespace ultrantor::security
{
inline TLSPolicyPtr webServerTls(const std::string &cert, const std::string &key)
{
    if (cert.empty() || key.empty() || cert.find('\0') != std::string::npos ||
        key.find('\0') != std::string::npos)
        throw std::invalid_argument("TLS certificate and key paths required");
    auto p = TLSPolicy::defaultServerPolicy(cert, key);
#ifdef USE_HTTP2
    p->setAlpnProtocols(std::vector<std::string>{"h2", "http/1.1"});
#else
    p->setAlpnProtocols(std::vector<std::string>{"http/1.1"});
#endif
    return p;
}

inline TLSPolicyPtr webClientTls(const std::string &hostname, bool h2 = false)
{
    if (hostname.empty() || hostname.find('\0') != std::string::npos)
        throw std::invalid_argument("TLS hostname required");
#ifndef USE_HTTP2
    if (h2)
        throw std::invalid_argument("HTTP/2 disabled");
#endif
    auto p = TLSPolicy::defaultClientPolicy(hostname);
    p->setAlpnProtocols(std::vector<std::string>{h2 ? "h2" : "http/1.1"});
    return p;
}
}
#endif
