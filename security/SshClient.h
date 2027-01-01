#pragma once
#ifdef ULTRANTOR_HAS_SSH
#include <libssh/libssh.h>
#include <memory>
#include <stdexcept>
#include <string>

namespace ultrantor::security
{
// Blocking session. Use a worker thread. The native handle is borrowed.
class SshClient
{
    struct Release
    {
        void operator()(ssh_session s) const noexcept
        {
            if (ssh_is_connected(s))
                ssh_disconnect(s);
            ssh_free(s);
        }
    };
    std::unique_ptr<ssh_session_struct, Release> session_{ssh_new()};
  public:
    SshClient(const std::string &host, unsigned port, const std::string &user,
              const std::string &knownHosts, long timeoutSeconds = 10)
    {
        auto valid = [](const std::string &s) {
            return !s.empty() && s.find('\0') == std::string::npos;
        };
        if (!valid(host) || !valid(user) || !valid(knownHosts) ||
            !port || port > 65535 || timeoutSeconds <= 0)
            throw std::invalid_argument("Invalid SSH connection settings");
        auto s = session_.get();
        int config = 0;
        if (!s || ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &config) ||
            ssh_options_set(s, SSH_OPTIONS_HOST, host.c_str()) ||
            ssh_options_set(s, SSH_OPTIONS_PORT, &port) ||
            ssh_options_set(s, SSH_OPTIONS_USER, user.c_str()) ||
            ssh_options_set(s, SSH_OPTIONS_KNOWNHOSTS, knownHosts.c_str()) ||
            ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &timeoutSeconds) ||
            ssh_connect(s) != SSH_OK)
            throw std::runtime_error("SSH connection failed");
        if (ssh_session_is_known_server(s) != SSH_KNOWN_HOSTS_OK)
            throw std::runtime_error("Untrusted SSH host key");
        if (ssh_userauth_publickey_auto(s, nullptr, nullptr) != SSH_AUTH_SUCCESS)
            throw std::runtime_error("SSH public key authentication failed");
    }

    ssh_session nativeHandle() const noexcept { return session_.get(); }
};
}
#endif
