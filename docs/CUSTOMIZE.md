# Change 4D CASE

Every app is one CMake project in `apps/<app>`. After a change, `build.cmd <app>` compiles only what changed and puts the app into `4DCASE_HYBRID_X`.

## Where things are

| You want to change | 4DCASE | 4DCASE_RENDERING | 4DCASE_CFD | 4DCASE_HUB |
|---|---|---|---|---|
| Start and main window | `src/main.cpp`, `src/app/App.cpp` | `src/main.cpp`, `src/App.cpp` | `src/main.cpp`, `src/app/App.cpp` | `src/main.cpp`, `src/MonitorApp.cpp` |
| Panels and buttons | `src/ui`, `src/tools` | `src/ui` | `src/app/AppPanels.cpp`, `src/app/AppChrome.cpp` | `src/MonitorPanels.cpp` |
| The work itself | `src/kernel` (shapes, history, drawings) | `src/scene`, `src/render`, `resources/shaders` | `src/case`, `src/engine`, `src/post` | `src/Collector.cpp`, `src/Library.cpp` |
| Commands for scripts and MCP | `src/api` | `src/Api.cpp` | `src/app/Api.cpp`, `src/app/AppMcp.cpp` | `src/Mcp.cpp`, `src/Tools.cpp` |
| MCP tools | `python/mcp/case4d_mcp.py` | `python/mcp/case4dr_mcp.py` | in the program (`--mcp`) | in the program (`--mcp`) |

## Examples

**A new accent color.** Change `accent` in `design_system/shared_ui/C4dUi.cpp`, then copy the shared files into the apps and build:

```
python build/sync_shared.py
build.cmd
```

For your own use only, SETTINGS, Colors does the same without a build.

**A new command in 4D CASE.** Commands are registered with `add("name", "help", {needed}, function)`. Copy a short one in `src/api/Api.cpp`, such as `view.fit`. It is then available in the command line, to Python, and to MCP through `api_call`.

**A new studio in RENDERING.** `src/scene/Studios.cpp` has one block for each studio, and a list of names at the top. Without code: set the lights in the app and save them as a studio.

**A new mesh or solver default in CFD.** The case files are written in `src/case`. `docs/OPENFOAM_CORE.md` lists each OpenFOAM file and the code that writes it.

**An add-in for 4D CASE.** `apps/4DCASE/addins/HelloCube` is a small one to copy.

## Shared windows

SETTINGS, the start choice and ABOUT come from `design_system/shared_ui`. Change them there, not in the copies: `python build/sync_shared.py --check` finds copies that differ. The rules for sizes, colors and text are in `design_system/README.md`.

## Work without a window

Tests and films can run hidden: `C4D_BACKGROUND=1600x900` for 4D CASE, `C4DR_BACKGROUND=1600x900` for RENDERING, `--offscreen 1600x900` for CFD, and `--shot file.png` for CFD and the HUB. `C4D_USER_DIR`, `C4D_CFD_USER_DIR` and `C4D_HUB_USER_DIR` point to a settings folder of your own, so a test does not touch your real settings.
