# Third-party components

See [CREDITS.md](../CREDITS.md) for the full list with sources, the thanks and the trademark notes.

| Component | Use | License |
|---|---|---|
| Open CASCADE Technology (7.6 cross build, 7.9 MSYS2 build) | geometry kernel, STEP/IGES, HLR (DLLs in bin/) | LGPL 2.1 with OCCT exception |
| Open CASCADE Technology 7.9.3, two source files in `third_party/occt_fix` | replaces one function that is compiled wrongly in the MSYS2 library | LGPL 2.1 with OCCT exception |
| Dear ImGui 1.93 (docking) + stack layout | UI | MIT |
| ImGuizmo | move / edit-form gizmos | MIT |
| glad | OpenGL loader | MIT |
| stb_image / stb_image_write | images, JPEG, zlib deflate | MIT / public domain |
| nlohmann/json | JSON | MIT |
| Roboto, Inconsolata | UI fonts | Apache 2.0, OFL 1.1 |
| MinGW-w64 runtime (libstdc++, libgcc, winpthread) and other MSYS2 DLLs | C++ runtime and OCCT dependencies | GPL with runtime exception / per package |

OCCT is linked dynamically, so it can be replaced by a compatible build (LGPL relinking requirement).
`build/stage.py` copies the license folder of every MSYS2 package that owns a DLL in bin\ into `licenses\` of the
built app, plus the licenses of the bundled sources above.
