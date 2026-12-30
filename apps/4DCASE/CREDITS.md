# 4D CASE: credits

## About

*Sketch it, solid it, surface it: a parametric modeller for vehicle and product shapes that hands a clean, watertight
skin to the wind tunnel and the studio.*

**What it does.** Sketch on a plane, then extrude, revolve, loft, sweep, fillet, shell and combine on an Open CASCADE
B-rep kernel. FORM shapes Catmull-Clark subdivision cages and converts them to B-spline surfaces, with Class-A
conversion and G2 / G3 checks; zebra, curvature and continuity analysis show the surface quality. Every step stays in a
timeline with branches, so any value can be changed later. Import STEP, IGES, BREP, STL, OBJ, FBX and DXF / DWG;
export STEP, IGES, BREP, STL and OBJ. Python add-ins, a local JSON-RPC API and an MCP server let Claude model step by
step while you watch.

**Privacy.** Everything runs on this computer: no account, no upload, no telemetry. The API and MCP server listen on
127.0.0.1 only, the Claude session uses your own Claude Code, and a link opens in your browser only when you click it.
Designs are .case files on your disk, so unreleased products stay private.

**Scope.** Made for exterior shapes in millimetres: vehicle bodies, fairings, wings and product housings, built as
clean solids or watertight skins for 4D CASE CFD and 4D CASE RENDERING. Drawings are hidden-line views; CAM, FEA and
drafting standards are left to dedicated tools.

**Built with.** Open CASCADE Technology · Dear ImGui · ImGuizmo · stb · nlohmann/json · glad · Roboto · Inconsolata ·
MSYS2 / MinGW-w64 · Model Context Protocol · Claude (Anthropic). Designed by 13STUDIO and written with Claude in
Claude Code. UI inspired by Autodesk Fusion 360.

### References

| Reference | Used for |
|---|---|
| Catmull E., Clark J. (1978). Recursively generated B-spline surfaces on arbitrary topological meshes. *Computer-Aided Design* 10(6), 350-355. [doi:10.1016/0010-4485(78)90110-0](https://doi.org/10.1016/0010-4485(78)90110-0) | FORM: subdivision cages and their limit surfaces |
| Piegl L., Tiller W. (1997). *The NURBS Book*, 2nd ed. Springer. [doi:10.1007/978-3-642-59223-2](https://doi.org/10.1007/978-3-642-59223-2) | B-spline curves and surfaces, interpolation and fitting |
| Farin G. (2002). *Curves and Surfaces for CAGD: A Practical Guide*, 5th ed. Morgan Kaufmann. [ISBN 978-1-55860-737-8](https://shop.elsevier.com/books/curves-and-surfaces-for-cagd/farin/978-1-55860-737-8) | G0-G3 continuity and curvature checks |
| Klass R. (1980). Correction of local surface irregularities using reflection lines. *Computer-Aided Design* 12(2), 73-77. | zebra (reflection-line) analysis |
| Chien H., Wang C.-C. (2024). Numerical study of motorbike aerodynamic wing kit. *Journal of Mechanics* 40, 313-324. [doi:10.1093/jom/ufae025](https://doi.org/10.1093/jom/ufae025) | the CFD method the watertight skins are made for |

## Thanks

Inspired by Autodesk Fusion 360. Thank you to its team.

Independent project, not affiliated with Autodesk. Fusion 360 is a trademark of Autodesk, Inc.
All icons and the view cube are drawn by 4D CASE itself (`src/ui/Icons.cpp`).

## Made with Claude

4D CASE is made by 13STUDIO. Designed by 13STUDIO and written together with Claude (Anthropic) in Claude Code. Claude also drives 4D CASE through
its MCP server and improves it in loop engineering rounds. Claude is a trademark of Anthropic, PBC.

## Open-source components and tools

| Component | Use | License | Source |
|---|---|---|---|
| Open CASCADE Technology | geometry kernel, STEP / IGES, hidden-line drawings (DLLs in bin\) | LGPL 2.1 + OCCT exception | https://github.com/Open-Cascade-SAS/OCCT |
| Open CASCADE Technology 7.9.3, two source files | the test "is a point inside a solid", compiled again because the packaged library has it wrong (source: third_party/occt_fix) | LGPL 2.1 + OCCT exception | https://github.com/Open-Cascade-SAS/OCCT |
| Dear ImGui (docking) | user interface | MIT | https://github.com/ocornut/imgui |
| ImGui stack layout | toolbar / panel layout helpers | MIT | https://github.com/thedmd/imgui |
| ImGuizmo | move / edit-form manipulators | MIT | https://github.com/CedricGuillemet/ImGuizmo |
| stb_image / stb_image_write | images, PNG / JPEG, deflate | MIT / public domain | https://github.com/nothings/stb |
| nlohmann/json | JSON | MIT | https://github.com/nlohmann/json |
| glad | OpenGL loader | MIT (generator) | https://github.com/Dav1dde/glad |
| Roboto | UI font | Apache 2.0 | https://github.com/googlefonts/roboto |
| Inconsolata | console font | OFL 1.1 | https://github.com/googlefonts/Inconsolata |
| MSYS2 / MinGW-w64 | Windows toolchain and runtime DLLs | GPL + GCC runtime exception, others per package | https://github.com/msys2/MINGW-packages |
| Model Context Protocol | how Claude and other MCP clients talk to 4D CASE | MIT | https://github.com/modelcontextprotocol/modelcontextprotocol |
| Claude Code | Claude + MCP button, loop engineering (not bundled) | Anthropic terms | https://github.com/anthropics/claude-code |

The Windows build ships runtime DLLs from MSYS2 packages (Open CASCADE and the libraries it uses). The build puts
every license text into `licenses\` (one folder per package, collected by `build/stage.py`). Open CASCADE is linked
dynamically, so its DLLs can be replaced by a compatible build (LGPL).

© 2026 13STUDIO · [MIT License](LICENSE) · Design and development by 13STUDIO
