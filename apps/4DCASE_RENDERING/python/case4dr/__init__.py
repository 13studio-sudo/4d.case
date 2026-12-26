"""case4dr — Python client for 4D CASE RENDERING (13STUDIO).

Talks to a running 4D CASE RENDERING over its local JSON-RPC port (default 47410).
Every app command is a method (dots or underscores):

    import case4dr
    app = case4dr.connect()
    app.call("studio.set", name="Zebra Light Room")
    app.light_add(type="strip", azimuth=150, elevation=25, intensity=18)
    print(app.scene_get())

Standard library only.
"""
import itertools
import json
import os
import socket
import time

__version__ = "0.3.0"
DEFAULT_PORT = int(os.environ.get("CASE4DR_PORT", "47410"))


class Case4DRError(RuntimeError):
    pass


class Client:
    def __init__(self, host="127.0.0.1", port=DEFAULT_PORT, timeout=600.0):
        self.host, self.port, self.timeout = host, port, timeout
        self._sock = None
        self._buf = b""
        self._ids = itertools.count(1)

    def _connect(self):
        if self._sock is None:
            self._sock = socket.create_connection((self.host, self.port), timeout=self.timeout)

    def close(self):
        if self._sock:
            try:
                self._sock.close()
            finally:
                self._sock = None

    def call(self, method, **params):
        """Call any command, e.g. call("light.list")."""
        self._connect()
        rid = next(self._ids)
        msg = json.dumps({"jsonrpc": "2.0", "id": rid, "method": method, "params": params}) + "\n"
        self._sock.sendall(msg.encode("utf-8"))
        while b"\n" not in self._buf:
            chunk = self._sock.recv(65536)
            if not chunk:
                self.close()
                raise Case4DRError("connection closed by 4D CASE RENDERING")
            self._buf += chunk
        line, self._buf = self._buf.split(b"\n", 1)
        resp = json.loads(line.decode("utf-8"))
        if "error" in resp:
            raise Case4DRError(resp["error"].get("message", "error"))
        return resp.get("result")

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)
        method = name.replace("_", ".", 1) if "." not in name else name

        def fn(**params):
            return self.call(method, **params)
        fn.__name__ = name
        return fn


def connect(host="127.0.0.1", port=None, retries=20):
    """Connect to a running 4D CASE RENDERING (waits up to ~10 s for it to start)."""
    port = port or DEFAULT_PORT
    last = None
    for _ in range(retries):
        try:
            c = Client(host, port)
            c.call("app.status")
            return c
        except OSError as e:
            last = e
            time.sleep(0.5)
    raise Case4DRError("4D CASE RENDERING is not running on port %d (Settings > Integrations > Enable the API / MCP): %s" % (port, last))
