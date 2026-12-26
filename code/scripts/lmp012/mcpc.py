"""mcpc.py - a tiny MCP stdio client for the 4D CASE MCP server (python/mcp/case4d_mcp.py).

Every model command goes through the MCP server's `command` tool (not the raw socket), is timed, and is logged to
logs/mcp_calls.jsonl. A failed call raises McpError, so a build stops at the first failed action.

    from mcpc import M
    m = M()                                   # spawns the MCP server, initialises it
    m.cmd('box', w=10, d=10, h=10)            # -> result dict
    m.tool('screenshot', view='iso')          # any MCP tool
    m.shot('screens/01.png', view='iso')      # screenshot saved to a file
"""
import base64
import json
import os
import subprocess
import sys
import time

ROOT = os.environ.get("CASE4D_ROOT", r"C:\4DCASE")
PROJ = os.environ.get("LMP_PROJ", os.getcwd())


class McpError(RuntimeError):
    pass


class M:
    def __init__(self, root=ROOT, log=None):
        self.root = root
        self.log = open(log or os.path.join(PROJ, "logs", "mcp_calls.jsonl"), "a", encoding="utf-8")
        env = dict(os.environ, CASE4D_PORT=os.environ.get("CASE4D_PORT", "47800"), CASE4D_ROOT=root,
                   PYTHONIOENCODING="utf-8")
        self.p = subprocess.Popen([sys.executable, os.path.join(root, "python", "mcp", "case4d_mcp.py")],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env, bufsize=0)
        self.n = 0
        self.calls = 0
        self.failed = 0
        self._rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                 "clientInfo": {"name": "lmp_base-builder", "version": "0.1"}})
        self._send({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def _send(self, obj):
        self.p.stdin.write((json.dumps(obj) + "\n").encode("utf-8"))
        self.p.stdin.flush()

    def _rpc(self, method, params):
        self.n += 1
        self._send({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params})
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise McpError("MCP server closed")
            msg = json.loads(line)
            if msg.get("id") == self.n:
                if "error" in msg:
                    raise McpError(json.dumps(msg["error"]))
                return msg["result"]

    def tool(self, name, **args):
        t0 = time.time()
        res = self._rpc("tools/call", {"name": name, "arguments": args})
        dt = time.time() - t0
        self.calls += 1
        err = bool(res.get("isError"))
        texts = [c.get("text", "") for c in res.get("content", []) if c.get("type") == "text"]
        rec = {"t": round(t0, 3), "ms": int(dt * 1000), "tool": name,
               "args": args if name != "command" else {"method": args.get("method"), "params": args.get("params")},
               "error": err, "text": (texts[0][:400] if texts else "")}
        self.log.write(json.dumps(rec, default=str) + "\n")
        self.log.flush()
        if err:
            self.failed += 1
            raise McpError(f"{name} {args.get('method', '')}: {texts[0] if texts else res}")
        return res

    def cmd(self, method, **params):
        res = self.tool("command", method=method, params=params)
        for c in res.get("content", []):
            if c.get("type") == "text":
                try:
                    return json.loads(c["text"])
                except ValueError:
                    return c["text"]
        return res

    def shot(self, path, **args):
        res = self.tool("screenshot", **args)
        for c in res.get("content", []):
            if c.get("type") == "image":
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "wb") as f:
                    f.write(base64.b64decode(c["data"]))
                return path
        raise McpError("screenshot returned no image")

    def close(self):
        try:
            self.p.stdin.close()
            self.p.wait(3)
        except Exception:
            self.p.kill()


if __name__ == "__main__":
    m = M()
    print(json.dumps(m.cmd(sys.argv[1], **json.loads(sys.argv[2] if len(sys.argv) > 2 else "{}")), indent=1)[:4000])
