# 4D CASE RENDERING — credits

Designed by 13STUDIO and written together with Claude (Anthropic) in Claude Code. Sister app of 4D CASE.
Claude is a trademark of Anthropic, PBC. KeyShot is a trademark of Luxion; this is an independent project.

## Open-source components

| Component | Use | License | Source |
|---|---|---|---|
| Open CASCADE Technology 7.9 | STEP / IGES / glTF / OBJ / STL import, tessellation (DLLs in bin\) | LGPL 2.1 + OCCT exception | https://github.com/Open-Cascade-SAS/OCCT |
| Open CASCADE Technology 7.9.3, two source files | the test "is a point inside a solid", compiled again because the packaged library has it wrong (source: third_party/occt_fix) | LGPL 2.1 + OCCT exception | https://github.com/Open-Cascade-SAS/OCCT |
| Intel Open Image Denoise 2.3 | denoiser | Apache 2.0 | https://github.com/RenderKit/oidn |
| tinybvh | BVH construction, GPU traversal layout | MIT | https://github.com/jbikker/tinybvh |
| Blender 4.5 LTS (Cycles) | final-frame rendering (blender\ folder, unmodified) | GPL 3 (Cycles: Apache 2.0) | https://www.blender.org |
| Dear ImGui (docking) | user interface | MIT | https://github.com/ocornut/imgui |
| ImGuizmo | move / rotate manipulators | MIT | https://github.com/CedricGuillemet/ImGuizmo |
| GLFW, GLEW | window, OpenGL loader | zlib, BSD/MIT | https://www.glfw.org, https://glew.sourceforge.net |
| GLM | maths | MIT | https://github.com/g-truc/glm |
| stb_image / stb_image_write | images | MIT / public domain | https://github.com/nothings/stb |
| nlohmann/json | JSON | MIT | https://github.com/nlohmann/json |
| Roboto, Inconsolata | fonts | Apache 2.0, OFL 1.1 | Google Fonts |
| MSYS2 / MinGW-w64 | toolchain and runtime DLLs | per package (licenses\msys2) | https://www.msys2.org |

## Methods and papers
- Aila & Laine, "Understanding the Efficiency of Ray Traversal on GPUs" (2009) — BVH node layout and traversal.
- Heitz, "Sampling the GGX Distribution of Visible Normals" (JCGT 2018); Dupuy & Benyoub, "Sampling Visible
  GGX Normals with Spherical Caps" (2023) — specular sampling.
- Veach, "Robust Monte Carlo Methods for Light Transport Simulation" (1997) — MIS, power heuristic.
- Wächter & Binder, "A Fast and Robust Method for Avoiding Self-Intersection" (Ray Tracing Gems, 2019).
- Burley, "Physically Based Shading at Disney" (2012) and the Blender Principled BSDF — layered material model.
- Narkowicz ACES fit; Sobotka AgX (approximation by Wrensch) — display transforms.
