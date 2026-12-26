#!/usr/bin/env python3
"""open_model_chat.py - let an open source model on your own computer work with a 4D CASE app.

    python open_model_chat.py [--url http://127.0.0.1:11434/v1] [--model NAME] [--yes] [--env K=V] -- <MCP server command> [args]

It starts the MCP server of the app, gives its tools to the model, and runs the commands the model asks for.
The model server must speak the OpenAI chat API with tool calling: Ollama (port 11434), LM Studio (port 1234), llama.cpp and others.
Without --yes each command is shown first and waits for Enter. Standard library only.

    --list-models     print the models of the server and stop
    --list-tools      print the tools of the app and stop
    --once "text"     one request, then stop
    --think           let the model think first: much slower, for hard questions
"""
import argparse, json, os, re, subprocess, sys, threading, queue, urllib.error, urllib.request

SYSTEM = ("You work inside a 4D CASE app on the user's computer through the tools you are given. Use the tools to read the state before you "
          "change anything, take small steps, and check the result of each step. Never invent a result: if a tool fails, say what it said. "
          "Numbers about the design come from a tool, not from your own arithmetic. After a failure change the command, do not repeat it. "
          "Answer briefly in plain words.")
NO_WINDOW = 0x08000000 if os.name == "nt" else 0


class McpError(Exception):
    pass


class Mcp:
    """a small MCP client over stdio: newline-delimited JSON-RPC 2.0"""

    def __init__(self, command, env=None, timeout=600):
        self.timeout, self.n = timeout, 0
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                  env={**os.environ, "PYTHONIOENCODING": "utf-8", **(env or {})}, creationflags=NO_WINDOW)
        self.q = queue.Queue()
        threading.Thread(target=self._read, daemon=True).start()
        r = self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "4dcase-open-model-chat", "version": "1.0"}}, 60)
        self.server = r.get("serverInfo", {})
        self.send({"jsonrpc": "2.0", "method": "notifications/initialized"})

    def _read(self):
        for line in self.p.stdout:
            try:
                self.q.put(json.loads(line.decode("utf-8")))
            except ValueError:
                pass                                     # not a message
        self.q.put(None)

    def send(self, m):
        try:
            self.p.stdin.write((json.dumps(m) + "\n").encode("utf-8")); self.p.stdin.flush()
        except OSError:
            raise McpError("the MCP server of the app has stopped")

    def request(self, method, params, timeout=None):
        self.n += 1
        me = self.n
        self.send({"jsonrpc": "2.0", "id": me, "method": method, "params": params})
        while True:
            try:
                m = self.q.get(timeout=timeout or self.timeout)
            except queue.Empty:
                raise McpError("no answer to %s" % method)
            if m is None:
                raise McpError("the MCP server of the app has stopped")
            if "method" in m and "id" in m:              # a request of the server: only ping is known here
                self.send({"jsonrpc": "2.0", "id": m["id"], "result": {}} if m["method"] == "ping" else
                          {"jsonrpc": "2.0", "id": m["id"], "error": {"code": -32601, "message": "not supported"}})
            elif m.get("id") == me:
                if "error" in m:
                    raise McpError(m["error"].get("message", "error"))
                return m.get("result", {})

    def tools(self):
        out, cursor = [], None
        while True:
            r = self.request("tools/list", {"cursor": cursor} if cursor else {}, 60)
            out += r.get("tools", [])
            cursor = r.get("nextCursor")
            if not cursor:
                return out

    def call(self, name, args):
        r = self.request("tools/call", {"name": name, "arguments": args})
        text = []
        for c in r.get("content", []):
            text.append(c.get("text", "") if c.get("type") == "text" else "[%s: not shown to the model]" % c.get("type", "content"))
        return "\n".join(text) or "done", bool(r.get("isError"))

    def close(self):
        try:
            self.p.stdin.close(); self.p.wait(5)
        except (OSError, subprocess.TimeoutExpired):
            self.p.kill()


class Model:
    def __init__(self, url, name, key, think=False):
        self.url, self.name, self.key, self.think = url.rstrip("/"), name, key, think

    def http(self, path, body=None, timeout=900):
        q = urllib.request.Request(self.url + path, None if body is None else json.dumps(body).encode("utf-8"),
                                   {"Content-Type": "application/json", "Authorization": "Bearer " + self.key})
        try:
            with urllib.request.urlopen(q, timeout=timeout) as r:
                return json.load(r)
        except urllib.error.HTTPError as e:
            raise RuntimeError("the model server answered %d: %s" % (e.code, e.read().decode("utf-8", "replace")[:400]))
        except OSError as e:
            raise RuntimeError("no model server at %s (%s). Start Ollama or LM Studio first." % (self.url, getattr(e, "reason", e)))

    def models(self):
        return [m["id"] for m in self.http("/models", timeout=20).get("data", [])]

    def chat(self, messages, tools):
        b = {"model": self.name, "messages": messages, "stream": False}
        if tools:
            b["tools"] = tools
        if not self.think:                               # long thinking makes a small model forty times slower and no better here
            b["reasoning_effort"] = "none"
        try:
            r = self.http("/chat/completions", b)
        except RuntimeError as e:
            if self.think or "answered 4" not in str(e):
                raise
            self.think = True                            # a server or model that does not know this setting
            del b["reasoning_effort"]
            r = self.http("/chat/completions", b)
        return r["choices"][0]["message"]


def openai_tools(tools):
    """MCP tools as OpenAI functions. Function names allow letters, digits, _ and - only."""
    out, names = [], {}
    for t in tools:
        n = re.sub(r"[^A-Za-z0-9_-]", "_", t["name"])[:64]
        if n in ("tool_call", "tool_response", "function", "tool"):      # words of the chat format itself: a model such as Qwen mixes them up
            n = "app_" + n.replace("tool_call", "command")
        names[n] = t["name"]
        out.append({"type": "function", "function": {"name": n, "description": t.get("description", "")[:1024],
                                                     "parameters": t.get("inputSchema") or {"type": "object", "properties": {}}}})
    return out, names


def tool_hint(tools):
    """for a model that takes a command of the app for a tool"""
    have = [t["function"]["name"] for t in tools]
    run = [t["function"]["name"] for t in tools if "method" in (t["function"]["parameters"].get("properties") or {})]
    return "The tools are: %s.%s" % (", ".join(have), " Every other command of the app, such as box or body.list, is not a tool: "
                                     "run it with the tool %s and its name as method." % run[0] if run else "")


def turn(model, mcp, messages, tools, names, ask, limit=40, longest=24000):
    """one request of the person: the model answers, or asks for commands until it is done"""
    empty = 0                                            # answers with nothing in them, in a row
    failed = {}                                          # the same command failing again and again
    for _ in range(limit):
        m = model.chat(messages, tools)
        calls = m.get("tool_calls") or []
        messages.append({k: v for k, v in m.items() if k in ("role", "content", "tool_calls") and v is not None} | {"role": "assistant"})
        if m.get("content"):
            print("\n" + m["content"].strip())
        if not calls and not (m.get("content") or "").strip():
            # Ollama leaves out a call of a tool that does not exist, and the answer arrives empty
            empty += 1
            if empty < 3:
                messages[-1] = {"role": "user", "content": "Your last answer was empty: perhaps it called a tool that does not exist. %s "
                                                           "Go on with my request, or answer it." % tool_hint(tools)}
                continue
            messages.pop()
            print("\nThe model gave no answer, so the request may be unfinished. Ask again in smaller steps, or try another model.")
            return ""
        empty = 0
        if not calls:
            return m["content"]
        for c in calls:
            f = c["function"]
            name = names.get(f["name"], f["name"])
            try:
                args = f.get("arguments") or {}
                args = json.loads(args) if isinstance(args, str) else args
                if not isinstance(args, dict):
                    raise ValueError("arguments must be an object")
            except ValueError as e:
                res, bad = "bad arguments: %s" % e, True
            else:
                print("\n> %s %s" % (name, json.dumps(args, ensure_ascii=False)[:600]))
                if f["name"] not in names:
                    res, bad = "there is no tool %r. %s" % (name, tool_hint(tools)), True
                elif ask and input("  Enter = run, n = no: ").strip().lower() in ("n", "no"):
                    res, bad = "The user did not allow this command.", True
                else:
                    try:
                        res, bad = mcp.call(name, args)
                    except McpError as e:
                        res, bad = str(e), True
            print("  %s%s" % ("FAILED: " if bad else "", res[:400].replace("\n", "\n  ")))
            if bad:
                same = (f["name"], json.dumps(args, sort_keys=True) if isinstance(args, dict) else str(args))
                failed[same] = failed.get(same, 0) + 1
                if failed[same] >= 3:
                    print("\nStopped: the model sent the same failing command three times. Say it in smaller steps, or try another model.")
                    messages.append({"role": "tool", "tool_call_id": c.get("id", ""), "content": "ERROR: " + res})
                    return ""
                if failed[same] == 2:
                    res += "\nThis command failed the same way before. Use another tool or other arguments, or answer the user."
            if len(res) > longest:
                res = res[:longest] + "\n[cut: %d more characters]" % (len(res) - longest)
            messages.append({"role": "tool", "tool_call_id": c.get("id", ""), "content": ("ERROR: " if bad else "") + res})
    print("\nStopped after %d steps. Write 'go on' to continue." % limit)
    return ""


def main():
    argv = sys.argv[1:]
    command = argv[argv.index("--") + 1:] if "--" in argv else []
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--url", default="http://127.0.0.1:11434/v1"); a.add_argument("--model", default=""); a.add_argument("--key", default="local")
    a.add_argument("--yes", action="store_true"); a.add_argument("--think", action="store_true"); a.add_argument("--env", action="append", default=[]); a.add_argument("--once")
    a.add_argument("--list-models", action="store_true"); a.add_argument("--list-tools", action="store_true")
    a = a.parse_args(argv[:argv.index("--")] if "--" in argv else argv)
    for s in (sys.stdout, sys.stderr):
        s.reconfigure(encoding="utf-8", errors="replace")
    model = Model(a.url, a.model, a.key, a.think)
    if a.list_models:
        print("\n".join(model.models())); return 0
    if not command:
        print(__doc__); return 2
    mcp = Mcp(command, dict(e.split("=", 1) for e in a.env))
    try:
        tools, names = openai_tools(mcp.tools())
        if a.list_tools:
            print("\n".join(names.values())); return 0
        print("%s %s: %d tools" % (mcp.server.get("name", "app"), mcp.server.get("version", ""), len(tools)))
        if not model.name:
            have = model.models()
            if not have:
                print("The model server has no model. With Ollama: ollama pull <a model with tool calling>"); return 1
            for i, m in enumerate(have):
                print("  %d  %s" % (i + 1, m))
            s = "1" if a.once else input("Model (number, Enter = 1): ").strip() or "1"
            model.name = have[int(s) - 1] if s.isdigit() and 0 < int(s) <= len(have) else s
        print("Model: %s at %s. An empty line ends the chat." % (model.name, model.url))
        messages = [{"role": "system", "content": SYSTEM}]
        while True:
            text = a.once or input("\nYou: ").strip()
            if not text:
                return 0
            messages.append({"role": "user", "content": text})
            turn(model, mcp, messages, tools, names, not a.yes)
            if a.once:
                return 0
    finally:
        mcp.close()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, McpError) as e:
        print("ERROR:", e); sys.exit(1)
    except (KeyboardInterrupt, EOFError):
        sys.exit(0)
