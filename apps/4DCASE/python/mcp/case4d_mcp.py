#!/usr/bin/env python3
"""4D CASE MCP server (stdio) — lets Claude drive 4D CASE and help develop it.

Claude Desktop (claude_desktop_config.json):
    {"mcpServers": {"4dcase": {"command": "python",
                               "args": ["<folder>/python/mcp/case4d_mcp.py"],
                               "env": {"CASE4D_PORT": "47400"}}}}
Claude Code:
    claude mcp add 4dcase -e CASE4D_PORT=47400 -- python <folder>/python/mcp/case4d_mcp.py

Needs 4D CASE running (it serves JSON-RPC on 127.0.0.1:CASE4D_PORT).
Standard library only. Protocol: MCP over newline-delimited JSON-RPC 2.0.
"""
import base64
import json
import math
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import case4d  # noqa: E402

ROOT = os.environ.get("CASE4D_ROOT") or os.path.abspath(os.path.join(HERE, "..", ".."))
def _version():
    try:
        with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return case4d.__version__
SERVER_INFO = {"name": "4dcase", "version": _version()}
_client = None


def client():
    global _client
    if _client is None:
        _client = case4d.connect(retries=4)
    return _client


def call(method, **params):
    global _client
    try:
        return client().call(method, **params)
    except (OSError, case4d.Case4DError) as e:
        if isinstance(e, OSError):
            _client = None
        raise


# ---------------------------------------------------------------- 0.0.13 MCP-layer fixes
# B1/B8: body names resolve on every command, for every body key: 7, "7", "Body3", "name:Body3", "@last".
# B4: body.delete with an id that does not exist says so (it used to do nothing, silently).
# B7: export into a folder that does not exist creates the folder first.
# A raw json type_error from the app is turned into a readable message.
BODY_KEYS = ("body", "bodies", "target", "targets", "tools", "tool", "source", "sources")


def _bodies(fast=False):
    try:
        return (call("body.list", fast=True) if fast else call("body.list")) or []
    except Exception:
        return []


def _resolve_one(v, bl):
    if isinstance(v, bool) or isinstance(v, (int, float)):
        return v
    if not isinstance(v, str):
        return v
    s = v.strip()
    if s.lstrip("-").isdigit():
        return int(s)
    if s == "@last":
        if not bl:
            raise ValueError("@last: the design has no bodies")
        return max(b["id"] for b in bl)
    nm = s[5:] if s.startswith("name:") else s
    hits = [b["id"] for b in bl if b.get("name") == nm]
    if not hits:
        near = [b.get("name") for b in bl if nm.lower() in str(b.get("name", "")).lower()][:8]
        raise ValueError("no body named %r%s" % (nm, (" (did you mean %s?)" % ", ".join(map(str, near))) if near else ""))
    if len(hits) > 1:
        raise ValueError("%d bodies are named %r (ids %s): pass the id" % (len(hits), nm, hits))
    return hits[0]


def resolve_params(method, params):
    params = dict(params or {})
    if method in ("body.rename", "body.visible", "body.props") and "id" not in params and "body" in params:
        params["id"] = params.pop("body")      # the other body commands say body; these three say id
    keys = BODY_KEYS + (("id",) if method.startswith("body.") else ())
    need = [k for k in keys if k in params and (isinstance(params[k], str) or
            (isinstance(params[k], list) and any(isinstance(x, str) for x in params[k])))]
    bl = _bodies() if (need or method == "body.delete") else []
    for k in need:
        v = params[k]
        if k == "id" and method == "body.props" and isinstance(v, str) and not v.strip().lstrip("-").isdigit():
            continue                          # body.props takes a name itself
        params[k] = [_resolve_one(x, bl) for x in v] if isinstance(v, list) else _resolve_one(v, bl)
    if method == "body.delete" and bl:
        ids = {b["id"] for b in bl}
        want = params.get("bodies", params.get("body"))
        want = want if isinstance(want, list) else [want]
        miss = [w for w in want if w is not None and w not in ids]
        if miss:
            raise ValueError("body.delete: no body with id %s (ids are feature*100+k, e.g. %s)" % (miss, sorted(ids)[:6]))
    return params


def with_bodies(r):
    """the id of a new feature is not the id of a body: name the bodies too, so that the next command can use them"""
    if isinstance(r, dict) and "id" in r and "bodies" in r and isinstance(r["bodies"], int):
        r = dict(r)
        r["feature"] = r["id"]
        bl = _bodies(fast=True)
        r["body_ids"] = {str(b.get("name")): b["id"] for b in bl[-12:]}
        if r.get("error"):
            r["hint"] = "This feature failed and stays in the history: call undo, then try again. target and tools take body names or the numbers in body_ids, not the feature number."
    return r


def call_cmd(method, params):
    params = resolve_params(method, params)
    if method == "combine" and "tools" in params and not isinstance(params["tools"], list):
        params["tools"] = [params["tools"]]
    try:
        return with_bodies(call(method, **params))
    except case4d.Case4DError as e:
        msg = str(e)
        if "type_error" in msg:
            raise case4d.Case4DError("%s: a parameter has the wrong type (%s). Params sent: %s. Body keys take an id, a "
                                     "name or 'name:X'; numbers must be numbers." % (method, msg.split("]")[-1].strip(),
                                                                                   json.dumps(params)[:300]))
        raise


def text(obj):
    return [{"type": "text", "text": obj if isinstance(obj, str) else json.dumps(obj, indent=1, ensure_ascii=False)}]


def safe_path(rel):
    p = os.path.abspath(os.path.join(ROOT, rel))
    if os.path.commonpath([os.path.realpath(p), os.path.realpath(ROOT)]) != os.path.realpath(ROOT):
        raise ValueError("path outside the 4D CASE folder")
    return p


# ---------------------------------------------------------------- knowledge: the manuals and lessons, section by section
def _sections():
    out = []
    for d in ("docs", os.path.join("docs", "knowledge")):
        folder = os.path.join(ROOT, d)
        for f in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
            if not f.endswith(".md") or f in ("STRUCTURE.md", "THIRD_PARTY.md", "README.md"):
                continue
            with open(os.path.join(folder, f), encoding="utf-8", errors="replace") as h:
                src = h.read()
            for part in re.split(r"(?m)^(?=#{1,3} )", src):
                head = part.split("\n", 1)[0].lstrip("# ").strip()
                if head and "\n" in part.strip():
                    out.append((f[:-3], head, part.strip()))
    return out


def knowledge(query="", n=4):
    """without a query: pages with their headings; otherwise the sections that fit best"""
    sec = _sections()
    if not query.strip():
        pages = {}
        for page, head, _ in sec:
            pages.setdefault(page, []).append(head)
        return "\n".join("%s: %s" % (k, " | ".join(v)) for k, v in pages.items()) or "no manuals in this installation"
    words = [w for w in re.findall(r"[\w.]+", query.lower()) if len(w) > 2]
    low = [(p.lower(), h.lower(), t.lower()) for p, h, t in sec]
    rare = {w: math.log(1 + len(sec) / (1 + sum(w in t for _, _, t in low))) for w in words}
    rank = []
    for i, (p, h, t) in enumerate(low):
        s = sum(rare[w] * (4 * (w in h) + 2 * (w in p) + min(t.count(w), 5) / (1 + len(t) / 4000)) for w in words)
        s *= sum(w in t or w in p for w in words) / max(1, len(words))
        if s > 0:
            rank.append((s, i))
    rank.sort(key=lambda q: (-q[0], q[1]))
    if not rank:
        return "nothing found for '%s'. Pages: %s" % (query, ", ".join(sorted({p for p, _, _ in sec})))
    out = []
    for _, i in rank[:max(1, min(12, int(n)))]:
        p, h, t = sec[i]
        out.append("[%s] %s" % (p, t if len(t) < 5000 else t[:5000] + "\n... (cut: read the page with repo_read)"))
    return "\n\n".join(out)


# ---------------------------------------------------------------- tools
TOOLS = [
    {"name": "knowledge", "description": "Search the manuals and lessons of 4D CASE BEFORE you model: which method fits a shape, wall thickness, screws, "
        "joints, clashes in motion, order of assembly, surfaces, drawings. Without a query it lists every page with its headings.",
     "inputSchema": {"type": "object", "properties": {"query": {"type": "string", "description": "a few words, e.g. 'thin wall beside a screw'"},
                                                       "n": {"type": "integer", "description": "number of sections, default 4"}}}},
    {"name": "status", "description": "4D CASE status: version, active document, feature/body counts, current tool, sketch mode, selection.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "help", "description": "List every 4D CASE command with its parameters. Call this first to learn the API.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "command", "description": "Run any 4D CASE command by name, e.g. method='sketch.begin' params={'plane':'XY'}; "
                                       "'sketch.rect' {w,h,x,y}; 'sketch.circle' {d,x,y}; 'sketch.finish'; 'extrude' {dist, op: new|join|cut|intersect}; "
                                       "'revolve' {axis: X|Y|Z, angle}; 'box' {w,d,h,x,y,op}; 'cylinder' {dia,h,x,y,op}: both stand on the XY plane with their middle at x,y (0,0 if not given; a box with w 100 reaches from x -50 to 50), op new|join|cut, so a hole is a cylinder with op cut; 'fillet' {r, body, edges}; 'chamfer' {d}; 'shell' {t}; "
                                       "'combine' {target, tools: [..], op: join|cut|intersect} with body names or ids; 'move' {bodies: [..], dx,dy,dz,rx,ry,rz,copy}; (the tool 'bodies' lists ids, names and volumes); 'feature.add' {type, params}; 'feature.update'; "
                                       "'timeline.seek' {marker}; 'timeline.branch' {name}; 'export' {path}; 'drawing' {path}; 'undo'.",
     "inputSchema": {"type": "object", "properties": {"method": {"type": "string"}, "params": {"type": "object"}}, "required": ["method"]}},
    {"name": "cmdline", "description": "Run a line exactly as typed in the 4D CASE status-panel command line, e.g. 'box 40 30 20'.",
     "inputSchema": {"type": "object", "properties": {"line": {"type": "string"}}, "required": ["line"]}},
    {"name": "screenshot", "description": "Capture the 4D CASE viewport and return it as an image so you can see the model.",
     "inputSchema": {"type": "object", "properties": {"view": {"type": "string", "description": "optional: front|back|top|bottom|left|right|iso"},
                                                     "fit": {"type": "boolean"}}}},
    {"name": "ask_user", "description": "Ask the designer one question with 2-4 clickable options in the 4D CASE AGENT panel (recommended option first, "
                                        "say why in its description). After calling this, END YOUR TURN: the designer's answer arrives as your next message.",
     "inputSchema": {"type": "object", "properties": {
         "question": {"type": "string"},
         "options": {"type": "array", "items": {"type": "object", "properties": {"label": {"type": "string"}, "description": {"type": "string"}}, "required": ["label"]}},
         "multi": {"type": "boolean", "description": "allow several answers"}}, "required": ["question", "options"]}},
    {"name": "say", "description": "Post a short message to the designer in the 4D CASE AGENT chat (when you are connected through MCP from a console).",
     "inputSchema": {"type": "object", "properties": {"text": {"type": "string"}}, "required": ["text"]}},
    {"name": "wait_for_designer", "description": "Wait for the designer's next message in the AGENT chat (typed text, picked option, pasted images "
                                                 "as file paths) and return it. Use after ask_user when you are connected through MCP from a console.",
     "inputSchema": {"type": "object", "properties": {"timeout": {"type": "integer", "description": "seconds, default 100"}}}},
    {"name": "tips", "description": "Explain what you are doing in the movable TIPS panel (title + text; lines starting with '- ' are bullets).",
     "inputSchema": {"type": "object", "properties": {"title": {"type": "string"}, "text": {"type": "string"}, "step": {"type": "string"}}, "required": ["text"]}},
    {"name": "plan", "description": "Show or update the build plan at the top of the AGENT panel. Send the whole list each time with the status of every task.",
     "inputSchema": {"type": "object", "properties": {"tasks": {"type": "array", "items": {"type": "object", "properties": {
         "title": {"type": "string"}, "status": {"type": "string", "enum": ["pending", "active", "done"]}}, "required": ["title"]}}}, "required": ["tasks"]}},
    {"name": "test_start", "description": "Start the independent test recorder: full-screen video of this design session (and the AGENT conversation) "
                                          "saved to temp/video. Stop it with test_stop.",
     "inputSchema": {"type": "object", "properties": {"fps": {"type": "integer"}, "max": {"type": "integer", "description": "time limit in seconds (default 3600)"}}}},
    {"name": "test_stop", "description": "Stop the test recorder; it finishes the video file.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "drive", "description": "Operate 4D CASE like a person with the REAL cursor and keyboard (Claude session, AGENT > Connect Claude). "
                                     "Plays a batch of actions at a human pace and returns the results (and a screenshot of the whole window "
                                     "when the batch ends with {do:'shot'}). Targets: [x,y] window px | 'ui-name' (btn:<tool id>, browser:<row>, "
                                     "browser:node:Origin, field:<label>, option:<label>:<key>, dlg:ok, dlg:cancel, menu:<id>, grp:<ws/group>, "
                                     "cube:front|top|right|..., cube:home, agent:input, swatch:<material>) | {world:[x,y,z]} | {vp:[fx,fy]}. "
                                     "Actions: move{to} click{to,button,count,mods} dclick rclick drag{from,to,button,mods} orbit{yaw,pitch} "
                                     "pan{dx,dy} wheel{to,clicks} key{key:'e'|'ctrl+z'|'Escape'} type{text} wait{s} "
                                     "until{ui|gone|tool|notool|sketch|idle,timeout} api{method,params} say{text,images} ask{question,options} "
                                     "tips{title,text,step}|{hide:true} shot{w}. The designer can press Esc (stop) or P (pause). See docs/CLAUDE_SESSION.md.",
     "inputSchema": {"type": "object", "properties": {
         "actions": {"type": "array", "items": {"type": "object"}},
         "tempo": {"type": "number", "description": "1 = human pace (default), 0.5 = twice as fast"},
         "timeout": {"type": "integer", "description": "seconds to wait for the batch (default 170)"}}, "required": ["actions"]}},
    {"name": "drive_session", "description": "Open / close the Claude session (screen recording + AGENT messages to you) or give the cursor back: "
                                             "action = start | end | release | pause | resume | state.",
     "inputSchema": {"type": "object", "properties": {"action": {"type": "string"}, "record": {"type": "boolean"}}, "required": ["action"]}},
    {"name": "drawing", "description": "Make engineering drawings of the open design. Read docs/DRAWING.md with repo_read first. Either auto: {size, section, bom, iso, "
                                       "hidden, title, number} for one sheet, or sheets: [{size, scale, title, views: [{dir, up, at, ref, bodies, section, cut, detail, "
                                       "dims, marks, balloons, labels}], tables, texts, arrange}]. Always give arrange: it makes all margins even. Returns the measured values, the boxes of the views and warnings: fix every warning, "
                                       "then look at the PDF.",
     "inputSchema": {"type": "object", "properties": {
         "paths": {"type": "array", "items": {"type": "string"}, "description": "files to write: .pdf .svg .dxf"},
         "auto": {"type": "object"}, "sheets": {"type": "array", "items": {"type": "object"}}, "defaults": {"type": "object"},
         "dec": {"type": "integer", "description": "decimals, default 2"},
         "spec": {"type": "string", "description": "instead of sheets: path of a .json file with the whole description"}}, "required": ["paths"]}},
    {"name": "features", "description": "Feature timeline of the active design (type, name, errors).",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "bodies", "description": "Bodies with volume, bounding box, face/edge counts.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "log", "description": "Recent status-panel log lines.",
     "inputSchema": {"type": "object", "properties": {"n": {"type": "integer"}}}},
    {"name": "error_reports", "description": "List (or read) error/crash reports saved in temp/error — for fixing bugs.",
     "inputSchema": {"type": "object", "properties": {"read": {"type": "boolean"}}}},
    {"name": "videos", "description": "List the screen recordings of the app and the event logs recorded with them.",
     "inputSchema": {"type": "object", "properties": {"events_of": {"type": "string", "description": "file name of a .events.jsonl to read"}}}},
    {"name": "repo_list", "description": "List files in the 4D CASE source folder (read-only), relative path.",
     "inputSchema": {"type": "object", "properties": {"dir": {"type": "string"}}}},
    {"name": "repo_read", "description": "Read a source/doc file from the 4D CASE folder (read-only), e.g. 'README.md', 'src/kernel/Features.cpp'.",
     "inputSchema": {"type": "object", "properties": {"path": {"type": "string"}, "offset": {"type": "integer"}, "limit": {"type": "integer"}}, "required": ["path"]}},
]


def run_tool(name, args):
    if name == "knowledge":
        return text(knowledge(args.get("query") or "", args.get("n") or 4))
    if name == "status":
        return text(call("app.status"))
    if name == "help":
        return text("\n".join(call("help")))
    if name == "command":
        return text(call_cmd(args["method"], args.get("params") or {}))
    if name == "cmdline":
        return text(call("cmd", line=args["line"]))
    if name == "screenshot":
        if args.get("view"):
            call("view.set", dir=args["view"])
            time.sleep(0.5)
        if args.get("fit"):
            call("view.fit")
            time.sleep(0.5)
        res = call("app.screenshot")
        path = res["path"]
        if os.sep == "/" and len(path) > 2 and path[1] == ":":   # app under Wine, MCP on the Linux side
            path = "/" + path[3:].replace("\\", "/") if path[0] in "Zz" else path
        for _ in range(20):
            if os.path.exists(path):
                break
            time.sleep(0.1)
        with open(path, "rb") as f:
            data = base64.b64encode(f.read()).decode("ascii")
        return [{"type": "image", "data": data, "mimeType": "image/png"}, {"type": "text", "text": path}]
    if name == "ask_user":
        return text(call("agent.ask", question=args["question"], options=args.get("options") or [], multi=bool(args.get("multi"))))
    if name == "say":
        return text(call("agent.say", text=args["text"]))
    if name == "wait_for_designer":
        end = time.time() + max(5, min(110, int(args.get("timeout", 100))))
        while time.time() < end:
            msgs = call("agent.inbox")
            if msgs:
                return text(msgs)
            time.sleep(0.5)
        return text("no answer yet - call wait_for_designer again")
    if name == "tips":
        return text(call("tips.show", **{k: v for k, v in args.items() if k in ("title", "text", "step")}))
    if name == "plan":
        return text(call("agent.plan", tasks=args.get("tasks") or []))
    if name == "test_start":
        return text(call("test.start", **{k: v for k, v in args.items() if k in ("fps", "max")}))
    if name == "test_stop":
        return text(call("test.stop"))
    if name == "drive":
        r = call("drive.run", actions=args.get("actions") or [], tempo=float(args.get("tempo", 1.0)))
        bid = r.get("id")
        if r.get("state") == "rejected":
            return text(r)
        end = time.time() + max(5, min(175, int(args.get("timeout", 170))))
        st = r
        while time.time() < end:
            st = call("drive.status", id=bid)
            if st.get("state") not in ("queued", "running"):
                break
            time.sleep(0.3)
        out = [{"type": "text", "text": json.dumps(st, indent=1)}]
        shots = [x.get("file") for x in st.get("results", []) if x.get("do") == "shot" and x.get("file")]
        if shots:
            path = shots[-1]
            if os.sep == "/" and len(path) > 2 and path[1] == ":":
                path = "/" + path[3:].replace("\\", "/") if path[0] in "Zz" else path
            for _ in range(30):
                if os.path.exists(path):
                    break
                time.sleep(0.1)
            if os.path.exists(path):
                with open(path, "rb") as f:
                    out.insert(0, {"type": "image", "data": base64.b64encode(f.read()).decode("ascii"), "mimeType": "image/png"})
        return out
    if name == "drive_session":
        a = args.get("action", "state")
        m = {"start": "drive.start", "end": "drive.end", "release": "drive.release", "state": "drive.status"}.get(a)
        if a in ("pause", "resume"):
            return text(call("drive.pause", on=(a == "pause")))
        if not m:
            raise ValueError("action: start | end | release | pause | resume | state")
        return text(call(m, **({"record": bool(args["record"])} if a == "start" and "record" in args else {})))
    if name == "drawing":
        spec = {}
        if args.get("spec"):
            with open(args["spec"], encoding="utf-8") as f:
                spec = json.load(f)
        spec.update({k: v for k, v in args.items() if k != "spec"})
        spec.setdefault("path", spec["paths"][0])
        return text(call("drawing", **spec))
    if name == "features":
        return text(call("feature.list"))
    if name == "bodies":
        return text(call("body.list"))
    if name == "log":
        return text("\n".join(call("app.log", n=args.get("n", 60))))
    if name == "error_reports":
        return text(call("app.errors", read=bool(args.get("read"))))
    if name == "videos":
        vd = call("app.status").get("videos") or os.path.join(ROOT, "temp", "video")   # with MCP: videos in the work folder
        if args.get("events_of"):
            with open(os.path.join(vd, os.path.basename(args["events_of"])), encoding="utf-8") as f:
                return text(f.read()[-60000:])
        files = sorted(os.listdir(vd)) if os.path.isdir(vd) else []
        return text([{"file": f, "bytes": os.path.getsize(os.path.join(vd, f))} for f in files])
    if name == "repo_list":
        d = safe_path(args.get("dir") or ".")
        out = []
        for e in sorted(os.listdir(d)):
            if e in (".git", "build", "temp"):
                continue
            out.append(e + ("/" if os.path.isdir(os.path.join(d, e)) else ""))
        return text(out)
    if name == "repo_read":
        p = safe_path(args["path"])
        with open(p, encoding="utf-8", errors="replace") as f:
            lines = f.readlines()
        off = max(0, int(args.get("offset", 0)))
        lim = int(args.get("limit", 400))
        return text("".join(lines[off:off + lim]))
    raise ValueError("unknown tool " + name)


# ---------------------------------------------------------------- protocol
def reply(rid, result=None, error=None):
    msg = {"jsonrpc": "2.0", "id": rid}
    if error is not None:
        msg["error"] = error
    else:
        msg["result"] = result
    sys.stdout.write(json.dumps(msg, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def main():
    for f in (sys.stdin, sys.stdout):      # MCP is UTF-8, a Windows pipe is not
        f.reconfigure(encoding="utf-8")
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except ValueError:
            reply(None, error={"code": -32700, "message": "parse error"})
            continue
        if not isinstance(req, dict):
            reply(None, error={"code": -32600, "message": "a request is an object"})
            continue
        method, rid = req.get("method"), req.get("id")
        params = req.get("params") or {}
        if not isinstance(params, dict):
            params = {}
        if rid is None:      # notification
            continue
        try:
            if method == "initialize":
                reply(rid, {"protocolVersion": params.get("protocolVersion", "2025-06-18"),
                            "capabilities": {"tools": {"listChanged": False}}, "serverInfo": SERVER_INFO,
                            "instructions": "Drive the 4D CASE modeler. Call knowledge with a few words about the task before you model, help to learn commands, screenshot to see the result. "
                                            "Parts that are made or move: run part.walls, asm.screws and asm.check after every module. "
                                            "Units are mm. Sketch flow: sketch.begin -> sketch.rect/circle/line -> sketch.finish -> extrude."})
            elif method == "ping":
                reply(rid, {})
            elif method == "tools/list":
                reply(rid, {"tools": TOOLS})
            elif method == "tools/call":
                try:
                    content = run_tool(params.get("name"), params.get("arguments") or {})
                    reply(rid, {"content": content, "isError": False})
                except KeyError as e:   # an argument the model left out
                    reply(rid, {"content": text("error: the argument %s is missing" % e), "isError": True})
                except Exception as e:  # tool errors are results, not protocol errors
                    reply(rid, {"content": text("error: %s" % e), "isError": True})
            elif method in ("resources/list", "prompts/list"):
                reply(rid, {method.split("/")[0]: []})
            else:
                reply(rid, error={"code": -32601, "message": "method not found: %s" % method})
        except Exception as e:
            reply(rid, error={"code": -32603, "message": str(e)})


if __name__ == "__main__":
    main()
