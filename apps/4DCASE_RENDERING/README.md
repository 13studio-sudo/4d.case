# 4D CASE RENDERING

**A photographic studio for vehicle designers: light the vehicle, dress it in real materials and render it, path traced in real time.**

4D CASE RENDERING 0.2.3 · Windows 10 / 11 (64-bit) · Part of 4D CASE HYBRID X by 13STUDIO

## Overview

4D CASE RENDERING is the studio of the 4D CASE suite. Import a vehicle, set it in one of the photo studios, light
it with softboxes, strip lights and reflection boards, and watch it path traced on the GPU as you work. Final
frames, turntables and camera paths render in the app or through Blender Cycles.

## Features

- **Import**: STEP, IGES, glTF / GLB, OBJ, STL and BREP, through Open CASCADE.
- **Studios**: nineteen photo studios (dark, black infinity, grey, white cyclorama, grid and zebra light rooms, wind tunnel, clay and wood model rooms, showroom, light arches, warm seamless, light beam, hard side light, rim silhouette, soft backlight, aircraft hangar, race garage, blue vignette), with floor and HDRI options.
- **Lights**: softbox, strip, reflection board, black flag and wall. Each is placed around the vehicle or with the gizmo. *Beam angle* turns a softbox into a spotlight.
- **Material layers**: stack dust, mud, scratches, swirl marks, stone chips, water drops and more on every material without limit, or dress the whole vehicle in one click (showroom, road dust, 24 h race, rally mud, rain, barn find, preserved racer).
- **Photograph**: haze with light beams, floating dust, glow, film grain, dark corners and lens colour fringes.
- **Materials**: 124 presets (paints, metals, cast and milled parts, RC car materials, glass, lenses, rubber, plastics, carbon, leather, clays, films, woods, LEDs), an editor, and PBR folder import.
- **Stickers**: PNG / JPG decals projected onto the surface. A sticker grabber cuts logos out of a livery photo and places them on the vehicle.
- **Render**: stills up to 16K, turntable and camera-path videos (MP4 + PNG frames), and Blender Cycles with the bundled portable Blender.
- **Claude integration**: MCP server and local API, with an MCP panel.

## Requirements

- Windows 10 or 11, 64-bit
- A GPU with OpenGL 4.6 (NVIDIA GTX 900 or newer recommended; RTX for speed)
- Python 3 for the MCP server (standard library only)

## Installation

4D CASE RENDERING is portable, so there is nothing to install.

1. Run `build.cmd` of the GitHub repository. It puts the app into `4DCASE_HYBRID_X\4DCASE_RENDERING`. You can move this folder.
2. Start `4D CASE RENDERING.exe` in that folder.
3. Keep the folder together. Settings are stored in `%APPDATA%\13STUDIO\4DCASE_RENDERING`.

## Usage

1. **Import** a vehicle (STUDIO > IMPORT, or drop a file on the window). The sample studio *Le Diamant Noir* opens on the first start.
2. **Light** it: pick a studio in ENVIRONMENT, then add lights in LIGHTS. Place them with *around / height / distance* in PROPERTIES, or with the gizmo.
3. **Dress** it: drag a material ball from LIBRARY onto a part. Double-click a ball to edit it, or add stickers in MATERIAL > STICKERS.
4. **Render** it with RENDER in the toolbar (Ctrl+R): a still image, a video, or Blender Cycles. Output goes to `Documents\4D CASE RENDERING\renders`.

| Viewport | |
|---|---|
| Left-drag / Shift + middle-drag | orbit |
| Middle- or right-drag, wheel, F6 or F | pan, zoom, fit (wheel up zooms out as in 4D CASE; SETTINGS > General turns it round) |
| View cube | click a face, an edge or a corner to look from there, drag it to orbit |
| S | search a tool |
| Click / Ctrl + click | select a part, light or the floor / the whole model |
| M / R | move / rotate gizmo (Shift = steps) |
| Space, Del, Esc | pause rendering, delete, deselect |

The size of the interface is in SETTINGS > Appearance (UI scale, font, toolbar icons, view cube), the colours in Colors, the keys in Keyboard.

Test switches (`bin\4DCASE_RENDERING.exe`): `--selftest report.txt` runs the render, denoise, still, MP4 and stress tests (exit code 0 = pass); `--autotest 60` drives the interface for 60 s and reports the frame rate.

## Three ways to control it

The first start asks how you want to work. The answer is remembered, and SETTINGS > Control changes it, or asks at every start.

| Mode | What it does |
|---|---|
| **Manual control** | You work with mouse and keyboard. No server runs, and the MCP server refuses commands. |
| **Claude (MCP)** | Claude Code or Claude Desktop drives the app step by step. The window shows the line to copy. |
| **Open source model (MCP)** | A model on your own computer drives it, for example with Ollama. `python/open_model/open_model_chat.py` gives the model the same tools. It needs Python 3 and a model that can call tools. |

**Work folder.** Claude and an open source model need a folder that you choose in the same window. The app then writes everything it makes
only into this folder: `<folder>\4DCASE_RENDERING\...` when no path is given. It refuses a path outside, also through `..`, a link or a short name.
Without a folder no server runs. The app still opens files from other places, and its own settings and logs stay in your user folder.
Manual control needs no folder and has no such limit. Claude Code has file tools of its own, which this rule does not reach, so start it in the work folder.
A hidden start by a script needs both in `settings.json`: `"control": {"mode": "claude", "folder": "D:\\Work"}`.

## Claude integration (MCP)

4D CASE RENDERING works with Claude through the Model Context Protocol (MCP). The **MCP** panel shows the exact
configuration for your installation, with Copy buttons.

| | |
|---|---|
| MCP server | `python <folder>\python\mcp\case4dr_mcp.py` |
| Local API | 127.0.0.1:47410 (JSON-RPC 2.0, one message per line) |
| Tools | 25: get_scene, screenshot, set_studio, add_light, update_light, set_environment, set_floor, set_camera, materials, stickers, sticker grabber, save_studio, render_still, render_status, command |

Claude Code:

    claude mcp add 4dcase-rendering -e CASE4DR_PORT=47410 -- python "<folder>/python/mcp/case4dr_mcp.py"

Claude Desktop (`claude_desktop_config.json`):

    {"mcpServers": {"4dcase-rendering": {"command": "python", "args": ["<folder>/python/mcp/case4dr_mcp.py"], "env": {"CASE4DR_PORT": "47410"}}}}

Everything stays on your computer: every API listens on 127.0.0.1 only. Every change Claude makes is logged in LOG and can be undone. See [docs/MCP.md](docs/MCP.md).

## Data and settings

| What | Where |
|---|---|
| Settings and layout | `%APPDATA%\13STUDIO\4DCASE_RENDERING` |
| Your materials and studios | `%APPDATA%\13STUDIO\4DCASE_RENDERING\materials`, `...\studios` |
| Renders | `Documents\4D CASE RENDERING\renders` |

## The 4D CASE suite

| App | Role |
|---|---|
| **4D CASE HUB** | Dashboard: every tool live, runs and queue, case library, storage, Claude |
| **4D CASE** | Modeller: concept, reference image or STEP / STL to a confirmed geometry |
| **4D CASE CFD** | Virtual wind tunnel on OpenFOAM: Cd, Cl, Cm, pressure, velocity, vortices |
| **4D CASE RENDERING** | Studio: the vehicle in light and materials, with the airflow around it |

## Change it yourself

The full source is in `src` of this app in the GitHub repository. `build.cmd` in the top folder builds all four apps, or one of them:

    build.cmd 4DCASE_RENDERING

## Credits

Designed by **13STUDIO** and developed with **Claude** (Anthropic) in Claude Code.

| Component | Use | License |
|---|---|---|
| Open CASCADE Technology | STEP / IGES / glTF / OBJ / STL import | LGPL 2.1 + OCCT exception |
| Intel Open Image Denoise | denoiser | Apache 2.0 |
| tinybvh | BVH construction and traversal | MIT |
| Blender (Cycles) | final-frame rendering (bundled, unmodified) | GPL 3 (Cycles: Apache 2.0) |
| Dear ImGui (docking) | user interface | MIT |
| ImGuizmo | move / rotate manipulators | MIT |
| GLFW, GLEW | window, OpenGL loader | zlib, BSD / MIT |
| GLM | maths | MIT |
| stb_image / stb_image_write | images | MIT / public domain |
| nlohmann/json | JSON | MIT |
| Roboto, Inconsolata | fonts | Apache 2.0, SIL OFL 1.1 |
| MSYS2 / MinGW-w64 | toolchain and runtime DLLs | per package (`licenses\msys2`) |
| Model Context Protocol | Claude integration | MIT |

Methods and papers (BVH traversal, GGX sampling, multiple importance sampling, layered materials, display transforms) are listed in [CREDITS.md](CREDITS.md).

Trademarks belong to their owners: Claude is a trademark of Anthropic, PBC. KeyShot is a trademark of Luxion; this is an independent project.

## License

Copyright © 2026 13STUDIO. All rights reserved.
Third-party components keep their own licenses; their full texts are in the `licenses` folder.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).
