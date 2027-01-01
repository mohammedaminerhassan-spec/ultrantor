#include <ultrantor/security/SshClient.h>
#include <iostream>
#include <string_view>

int main(int argc, char **argv)
{
    if (argc != 4)
        return 2;
    const bool reject = std::string_view(argv[3]) == "reject";
    try
    {
        ultrantor::security::SshClient client("127.0.0.1", std::stoul(argv[1]),
                                              "fixture", argv[2], 5);
        return !reject && ssh_is_connected(client.nativeHandle()) ? 0 : 1;
    }
    catch (const std::runtime_error &error)
    {
        std::cerr << error.what() << '\n';
        return reject && std::string_view(error.what()) == "Untrusted SSH host key" ? 0 : 1;
    }
}
