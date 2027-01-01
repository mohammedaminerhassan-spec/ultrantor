"""CI-only loopback fixture. No commands, shells or forwarding."""
import socket
import subprocess
import sys
import tempfile
from pathlib import Path

import paramiko


class Session(paramiko.ServerInterface):
    attempted = False

    def get_allowed_auths(self, username):
        return "publickey"

    def check_auth_publickey(self, username, key):
        self.attempted = True
        if username == "fixture" and key == client_key:
            return paramiko.AUTH_SUCCESSFUL
        return paramiko.AUTH_FAILED


client_key = paramiko.ECDSAKey.generate()
server_key = paramiko.ECDSAKey.generate()
with tempfile.TemporaryDirectory() as directory, socket.socket() as listener:
    private = Path(directory) / "id"
    client_key.write_private_key_file(str(private))
    subprocess.run(["ssh-add", str(private)], check=True)
    listener.bind(("127.0.0.1", 0))
    listener.settimeout(8)
    listener.listen()
    port = listener.getsockname()[1]
    hosts = Path(directory) / "known_hosts"
    for mode, expected in [("accept", server_key), ("reject", paramiko.ECDSAKey.generate())]:
        hosts.write_text(f"[127.0.0.1]:{port} {expected.get_name()} {expected.get_base64()}\n")
        session = Session()
        with subprocess.Popen([sys.argv[1], str(port), str(hosts), mode]) as process:
            channel, _ = listener.accept()
            with channel, paramiko.Transport(channel) as transport:
                transport.add_server_key(server_key)
                transport.start_server(server=session)
                if process.wait(timeout=8) or session.attempted != (mode == "accept"):
                    raise RuntimeError(f"SSH host verification failed in {mode} case")
