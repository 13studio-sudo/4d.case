# 4D CASE

Parametric 3D modeler by **13STUDIO** ([13studio.co](https://13studio.co)) - sketch → solid / surface / form, with a docking UI, single-key hotkeys and typed values everywhere. No CAD experience needed: the start window has a short illustrated tour.

- **Kernel:** C++17 on Open CASCADE Technology 7.9 (B-rep booleans, fillets, shells, sweeps, lofts, STEP/IGES, hidden-line drawings)
- **UI:** Dear ImGui (docking) — every panel drags, resizes, snaps/stitches, collapses; sharp corners everywhere
- **Extensible:** Python add-ins, a local JSON-RPC command bus, and an MCP server so Claude can model and help develop

4D CASE 0.2.8 · Windows 10 / 11 (64-bit) · Part of 4D CASE HYBRID X by 13STUDIO

## Run

`bin\4DCASE.exe` (Windows 10/11, OpenGL 3.3). Keep the DLLs next to the exe.
Settings live in `%APPDATA%\13STUDIO\4DCASE`; reports and recordings go to `temp\`.

## Three ways to control it

The first start asks how you want to work. The answer is remembered, and SETTINGS > Control changes it, or asks at every start.

| Mode | What it does |
|---|---|
| **Manual control** | You work with mouse and keyboard. No server runs, and the MCP server refuses commands. |
| **Claude (MCP)** | Claude Code or Claude Desktop drives the app step by step. The window shows the line to copy. |
| **Open source model (MCP)** | A model on your own computer drives it, for example with Ollama. `python/open_model/open_model_chat.py` gives the model the same tools. It needs Python 3 and a model that can call tools. |

**Work folder.** Claude and an open source model need a folder that you choose in the same window. The app then writes everything it makes
only into this folder: `<folder>\4DCASE\...` when no path is given. It refuses a path outside, also through `..`, a link or a short name.
Without a folder no server runs. The app still opens files from other places, and its own settings and logs stay in your user folder.
Manual control needs no folder and has no such limit. Claude Code has file tools of its own, which this rule does not reach, so start it in the work folder.
A hidden start by a script needs both in `settings.json`: `"control": {"mode": "claude", "folder": "D:\\Work"}`.

## Controls (defaults; change them in Settings > Keyboard)

| Action | Input |
|---|---|
| Orbit / Pan / Zoom | Shift + middle drag / middle drag / wheel (zoom to cursor) |
| Fit / Home | F6 / home icon by the view cube; drag the cube to orbit, click faces or corners |
| Window / Freeform selection | 1 / 2 (drag left→right = fully inside, right→left = crossing) |
| Toolbox search | S |
| Scripts and Add-ins | Shift+S |
| Sketch | L line · R rectangle · C circle · D dimension · T trim · O offset · P project · X construction |
| Solid | E extrude · Q press pull · F fillet · M move · A appearance · I measure · Del delete |
| Files | Ctrl+N / O / S, Ctrl+Z / Y, Ctrl+W close tab |
| Agent | `` ` `` focuses the command line |
| Screen recording | Ctrl+Shift+R (full screen → temp\video) |

While drawing, **start typing a number (or press Tab)** to enter length / angle / diameter; Tab cycles fields, Enter places. Feature tools take typed values or expressions (`25`, `1 in + 3mm`, `w*2`) and show drag arrows in the viewport.

## Workspaces & tools

SOLID, SURFACE, FORM and the contextual SKETCH tab carry the full reference toolset (see `docs/TOOLS.md`). Each group's top row is a **shortcut area** (5 tools by default): drag any tool from the group dropdown onto the row to pin it, drag an icon out of the toolbar to unpin; SETTINGS > Toolbox hides/shows tools.

## History & branches

The HISTORY panel is the timeline: drag the orange marker to go back in time, double-click a feature to edit it, right-click to suppress / delete / roll / **branch from here**. Branches are listed in the combo; each keeps its own feature list.

## Import / export

- 3D in: STEP, IGES, Parasolid text (`.x_t`), BREP, OBJ, STL, FBX, Blender · 2D in: DXF (DWG via a `tools\dwg2dxf.exe` converter)
- 3D out: STEP, IGES, STL, OBJ, BREP · engineering drawings: PDF / SVG / DXF with sections, details, tolerances, balloons and parts lists ([docs/DRAWING.md](docs/DRAWING.md))
- `.x_t` is read by a reader of our own: parts, names and places as in the file, with exact faces that can be edited. Binary Parasolid (`.x_b`) and `.sldprt` are closed; 4D CASE explains this and asks for STEP or `.x_t`.

## Claude session

AGENT panel > **Connect Claude**: the screen is recorded and your chat messages (with a pasted or uploaded reference image of
any product) go to Claude, which asks what it needs, places the drawing's views as canvases and then builds the model with the
real cursor, explaining each step in TIPS. Esc stops Claude, P pauses. See `docs/CLAUDE_SESSION.md`.

## Command line, Python, MCP

```
> box 40 30 20
> sketch XY
> rect 60 40
> finish
> extrude 15
> fillet 2
> export part.step
> ?add a 5 mm hole through the top face      (asks Claude via Claude Code + MCP)
> loop "improve trim for splines" 3            (loop engineering, see tools/loop)
```

```python
import case4d                       # python/case4d, stdlib only
app = case4d.connect()              # 4D CASE must be running
app.box(w=40, d=30, h=20); app.fillet(r=2); app.export(path="part.step")
```

MCP: SETTINGS > Control shows ready-to-copy configs for Claude Desktop and Claude Code (`python/mcp/case4d_mcp.py`).

## Change it yourself

The full source is in `src` of this app in the GitHub repository. `build.cmd` in the top folder builds all four apps, or one of them:

    build.cmd 4DCASE

Architecture: [../../docs/CUSTOMIZE.md](../../docs/CUSTOMIZE.md).

## Credits

Made by 13STUDIO with Claude (Anthropic). What it does, privacy, scope, references, open-source components, sources and
license notes: [CREDITS.md](CREDITS.md) (also in File > About). License texts: `licenses/` (the build adds the licenses of the MSYS2 libraries).

## License

Copyright © 2026 13STUDIO. Released under the [MIT License](LICENSE). Third-party components keep their own licenses.
