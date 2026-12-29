# 4D CASE CFD

**A virtual wind tunnel for cars and motorbikes: import a vehicle, run OpenFOAM, and read Cd, Cl, Cm, downforce and the flow around it.**

4D CASE CFD 0.2.6 · Windows 10 / 11 (64-bit) · Part of 4D CASE HYBRID X by 13STUDIO

## Overview

4D CASE CFD turns a vehicle surface (STL / OBJ) into a complete OpenFOAM wind-tunnel case, runs it, and shows the
results: force coefficients, surface pressure, velocity on cut planes, vortices and streamlines. It is for designers
and engineers who want aerodynamic numbers without writing OpenFOAM dictionaries by hand, and for researchers who
want to reproduce a published case. In the 4D CASE suite it is the wind tunnel between the modeller (4D CASE) and the
studio (4D CASE RENDERING).

## Features

- **Wind tunnel set-up**: tunnel size, inlet speed (any case, benchmarks included), moving ground, boundary conditions drawn on the model, parts that can be moved and rotated.
- **Meshing**: snappyHexMesh with surface and region refinement levels, layers and feature edges; Quick and Paper presets; cell, memory and run-time estimates; MESH QUALITY after meshing.
- **Solving**: steady RANS (simpleFoam), then transient LES (pisoFoam), in parallel with MS-MPI; RUN PROCESS, RESIDUALS, FORCE COEFFICIENTS and the live OPENFOAM LOG.
- **Benchmark validation**: three ready cases with reference values: the motorbike wing kit of Chien & Wang (2024) and the OpenFOAM motorBike tutorials (RANS and LES).
- **Results**: KEY RESULTS (Cl, Cd, Cm, downforce, L/D), force breakdown per part, pressure and velocity colour maps (ParaView presets), Q-criterion iso-surface, movable cut planes, time-step playback.
- **Streamlines**: line, grid, point-cloud and single-point seeds, focus picked on the vehicle, line or arrow mode, seed gizmo.
- **Parallel and GPU**: parallel plan per case (processes, decomposition, cluster hosts); CPU or GPU choice (GPU pressure solver through petsc4Foam where OpenFOAM provides it).
- **Peer review**: every run is a complete, plain OpenFOAM case, kept case by case with every written time, a README.txt that lists every parameter with its formula and source, and the log of every step. It opens in ParaView (`case.foam`) and Tecplot 360 (OpenFOAM loader) without 4D CASE CFD.
- **Safety**: a pre-run check for memory and other OpenFOAM jobs, with a run queue; a System check window that lists what is missing.
- **Same window as 4D CASE**: the same title bar, File and View menus, ribbon, view cube and SETTINGS. UI scale from 100 to 300 %, font size, icon size, dark or light theme and all colours change at once.
- **Your own workspace**: pin tools to the ribbon, search every tool with **S**, set your own shortcuts, dock the panels where you want them, and save it all as a preset (.zip).
- **Undo and redo** of the case settings (Ctrl+Z, Ctrl+Y).
- **Claude integration**: a built-in MCP server with 4 tools, a local API for 4D CASE HUB, and an MCP panel with status, setup and recent calls.

## Requirements

- Windows 10 or 11, 64-bit
- OpenGL 3.3 graphics driver
- [OpenFOAM v2606 for Windows](https://www.openfoam.com/download) (the solver; installed separately, per user, no administrator rights needed)
- [Microsoft MPI 10](https://learn.microsoft.com/message-passing-interface/microsoft-mpi) to use more than one CPU core (optional)
- [ParaView](https://www.paraview.org/download/) for further post-processing (optional)
- Memory: about 1.3 GB per million cells while meshing; 32 GB or more for the 15-million-cell benchmark

The **System check** window at start-up tests each item and shows the download link or command for anything missing.

## Installation

4D CASE CFD is portable, so there is nothing to install.

1. Run `build.cmd` of the GitHub repository. It puts the app into `4DCASE_HYBRID_X\4DCASE_CFD`. Use a path without spaces: OpenFOAM does not accept them.
2. Start `4D CASE CFD.exe` in that folder.
3. Keep the folder together (`bin`, `resources`, `samples`, `licenses`). Settings are stored per user (see [Data and settings](#data-and-settings)).

## Usage

1. **Benchmark**: the start window offers the three benchmark cases (default: LES_RL9-10_v100ms, the paper's motorbike with the closed wing at 100 m/s). **SOLVE > Run**, choose CPU or GPU, and RESULTS compares Cd, Cl and Cm with the reference.
2. **Your vehicle**: **File > New Case**, then **File > Import Vehicle** (STL / OBJ, choose the units). It is placed on the ground inside the refinement regions. Air flows along +X and Z is up. Move with **M**, rotate with **R**.
3. **CASE SETUP** walks through geometry, tunnel and boundaries, mesh, solver, reference values and run. **MESH > PRESET > Quick Validation** gives a first answer; **Paper Fidelity** gives final numbers.
4. **RESULTS**: KEY RESULTS and the force breakdown; double-click a legend to change the colour map; drag a cut plane's arrow to move it; **TIME STEPS** plays the run; **RESULTS > DISPLAY > Streamlines** traces the flow.
5. The **STATUS & COMMAND** box takes commands (`help` lists them), for example `bench 1`, `u 60`, `cut y 0.2`, `stream`, `run`.
6. Text too small or too large? **File > Settings > Appearance > UI scale**.

More: [docs/USER_GUIDE.md](docs/USER_GUIDE.md) and [docs/BENCHMARK.md](docs/BENCHMARK.md).

## For research

4D CASE CFD is not a black box. [docs/OPENFOAM_CORE.md](docs/OPENFOAM_CORE.md) maps every OpenFOAM file of a case to
the function that writes it (`src/case/CaseIO.cpp`), with the boundary conditions, schemes and solver settings it
writes. [docs/RULES.md](docs/RULES.md) is how results are kept: folder by folder, case by case, project by project,
every parameter traceable.

## Three ways to control it

The first start asks how you want to work. The answer is remembered, and SETTINGS > Control changes it, or asks at every start.

| Mode | What it does |
|---|---|
| **Manual control** | You work with mouse and keyboard. No server runs, and the MCP server refuses commands. |
| **Claude (MCP)** | Claude Code or Claude Desktop drives the app step by step. The window shows the line to copy. |
| **Open source model (MCP)** | A model on your own computer drives it, for example with Ollama. `python/open_model/open_model_chat.py` gives the model the same tools. It needs Python 3 and a model that can call tools. |

**Work folder.** Claude and an open source model need a folder that you choose in the same window. The app then writes everything it makes
only into this folder: `<folder>\4DCASE_CFD\...` when no path is given. It refuses a path outside, also through `..`, a link or a short name.
Without a folder no server runs. The app still opens files from other places, and its own settings and logs stay in your user folder.
Manual control needs no folder and has no such limit. Claude Code has file tools of its own, which this rule does not reach, so start it in the work folder.
A hidden start by a script needs both in `settings.json`: `"control": {"mode": "claude", "folder": "D:\\Work"}`. OpenFOAM needs a folder without spaces.

## Claude integration (MCP)

4D CASE CFD works with Claude through the Model Context Protocol (MCP). The **MCP** panel shows the exact
configuration for your installation, with Copy buttons.

| | |
|---|---|
| MCP server | `"<folder>\bin\4DCASE_CFD.exe" --mcp` (built in, no Python needed) |
| Local API | 127.0.0.1:47420 (JSON-RPC 2.0, one message per line), used by 4D CASE HUB |
| Tools | 4: cfd_status, list_runs, run_results, cfd_call |

Claude Code:

    claude mcp add 4dcase-cfd -- "<folder>\bin\4DCASE_CFD.exe" --mcp

Claude Desktop (`claude_desktop_config.json`):

    {"mcpServers": {"4dcase-cfd": {"command": "<folder>\\bin\\4DCASE_CFD.exe", "args": ["--mcp"]}}}

Everything stays on your computer: the API listens on 127.0.0.1 only. The MCP server and the API can read results and
drive the open app, but they cannot stop a run or delete files.

## Data and settings

| What | Where |
|---|---|
| Settings, layout, session log | `%APPDATA%\13STUDIO\4DCASE_CFD` |
| Runs (complete OpenFOAM cases) | `<folder>\runs\<case>\<case>_<date-time>\` (or `Documents\4DCASE_CFD\runs` when the folder is read-only or has spaces) |
| MCP call log | `%APPDATA%\13STUDIO\4DCASE_CFD\mcp_calls.jsonl` |
| Run queue (shown by 4D CASE HUB) | `%PUBLIC%\4DCASE_CFD\queue\<id>.json` |

## The 4D CASE suite

| App | Role |
|---|---|
| **4D CASE HUB** | Dashboard: every tool live, runs and queue, case library, storage, Claude |
| **4D CASE** | Modeller: concept, reference image or STEP / STL to a confirmed geometry |
| **4D CASE CFD** | Virtual wind tunnel on OpenFOAM: Cd, Cl, Cm, pressure, velocity, vortices |
| **4D CASE RENDERING** | Studio: the vehicle in light and materials, with the airflow around it |

## Change it yourself

The full source is in `src` of this app in the GitHub repository. `build.cmd` in the top folder builds all four apps, or one of them:

    build.cmd 4DCASE_CFD

## About

*A virtual wind tunnel on your own computer. Bring a car or a motorbike, run OpenFOAM, and read the drag, the downforce
and the flow around it, in a case you can check line by line.*

**What it does.** Open a vehicle surface (STL / OBJ) or one of the benchmark cases. 4D CASE CFD writes a complete
OpenFOAM wind-tunnel case (`blockMeshDict`, `snappyHexMeshDict`, `controlDict`, `fvSchemes`, `fvSolution`, the `0/`
fields with moving ground and rotating wheels, `forceCoeffs`), meshes it with snappyHexMesh, solves steady RANS with
simpleFoam and transient LES or SA-DDES with pisoFoam on every CPU core, and shows Cd, Cl, Cm, surface Cp, cut planes,
streamlines and Q-criterion iso-surfaces. Every run stays as a plain OpenFOAM case with a README.txt that lists each
parameter with its formula, so it opens in ParaView and Tecplot 360 without this app.

**Privacy.** Everything runs on this computer: no account, no upload, no telemetry. The API and MCP server listen on
127.0.0.1 only, and MPI reaches other machines only when you list cluster hosts yourself. Geometry, cases and results
stay on your disk, so proprietary vehicles and unpublished research stay private.

**Scope.** Tuned for the external aerodynamics of road vehicles and motorbikes: incompressible air (Mach below 0.3, up
to about 100 m/s), Reynolds numbers of 10⁶ to 10⁸, a rectangular wind tunnel with moving ground, snappyHexMesh on a
triangulated surface, k-ω SST for RANS and Smagorinsky, WALE or SA-DDES for LES. Other flows can be set up, but the
presets and defaults are written for this one.

**Built with.** OpenFOAM · Microsoft MPI · ParaView colour maps · Dear ImGui · nlohmann/json · stb · Roboto ·
Inconsolata · MinGW-w64 · Model Context Protocol · Claude (Anthropic). Designed by **13STUDIO**, written with
**Claude** in Claude Code.

### References

| Reference | Used for |
|---|---|
| Chien H., Wang C.-C. (2024). Numerical study of motorbike aerodynamic wing kit. *Journal of Mechanics* 40, 313-324. [doi:10.1093/jom/ufae025](https://doi.org/10.1093/jom/ufae025) | benchmark case and method: wind tunnel, mesh levels, Cd / Cl / Cm, validation |
| Weller H.G., Tabor G., Jasak H., Fureby C. (1998). A tensorial approach to computational continuum mechanics using object-oriented techniques. *Computers in Physics* 12(6), 620-631. [doi:10.1063/1.168744](https://doi.org/10.1063/1.168744) | OpenFOAM |
| Patankar S.V., Spalding D.B. (1972). A calculation procedure for heat, mass and momentum transfer in three-dimensional parabolic flows. *Int. J. Heat Mass Transfer* 15(10), 1787-1806. [doi:10.1016/0017-9310(72)90054-3](https://doi.org/10.1016/0017-9310(72)90054-3) | SIMPLE (simpleFoam, steady RANS) |
| Issa R.I. (1986). Solution of the implicitly discretised fluid flow equations by operator-splitting. *J. Comput. Phys.* 62(1), 40-65. [doi:10.1016/0021-9991(86)90099-9](https://doi.org/10.1016/0021-9991(86)90099-9) | PISO (pisoFoam, transient LES) |
| Menter F.R. (1994). Two-equation eddy-viscosity turbulence models for engineering applications. *AIAA Journal* 32(8), 1598-1605. [doi:10.2514/3.12149](https://doi.org/10.2514/3.12149) | k-ω SST (RANS) |
| Spalart P.R., Allmaras S.R. (1992). A one-equation turbulence model for aerodynamic flows. AIAA Paper 92-0439. [doi:10.2514/6.1992-439](https://doi.org/10.2514/6.1992-439) | Spalart-Allmaras |
| Spalart P.R., Deck S., Shur M.L., Squires K.D., Strelets M.Kh., Travin A. (2006). A new version of detached-eddy simulation, resistant to ambiguous grid densities. *Theor. Comput. Fluid Dyn.* 20, 181-195. [doi:10.1007/s00162-006-0015-0](https://doi.org/10.1007/s00162-006-0015-0) | SA DDES (LES) |
| Smagorinsky J. (1963). General circulation experiments with the primitive equations. *Monthly Weather Review* 91(3), 99-164. [doi:10.1175/1520-0493(1963)091<0099:GCEWTP>2.3.CO;2](https://doi.org/10.1175/1520-0493(1963)091%3C0099:GCEWTP%3E2.3.CO;2) | Smagorinsky sub-grid model |
| Nicoud F., Ducros F. (1999). Subgrid-scale stress modelling based on the square of the velocity gradient tensor. *Flow, Turbulence and Combustion* 62, 183-200. [doi:10.1023/A:1009995426001](https://doi.org/10.1023/A:1009995426001) | WALE sub-grid model |
| Hunt J.C.R., Wray A.A., Moin P. (1988). Eddies, streams, and convergence zones in turbulent flows. Center for Turbulence Research, *Proceedings of the Summer Program 1988*, 193-208. [NTRS 19890015184](https://ntrs.nasa.gov/citations/19890015184) | Q-criterion iso-surfaces |
| Moreland K. (2009). Diverging color maps for scientific visualization. *Advances in Visual Computing (ISVC 2009)*, LNCS 5876, 92-103. [doi:10.1007/978-3-642-10520-3_9](https://doi.org/10.1007/978-3-642-10520-3_9) | Cool to Warm colour maps |

### Open-source cases, components and tools

| Component | Use | License | Source |
|---|---|---|---|
| OpenFOAM (openfoam.com) | meshing and solvers: blockMesh, snappyHexMesh, simpleFoam, pisoFoam (not bundled) | GPL 3 | https://develop.openfoam.com/Development/openfoam |
| OpenFOAM motorBike tutorials | benchmark cases: `simpleFoam/motorBike` (RANS) and `pisoFoam/LES/motorBike` | GPL 3 | https://develop.openfoam.com/Development/openfoam/-/tree/master/tutorials/incompressible |
| Microsoft MPI | parallel runs on every core (not bundled) | MIT | https://github.com/microsoft/Microsoft-MPI |
| ParaView | colour map presets; every case opens in it (`case.foam`, not bundled) | BSD 3-Clause | https://github.com/Kitware/ParaView |
| Dear ImGui (docking) | user interface | MIT | https://github.com/ocornut/imgui |
| nlohmann/json | JSON | MIT | https://github.com/nlohmann/json |
| stb_image, stb_image_write | image and PNG input / output | MIT / public domain | https://github.com/nothings/stb |
| Roboto | interface font | Apache 2.0 | https://github.com/googlefonts/roboto |
| Inconsolata | log font | SIL OFL 1.1 | https://github.com/googlefonts/Inconsolata |
| MinGW-w64 / GCC runtime | C++ runtime (linked statically) | GPL 3 with GCC Runtime Library Exception | https://www.mingw-w64.org |
| Model Context Protocol | how Claude and other MCP clients talk to the app | MIT | https://github.com/modelcontextprotocol/modelcontextprotocol |
| Claude Code | Claude + MCP (not bundled) | Anthropic terms | https://github.com/anthropics/claude-code |

Trademarks belong to their owners: OPENFOAM® is a registered trademark of OpenCFD Ltd; this software is not approved or
endorsed by OpenCFD Ltd, producer and distributor of the OpenFOAM software via www.openfoam.com. Claude is a trademark
of Anthropic, PBC. ParaView is a trademark of Kitware, Inc. Tecplot 360 is a trademark of Tecplot, Inc.

### License

Copyright © 2026 13STUDIO. Released under the [MIT License](LICENSE). Design and development by 13STUDIO.
Third-party components keep their own licenses; their full texts are in the `licenses` folder.

## Changelog

See [CHANGELOG.md](CHANGELOG.md).
