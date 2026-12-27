# 4D CASE HUB

**The dashboard of the 4D CASE suite: every tool, every run and every CFD case on your computer, in one window.**

4D CASE HUB 0.2.4 · Windows 10 / 11 (64-bit) · Part of 4D CASE HYBRID X by 13STUDIO

## Overview

4D CASE HUB is the control room of the 4D CASE suite. It shows the modeller, the wind tunnel and the studio live
side by side. It follows every OpenFOAM and 4D CASE CFD run from meshing to the last iteration, and it keeps a library
of every case folder on the computer, with the disk space each one uses. It also connects the whole suite to Claude through
one MCP server.

## Features

- **Tools**: 4D CASE, 4D CASE CFD and 4D CASE RENDERING live at about 20 % of their size (GPU thumbnails). Click to switch; **Open all tools** starts every one.
- **Free panels**: drag to move, resize, snap, combine as tabs or float; collapse with the arrow or a double-click on the header; show and hide in the View menu. Table columns can be moved, resized and hidden. The layout is remembered.
- **Two views of TOOLS**: three boxes with a list of the open copies of each app ("1-1-1"), or every open app in one line ("ALL").
- **All apps in RUNS**: every open 4D CASE app, on the screen or in the background, is a row in the list with project, design, version, memory, CPU, running time and a picture. Switch to it, open its folder or close it from there.
- **Runs**: every OpenFOAM run on the computer, running, queued or finished. Shows solver, progress, cores, CPU, speed, time left and finish time.
- **Run process**: the stages of a run (block mesh, decompose, snappyHexMesh, checkMesh, solver, reconstruct), each with its log.
- **Stop**: force-stop a run, or have the solver write its fields and exit. It always asks first.
- **Planned queue**: tasks planned by scripts and apps (`%PUBLIC%\4DCASE_CFD\queue`) on a timeline with start and finish times.
- **Case library**: every case folder on the computer, found automatically and remembered, with a browsable data tree (time steps, processors, postProcessing, logs).
- **Storage**: disk space per case, in total and per drive. Click a case to open it in Explorer.
- **Progress and solver log**: simulated time against wall-clock time with the projection to the end, and the live log.
- **Claude integration**: a built-in MCP server with 9 tools, and an MCP panel with status, setup and recent calls.
- **Fast start**: the cases and their sizes are remembered, so the list is there with the first picture; then only new and changed cases are read. A small loading window appears only at the very first start on a PC.

## Requirements

- Windows 10 or 11, 64-bit
- OpenGL 3.3 graphics driver
- The other suite apps are optional; the HUB finds them by itself.

## Installation

4D CASE HUB is portable, so there is nothing to install.

1. Run `build.cmd` of the GitHub repository. It puts the app into `4DCASE_HYBRID_X\4DCASE_HUB`. You can move this folder.
2. Start `4D CASE HUB.exe` in that folder.
3. Keep the folder together. Settings are stored in `%APPDATA%\13STUDIO\4DCASE_HUB`.

## Usage

1. **Open all tools** (top left) starts the modeller, the wind tunnel and the studio. A tool found only as a zip is unzipped first.
2. **TOOLS** shows each running tool live. Click a view to switch to it, or use **Launch** / **Install** / **…** > *Locate the exe*.
3. **RUNS** lists every run, with the tabs *All / Running / Queued / Finished*. Select a run to follow it in **RUN PROCESS**, **PROGRESS**, **SOLVER LOG** and **DETAILS**.
4. **CASE LIBRARY** finds past cases on its own, so a finished run can always be found again. **STORAGE** shows what they occupy.
5. **Stop** (RUN PROCESS or toolbar) ends only the selected run's processes. A queue script or the app that started the run carries on.

Background work runs below normal priority and leaves the cores to a running solver. The HUB never deletes files.

## Three ways to control it

The first start asks how you want to work. The answer is remembered, and SETTINGS > Control changes it, or asks at every start.

| Mode | What it does |
|---|---|
| **Manual control** | You work with mouse and keyboard. No server runs, and the MCP server refuses commands. |
| **Claude (MCP)** | Claude Code or Claude Desktop drives the app step by step. The window shows the line to copy. |
| **Open source model (MCP)** | A model on your own computer drives it, for example with Ollama. `python/open_model/open_model_chat.py` gives the model the same tools. It needs Python 3 and a model that can call tools. |

**Work folder.** Claude and an open source model need a folder that you choose in the same window. The app then writes everything it makes
only into this folder: `<folder>\4DCASE_HUB\...` when no path is given. It refuses a path outside, also through `..`, a link or a short name.
Without a folder no server runs. The app still opens files from other places, and its own settings and logs stay in your user folder.
Manual control needs no folder and has no such limit. Claude Code has file tools of its own, which this rule does not reach, so start it in the work folder.
A hidden start by a script needs both in `settings.json`: `"control": {"mode": "claude", "folder": "D:\\Work"}`.

## Claude integration (MCP)

4D CASE HUB works with Claude through the Model Context Protocol (MCP). The **MCP** panel shows the exact
configuration for your installation, with Copy buttons.

| | |
|---|---|
| MCP server | `"<folder>\4D CASE HUB.exe" --mcp` (built in, no Python needed) |
| Local API | none of its own; it reaches 4D CASE (47400), 4D CASE CFD (47420) and 4D CASE RENDERING (47410) |
| Tools | 9: hub_status, list_runs, run_details, list_cases, case_info, storage, add_planned_task, launch_tool, tool_call |

Claude Code:

    claude mcp add 4dcase-hub -- "<HUB folder>\4D CASE HUB.exe" --mcp

Claude Desktop (`claude_desktop_config.json`):

    {"mcpServers": {"4dcase-hub": {"command": "<HUB folder>\\4D CASE HUB.exe", "args": ["--mcp"]}}}

Everything stays on your computer: every API listens on 127.0.0.1 only. The MCP server can read and plan, but it cannot stop runs or delete files.

## Data and settings

| What | Where |
|---|---|
| Settings and layout | `%APPDATA%\13STUDIO\4DCASE_HUB` |
| Case library | `%APPDATA%\13STUDIO\4DCASE_HUB\cases.json`, what is known of each case in `cases_cache.json` (may be deleted: it is made again) |
| MCP call log | `%APPDATA%\13STUDIO\4DCASE_HUB\mcp_calls.jsonl` |
| Planned queue | `%PUBLIC%\4DCASE_CFD\queue\<id>.json` (write with `tools\cfd_queue.ps1`) |

## The 4D CASE suite

| App | Role |
|---|---|
| **4D CASE HUB** | Dashboard: every tool live, runs and queue, case library, storage, Claude |
| **4D CASE** | Modeller: concept, reference image or STEP / STL to a confirmed geometry |
| **4D CASE CFD** | Virtual wind tunnel on OpenFOAM: Cd, Cl, Cm, pressure, velocity, vortices |
| **4D CASE RENDERING** | Studio: the vehicle in light and materials, with the airflow around it |

## Change it yourself

The full source is in `src` of this app in the GitHub repository. `build.cmd` in the top folder builds all four apps, or one of them:

    build.cmd 4DCASE_HUB

## Credits

Designed by **13STUDIO** and developed with **Claude** (Anthropic) in Claude Code.

| Component | Use | License |
|---|---|---|
| Dear ImGui (docking) | user interface | MIT |
| nlohmann/json | JSON | MIT |
| stb_image, stb_image_write | JPEG and zip input, PNG output | MIT / public domain |
| Roboto | interface font | Apache 2.0 |
| Inconsolata | log font | SIL OFL 1.1 |
| MinGW-w64 / GCC runtime | C++ runtime (linked statically) | GPL 3 with GCC Runtime Library Exception |
| Model Context Protocol | Claude integration | MIT |

Works with (not bundled): OpenFOAM (GPL 3, OpenCFD Ltd), Microsoft MPI, ParaView (BSD).

Trademarks belong to their owners: Claude is a trademark of Anthropic, PBC. OPENFOAM® is a registered trademark of OpenCFD Ltd; this software is not approved or endorsed by OpenCFD Ltd.

## License

Copyright © 2026 13STUDIO. Released under the [MIT License](LICENSE).
Third-party components keep their own licenses; their full texts are in the `licenses` folder.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).
