# 4D CASE RENDERING — user guide (0.9)

## 1. The window
Same layout as 4D CASE:
1. **Title row** — File / View, save, undo, redo, the studio tab, SETTINGS (gear).
2. **Workspaces** — STUDIO (import, lights, environment, camera, move), MATERIAL (library, assign),
   RENDER (still, video, Cycles, viewport options). A click on a group name opens its list; drag a tool from the list onto
   the icon row to pin it, drag an icon out of the toolbar to unpin it. S searches all tools.
3. **BROWSER** (left) — environment, floor, camera, lights & boards, the model's parts (eye = show / hide),
   materials in use, saved views. Click to select; right-click lights for duplicate / delete.
4. **Viewport** — real-time path tracing. The line at the top left shows samples, time, triangles and
   whether the image is denoised. View cube top right (click a face, edge or corner, or drag it), navigation bar
   bottom centre.
5. **PROPERTIES** (right) — everything about the selection. Nothing selected = camera and image settings.
6. **LIBRARY** (bottom left) — material balls by category, search, import PBR folders.
7. **SETTINGS** (File > Settings, or the gear) — Appearance holds the UI scale (100 to 300 %) and the sizes of font, icons, view
   cube and material balls; Colors every colour; Keyboard every shortcut; Presets saves all of it as a .zip.

## 2. A studio in five steps
1. **Import** (Ctrl+I): STEP or IGES straight from CAD, or glTF / OBJ / STL. Pick units and up axis if
   "Auto" guesses wrong; *Ultra* tessellation gives the smoothest reflections on large panels.
2. **Materials**: drag balls from LIBRARY onto parts. Edit in PROPERTIES; *Save to library* keeps it.
3. **Light**: the dark studio has a top softbox, a side softbox (it paints the long flank reflections) and a
   rim strip. Add more from LIGHTS. In PROPERTIES move a light *around*, *height*, *distance* — it stays
   aimed at the vehicle — or untick *Aimed* and use the gizmo. Reflection boards bounce light; black flags
   cut reflections and deepen contrast.
4. **Camera**: orbit, then CAMERA > *Save view*. Depth of field: CAMERA > focus icon, then f-stop and
   focus distance in PROPERTIES (select Camera).
5. **Render** (Ctrl+R): STILL IMAGE, VIDEO (turntable, orbit, or a path through saved views), or
   BLENDER CYCLES for a final frame and a .blend file.

The studios *Warm Seamless*, *Light Beam*, *Hard Side Light*, *Rim Silhouette*, *Soft Backlight*, *Aircraft Hangar*,
*Race Garage* and *Blue Vignette*
are set up for the view you have at that moment: turn the vehicle the way you want it first, then pick the studio.
*Aircraft Hangar* looks best with a wide lens (24 to 35 mm). If the jet points the wrong way for your vehicle, use
*Turn studio* by 180 degrees.
*Race Garage* looks best from the front, slightly above the vehicle, with 24 to 35 mm. The camera always stands inside
the room; after a big move pick the studio again.

## 3. Tips for photographic results
- Black paint needs big soft reflections: place a large softbox where the panel "looks" (mirror the camera
  across the panel's normal). The light frames in the viewport show where every light is.
- Lights are invisible to the camera by default (like KeyShot) but appear in reflections.
- Lower *Blur* on the floor for a mirror-like studio floor; raise *Fade radius* for a longer floor.
- *Beam angle* (LIGHT in PROPERTIES) keeps a light in a cone: 30 to 60 degrees draws a pool of light on the floor, a
  small bright softbox with a narrow beam throws a hard shadow.
- Exposure, contrast and tone curve (ACES / AgX) are in PROPERTIES with nothing selected.
- For HDRI lighting load a .hdr (Poly Haven has free studio HDRIs) from ENVIRONMENT.

## 4. From a rendering to a photograph
A clean computer picture is too perfect. Real cars carry marks, and real cameras add their own.
1. **Condition**: click the vehicle, then choose one under CONDITION. *Showroom* is right for most pictures: you hardly
   see the layers, but the reflections stop looking artificial. *Strength* scales it.
2. **Layers**: select a part (or double-click a ball) and open LAYERS. *Add layer* puts a new one on top; the list shows the
   outermost layer first. The arrows change the order, + duplicates, x deletes. Several layers of one kind work well: a
   stack of small and large drops, or fine dust under a few splashes of mud.
3. **Where**: *Facing up* for settled dust, *Low down* with a height for road dirt, *Crevices* for what the sponge misses,
   *Edges* for worn paint. All at 0 means everywhere. *Another pattern* rolls the dice again.
4. **Air**: ENVIRONMENT > AIR. Haze 1 to 3 shows light beams; it works best in dark studios with a narrow beam.
5. **Photograph**: nothing selected > PHOTOGRAPH > *Photo* or *Film*, plus depth of field at f/2.8 to f/5.6.
Scratches and swirl marks show in the highlights only, so they need a small hard light, not a large soft one.

## 5. Files
- Scenes: `.4dcr` (JSON) + `.4dcrm` (binary mesh) side by side.
- Renders: Documents\4D CASE RENDERING\renders.
- Your materials and settings: %APPDATA%\13STUDIO\4DCASE_RENDERING.
