<p align="center"><img src="docs/img/header.webp" alt="4D CASE HYBRID X: CAD, rendering, CFD and time" width="100%"></p>

# 4D CASE HYBRID X

**[4d.case.13studio.co](https://4d.case.13studio.co)**: the website, with the apps, six projects and all [downloads](https://4d.case.13studio.co/#download).

Four open source Windows apps for design in space and time, by [13STUDIO](https://13studio.co). A shape has three dimensions. The fourth is what happens to it: how it is built, how it moves, and how the air around it changes.

| | |
|---|---|
| [![4D CASE](docs/img/4dcase.webp)](apps/4DCASE/README.md) | **[4D CASE](apps/4DCASE/README.md)**, the modeler. Sketches, solids, surfaces, polygon forms, moving assemblies and engineering drawings, with every step kept in a timeline. |
| [![4D CASE RENDERING](docs/img/rendering.webp)](apps/4DCASE_RENDERING/README.md) | **[4D CASE RENDERING](apps/4DCASE_RENDERING/README.md)**, the studio. 19 photo studios, 124 materials, and pictures that are path traced while you work. |
| [![4D CASE CFD](docs/img/cfd.webp)](apps/4DCASE_CFD/README.md) | **[4D CASE CFD](apps/4DCASE_CFD/README.md)**, the wind tunnel. Writes, meshes and solves a complete OpenFOAM case, and shows drag, downforce and the flow over time. |
| [![4D CASE HUB](docs/img/hub.webp)](apps/4DCASE_HUB/README.md) | **[4D CASE HUB](apps/4DCASE_HUB/README.md)**, the dashboard. Every app, every run and every case on the computer in one window. |

## Build it

1. Download the [source of the apps](https://4d.case.13studio.co/#download), about 34 MB, and unpack it to a short path without spaces, such as `C:\4d.case`. The whole repository (**Code, Download ZIP**) works as well, but it is much larger, because it also holds the website.
2. Start **`build.cmd`**.
3. When it is done, open the folder `4DCASE_HYBRID_X` and start an app.

The script needs [MSYS2](https://www.msys2.org), a free compiler package. If it is missing, the script offers to install it. The first time it also loads the compiler and the libraries, about 1 GB. After that, all four apps build in about 5 minutes on an 8-core PC.

The first download of the compiler, on a PC without it, has not been tested yet. If a step fails, please open an issue with the last lines of the window.

To build one app, or to build again after a change:

```
build.cmd 4DCASE_CFD
```

The names are `4DCASE`, `4DCASE_CFD`, `4DCASE_RENDERING` and `4DCASE_HUB`.

| What you need | |
|---|---|
| Windows | 10 or 11, 64-bit |
| Graphics | OpenGL 3.3. RENDERING needs OpenGL 4.6. |
| For MCP and scripts | Python 3 |
| For flow runs | [OpenFOAM v2606 for Windows](https://www.openfoam.com) and Microsoft MPI |
| For final frames with Cycles, optional | [Blender](https://www.blender.org) |

## Three ways to work

Every app asks at the first start and remembers the answer. **SETTINGS, Control** changes it.

- **By hand.** Mouse, keyboard and typed values. No server runs, and nothing can control the app from outside.
- **Claude.** Claude Code or Claude Desktop drives the app through the [Model Context Protocol](https://modelcontextprotocol.io). The app shows the line to copy.
- **Open source model.** A model on your own computer gets the same tools through any server with an OpenAI-style address, such as [Ollama](https://ollama.com). The model has to support tool calls, and how well it works depends on the model. One small model, Qwen3 8B, was tested: it handled small, clear steps and was unreliable with positions.

With Claude or an open source model, the app asks for a **work folder** before it goes on. The app and its MCP server create data, folders and files only inside that folder, and refuse every other path. Claude Code also has file tools of its own, which the apps can not limit, so start it in the work folder. By hand, no folder is needed.

## Change it

All source of the four apps is here, under the MIT license. Change a file and start `build.cmd` again: only the changed parts are compiled.

| Folder | What is in it |
|---|---|
| `apps/<app>/src` | the C++ source of the app |
| `apps/<app>/python` | the MCP server, the Python client and the chat for open source models |
| `apps/<app>/resources` | icons, fonts, shaders, materials |
| `apps/<app>/third_party` | bundled libraries in source form |
| `design_system` | colors, fonts, logo and the windows all four apps share |
| `build` | the build scripts |

The repository also holds the website: `index.html`, the pages in `apps/*.html`, `projects` and `doc`, and their material in `img`, `code` and `download`. The apps do not need these. [docs/DEPLOY.md](docs/DEPLOY.md) shows how the site is published.

[docs/CUSTOMIZE.md](docs/CUSTOMIZE.md) shows where to start: a new color, a new command, a new studio, a new MCP tool.

## Privacy

No account, no upload, no telemetry. The local servers listen on 127.0.0.1 only and are off when you work by hand. With Claude, what you send goes to Anthropic. With a local model, nothing leaves the computer.

## Limits

A simulation on a coarse mesh is a hint, not an answer, and it does not replace a wind tunnel test. Check drawings and tolerances before you make a part. The apps run on Windows only.

## Tested and not tested

| Apps 0.2.8 | |
|---|---|
| Tested | Version 0.2.8: the windows of the four apps on a 4K screen at a display scale of 150%, sized by a script up to 7680 x 4320. Version 0.2.7: the files of our own projects (STEP, IGES, Parasolid text, OBJ, STL, FBX and `.case`) opened, two parts of each moved, cut, filleted and hidden, saved and opened again. The largest: a motorcycle of 541 parts as STEP and IGES, a design of 3,598 bodies. The build from a clean copy, on a PC with the compiler. The work folder rule in all four apps. Wrong and missing values for every command of 4D CASE and RENDERING, and broken lines on all four MCP servers: none ended a program (version 0.2.4). The motorBike tutorial of OpenFOAM in 4D CASE CFD (version 0.2.0, simpleFoam, 500 iterations): Cd 0.418, Cl 0.066, Cm 0.156, against 0.416, 0.066 and 0.151 in the reference. Two real runs in 4D CASE CFD (version 0.2.3): a steady part followed by a part in time (LES), and a run in time that was stopped and resumed. A real open source model, Qwen3 8B in Ollama 0.40.26 on a graphics card with 8 GB: small steps work (a box with a hole, 10 of 10, 3 to 20 seconds for each request). |
| Not tested yet | The first download of the compiler. The benchmark with 20 million cells. Display scales other than 100% (at 150% only the window size was tested). |
| Known weakness | A fillet does not work on every edge of an imported part. Binary Parasolid (`.x_b`) does not open. A design of thousands of parts can need more than 30 GB of memory at the standard display quality: set Mesh display quality in SETTINGS to 0.4 before it is opened. The same model is not reliable with positions: plates with several holes 0 of 5, and twice it said it was done when it was not. Check what a small model builds, or use a larger one. |

## Credits and references

4D CASE stands on the work of others: [Open CASCADE Technology](https://dev.opencascade.org), [OpenFOAM](https://www.openfoam.com), [Dear ImGui](https://github.com/ocornut/imgui), [Open Image Denoise](https://www.openimagedenoise.org), [tinybvh](https://github.com/jbikker/tinybvh), [Blender](https://www.blender.org) and more. [CREDITS.md](CREDITS.md) lists every component, its license, and the papers behind the methods.

Designed by 13STUDIO, written with Claude (Anthropic) in Claude Code. License: [MIT](LICENSE). To cite the software, use [CITATION.cff](CITATION.cff).
