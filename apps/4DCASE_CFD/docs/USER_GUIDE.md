# 4D CASE CFD user guide

The window is the one of 4D CASE: title bar with File and View, save, undo, redo and the open case; workspaces under it
with a ribbon each; BROWSER on the left, Viewport in the middle, CASE SETUP / RESULTS / MESH QUALITY on the right, the
run panels at the bottom and a floating STATUS & COMMAND panel.

## Menus

- **File**: New Case, Open, Open OpenFOAM Case Folder, Open Results of a Run, Recent, Benchmark Validation, Save, Save As,
  Import Vehicle, Export (coefficients as CSV, viewport as PNG), Open in ParaView, System Check, Folders, Settings,
  Start Window, Paper, About, Exit. New Case asks before it drops unsaved changes.
- **View**: show or hide each panel; show or hide geometry, results, wind tunnel, boundary conditions, refinement regions,
  labels and the mesh on the centre plane; Geometry Display, Grid, Background, Perspective, Zoom to Fit, Home View,
  Full Screen, Reset Panel Layout.
- The dot beside the gear at the top right shows the state of OpenFOAM: green ready, yellow one core only, red not found, orange running.

## Ribbon and toolbox

- Click a group name (CASE, INSERT, TRANSFORM ...) for the list of all its tools with their names.
- Drag a tool from that list to the icon row to pin it; drag an icon out of the ribbon to unpin it.
- **S** opens the toolbox search: type a part of a name, Enter runs the tool.
- SETTINGS > Toolbox sets how many icons a group shows and hides tools you do not need.

## Settings

File > Settings, or the gear at the top right. Every change shows at once and is kept.

- **General**: OpenFOAM folder, runs folder, default CPU cores, windows shown at launch, camera.
- **Appearance**: dark or light theme, UI scale (100 to 300 %), font size, toolbar icon size, view cube size, grid, geometry
  colours, viewport background (theme, solid or gradient).
- **Colors**: every colour of the theme in use.
- **Panels**: which panels are open; Reset panel layout.
- **Toolbox**: the tools in the ribbon.
- **Keyboard**: click a shortcut and press the new key.
- **Control**: manual, Claude or an open source model; the work folder; local API and the set-up text for Claude.
- **Presets**: save the look, toolbox, shortcuts and panel layout as a .zip, or load one. A preset of 4D CASE works too, without
  its panel layout. A preset holds no folders and no file names. Reset everything is here as well.

## Shortcuts

| Key | Action |
|---|---|
| Ctrl+Z, Ctrl+Y | undo, redo (case settings; not while a run is going) |
| Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S | new, open, save, save as |
| Ctrl+I | import a vehicle |
| M, R | move, rotate |
| D | geometry display: smooth, mesh, wire, domain |
| F6 | zoom to fit |
| S | toolbox search |
| ` | STATUS & COMMAND on or off |
| Ctrl+Shift+F | full screen |
| Esc | cancel, clear the selection (fixed) |

## Workspaces

- **SETUP**: benchmark or new case, import a vehicle, move / rotate it, tunnel and boundary conditions, reference values.
- **MESH**: Quick / Paper presets, refinement boxes, mesh settings (surface levels, layers, feature edges, location in mesh).
- **SOLVE**: Run, Stop, Write Results Now, Resume (keeps the mesh), solver settings, parallel computing, run folder, earlier results.
- **RESULTS**: Cp on the vehicle, velocity on cut planes, Q-criterion iso-surface, cut planes, streamlines, coefficients, CSV export, PNG, ParaView.

## Viewport

- Middle drag pans, Shift + middle drag or right drag orbits, the wheel zooms at the cursor, middle double-click or F6 fits.
- Click the vehicle to select it (Alt + click selects one region, e.g. the wing). Esc clears.
- View cube: click a face, an edge or a corner, or drag it to turn the view; the small house is the home view. Navigation bar: home, fit, perspective, grid, boundary conditions, labels, then the
  geometry display (SMOOTH, MESH, WIRE, DOMAIN) and the button for geometry colours and background.
- Boundary conditions are drawn like OCV: inlet blue with flow arrows, outlet red, ground green, top purple,
  sides yellow, refinement regions orange with their level. Click a boundary in the BROWSER to highlight it.

## Moving and rotating parts

M = move tool (drag an arrow), R = rotate tool (drag a ring; Ctrl snaps to 5 deg). The PART panel has exact
position, rotation, units, Rotate 90 buttons, Drop to Ground and Centre in Tunnel.

## Your own vehicle

1. File > New Case (paper tunnel, paper boundary conditions).
2. File > Import Vehicle (STL / OBJ, .gz too). Pick the units. A closed (watertight) surface meshes best;
   OBJ groups / STL solids become separate parts in the force breakdown (wing, body, wheels ...).
3. Check the frontal area (SETUP > REFERENCE > Measure Frontal Area), lRef (wheelbase) and the moment centre.
4. MESH > PRESET > Quick Validation for a first answer, then Paper Fidelity for final numbers. CASE SETUP shows estimated cells, memory and time.
5. SOLVE > Run.

## Results

- Cd, Cl, Cm (about CofR, pitch axis +y), Cl front / rear, abs(Cl/Cd), drag and downforce in N and kgf, drag power.
  RANS: mean of the last 20 % of iterations. LES: time mean from "Average from".
- Force breakdown per region (e.g. how much downforce the wing makes).
- Surfaces are written by OpenFOAM at each write time; pick the time in RESULTS.

### Streamlines
RESULTS > DISPLAY > Streamlines opens the STREAMLINES panel. Place the seeds (a line or a grid; they show in yellow),
pick the integration direction and colouring, then Apply. OpenFOAM traces the lines through the saved flow fields.
With "Follow time steps" the lines are traced again for each time step you play.

A sweep traces a vertical rake at many positions across the car in one job, for films and studies:
`sweep x z0 z1 y0 y1 count n` (rake at x from z0 to z1 with n seeds, at count positions from y0 to y1), then
`sweepat k` shows position k at once.

### Time steps of a running case
During a run the view follows the newest time step. Pick an earlier step and it stays on screen; pick the newest one to
follow again. A run with a transient part lists its iterations (t = 300) first and then its seconds (t = 0.05).

### Moved planes and time steps
A cut plane moved with its gizmo stays there for every time step. Each step is cut from its nearest saved flow
fields; the TIME STEPS panel says which fields are used when they differ from the step.

## Command line (STATUS & COMMAND)

`help`, `run`, `stop`, `fit`, `area`, `sample`, `new`, `import`, `importfile <path> [scale]`, `u <m/s>`, `aref <m2>`,
`quick`, `paper`, `les on|off`, `iters <n>`, `cores <n>`, `levels <min> <max>`, `boxlevel <n>`, `folder`, `paraview`, `ws <name>`,
`stream`, `sweep x z0 z1 y0 y1 count n`, `sweepat k`, `streamrange lo hi`, `camera yaw pitch distance tx ty tz [ortho 0|1]`,
`uiscale 1..3`, `theme dark|light`, `settings [page|off]`, `undo`, `redo`,
`preset export|import <file.zip>`, `film on|off` (a clean viewport for screen films), `diagclose`, `startclose`.

## Notes

- OpenFOAM does not like spaces in paths: runs go to Documents\4DCASE_CFD\runs (Settings > General to change).
- The paper's "zero gradient" tunnel walls are written as zero gradient with no flow through the wall (slip), because
  a pure zero-gradient velocity lets air enter through the sides and diverges on bluff cars.
- Spalart-Allmaras DDES and Smagorinsky both ran in tests with the Windows OpenFOAM v2606 build (WALE untested). Keep the LES Courant number near 1-3 (SOLVER shows it); a much larger time step stops the solver at the first step.

## Commands and moved cases

- The command line and the local server check every value. A wrong one changes nothing; the answer says what the command takes.
- A case file names its model with the full path. When that file is gone, the same file is looked for beside the case and in the folders around it,
  so a project that was moved as a whole still opens. Save the case to keep the new place. If nothing is found, a window names the missing file.
