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

__version__ = "0.2.8"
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
        if self._sock is not None:      # the app was closed or started again since the last call: connect again
            try:
                self._sock.settimeout(0)
                if self._sock.recv(1, socket.MSG_PEEK) == b"":
                    self.close()
            except BlockingIOError:
                pass
            except OSError:
                self.close()
        if self._sock is not None:
            self._sock.settimeout(self.timeout)
        else:
            self._sock = socket.create_connection((self.host, self.port), timeout=self.timeout)

    def close(self):
        if self._sock:
            try:
                self._sock.close()
            finally:
                self._sock, self._buf = None, b""

    def _line(self):
        buf = bytearray(self._buf)
        while b"\n" not in buf[-65536:]:
            chunk = self._sock.recv(65536)
            if not chunk:
                raise Case4DRError("connection closed by 4D CASE RENDERING")
            buf += chunk
        line, self._buf = bytes(buf).split(b"\n", 1)
        return line

    def call(self, method, **params):
        """Call any command, e.g. call("light.list")."""
        self._connect()
        rid = next(self._ids)
        msg = json.dumps({"jsonrpc": "2.0", "id": rid, "method": method, "params": params}) + "\n"
        try:
            self._sock.sendall(msg.encode("utf-8"))
            resp = json.loads(self._line().decode("utf-8"))
        except BaseException:           # time is up or interrupted: a late answer must not be taken for the next one
            self.close()
            raise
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
    raise Case4DRError("4D CASE RENDERING is not running on port %d (open the app, then choose Claude or an open source model and a work folder in SETTINGS > Control): %s" % (port, last))
