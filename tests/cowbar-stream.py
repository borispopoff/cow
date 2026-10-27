"""Exercise the relay against a fragmented and reconnecting status peer."""
import json
import os
import select
import signal
import socket
import subprocess
import sys
import tempfile


def read_line(stream):
    result = bytearray()
    while not result.endswith(b"\n"):
        assert select.select([stream], [], [], 5)[0], "relay timed out"
        chunk = os.read(stream.fileno(), 1)
        assert chunk, "relay exited"
        result.extend(chunk)
    return bytes(result)


with tempfile.TemporaryDirectory(prefix="cowbar-stream-") as directory:
    path = directory + "/status"
    config = directory + "/config"
    open(config, "w").close()
    with socket.socket(socket.AF_UNIX) as server:
        server.bind(path)
        server.listen()
        server.settimeout(5)
        env = dict(os.environ, COW_STATUS_SOCKET=path)
        process = subprocess.Popen([sys.argv[1], "-c", config], env=env,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            peer, _ = server.accept()
            with peer:
                peer.sendall(b'{"sequence":')
                process.send_signal(signal.SIGHUP)
                assert b"configuration reloaded" in read_line(process.stderr)
                assert not select.select([process.stdout], [], [], 0.05)[0]
                peer.sendall(b'1}\n{"sequence":2}\n{"incomplete":')
                assert json.loads(read_line(process.stdout)) == {"sequence": 1}
                assert json.loads(read_line(process.stdout)) == {"sequence": 2}
            peer, _ = server.accept()
            with peer:
                peer.sendall(b'{"sequence":3}\n')
                assert json.loads(read_line(process.stdout)) == {"sequence": 3}
                # An overlong unfinished line must be discarded and reconnect.
                try:
                    peer.sendall(b"x" * (16 * 1024 * 1024 + 2))
                except BrokenPipeError:
                    pass
            peer, _ = server.accept()
            with peer:
                peer.sendall(b'{"sequence":4}\n')
                assert json.loads(read_line(process.stdout)) == {"sequence": 4}
            assert process.poll() is None
        finally:
            process.terminate()
            process.wait(timeout=5)
            process.stdout.close()
            process.stderr.close()
