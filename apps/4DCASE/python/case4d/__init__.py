"""case4d — Python client for 4D CASE (13STUDIO).

Talks to a running 4D CASE over its local JSON-RPC port (default 47400).
Every app command is available as a method; dots become underscores:

    import case4d
    app = case4d.connect()
    app.sketch_begin(plane="XY")
    app.sketch_rect(w=40, h=20)
    app.sketch_finish()
    app.extrude(dist=10)
    app.fillet(r=2)
    app.export(path="part.step")

Add-ins: put a folder with manifest.json + main.py in 4D_CASE/addins and run
it from Scripts and Add-Ins (Shift+S). See addins/HelloCube for an example.
Standard library only.
"""
import json
import os
import socket
import itertools
import time

__version__ = "0.2.6"
DEFAULT_PORT = int(os.environ.get("CASE4D_PORT", "47400"))


class Case4DError(RuntimeError):
    pass


SLOW = {"drawing", "import", "export.parts", "part", "asm.check", "asm.sweep", "asm.bake", "view.film", "export", "doc.open", "doc.save", "feature.add", "mesh.split", "combine", "body.list"}   # may take minutes on big models


class Client:
    def __init__(self, host="127.0.0.1", port=DEFAULT_PORT, timeout=130.0):
        self.host, self.port, self.timeout = host, port, timeout
        self._sock = None
        self._buf = b""
        self._ids = itertools.count(1)

    # ------------------------------------------------------------ transport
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
                raise Case4DError("connection closed by 4D CASE")
            buf += chunk
        line, self._buf = bytes(buf).split(b"\n", 1)
        return line

    def call(self, method, **params):
        """Call any 4D CASE command, e.g. call("feature.list")."""
        self._connect()
        rid = next(self._ids)
        msg = json.dumps({"jsonrpc": "2.0", "id": rid, "method": method, "params": params}) + "\n"
        self._sock.settimeout(1810 if method in SLOW else self.timeout)
        try:
            self._sock.sendall(msg.encode("utf-8"))
            resp = json.loads(self._line().decode("utf-8"))
        except BaseException:           # time is up or interrupted: a late answer must not be taken for the next one
            self.close()
            raise
        if "error" in resp:
            raise Case4DError(resp["error"].get("message", "error"))
        return resp.get("result")

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)
        method = name.replace("__", ".").replace("_", ".") if "." not in name else name
        # common method names keep their underscores-free form (box, extrude ...)
        def fn(**params):
            try:
                return self.call(method, **params)
            except Case4DError as e:
                if "unknown method" in str(e) and "." in method:
                    # e.g. sketch_begin -> sketch.begin already tried; try last-dot variant
                    alt = name.replace("_", ".", 1)
                    if alt != method:
                        return self.call(alt, **params)
                raise
        fn.__name__ = name
        return fn

    # ------------------------------------------------------------ helpers
    def methods(self):
        return self.call("help")

    def events(self, interval=0.25):
        """Generator of UI events (add-in command clicks)."""
        while True:
            for ev in self.call("events.poll") or []:
                yield ev
            time.sleep(interval)

    def add_command(self, id, label):
        return self.call("ui.addCommand", id=id, label=label)


def connect(host="127.0.0.1", port=None, retries=20):
    """Connect to a running 4D CASE (waits up to ~10 s for it to start)."""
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
    raise Case4DError("4D CASE is not running on %s:%d (%s)" % (host, port, last))
