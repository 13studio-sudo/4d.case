# Assemblies, joints and motion studies (4D CASE 0.1.0)

The model is built in its **zero pose** ("modelled pose"). An assembly definition says which bodies belong together, how these groups may move, what drives them
and which motion studies exist. It is saved in the `.case` file. The model itself never moves: poses are display transforms, so every feature stays editable.

In the app: `SOLID > ASSEMBLE > Motion` (study list, play bar, a slider per driven joint, joint values, clash check). By script or by Claude: the commands `asm.*`.

## Definition (`asm.set {asm:{...}}`, `merge:true` adds to what is there)
```json
{"comps":  {"crank": ["Crankshaft", "Main bearing*inner"], "rod": ["Connecting rod"]},
 "joints": [{"name":"crank", "type":"rev", "a":"ground", "b":"crank", "at":[0,0,0], "ax":"x", "x":"z", "lim":[-30,30], "drv":true}],
 "couple": [{"a":"crank", "b":"bell", "ratio":-0.5}, {"terms":[["left",1],["right",1],["case",-2]]}],
 "springs":[{"body":"Spring", "a":"damper", "at":[0,0,9], "b":"shaft", "bt":[0,0,35]}],
 "belts":  [{"body":"Belt", "at":[0,0,0], "ax":"y", "p":3, "z":19, "pul":[[x,z,teeth],[x,z,teeth]], "joint":"layshaft"}],
 "drive":  {"crank":0},
 "studies":{"Run": {"dur":6, "drive":{"crank":"360*8*t", "throttle":"2-2*cos(360*t)"}}}}
```
- `comps`: body names, `*` allowed. Bodies that are in no component stand still (`ground`).
- `joints`: `a` carries `b`. `at` = point, `ax` = axis, `x` = direction of angle zero, all in the zero pose. `lim` in degrees or mm. `drv` = shown as a slider.

| type | free | use |
|---|---|---|
| `fixed` | nothing | two components as one |
| `rev` | turning about `ax` | shafts, hinges, levers |
| `slide` | travel along `ax` | pistons in a keyed bore, servo racks |
| `cyl` | turning and travel | pins, damper rods |
| `ball` | all turning | ball studs, rod ends |
| `planar` | travel in the plane, turning about its normal | washers, cams |
| `inline` | the point of `b` stays on the axis of `a` | a hole that slides along a pin, a wire through a trunnion |
| `pin` | everything but one tilt | dog bones: `ax` = slot normal, `x` = pin direction |

- `couple`: `b = ratio * a`, or a sum of `terms` = 0 (differentials: left + right - 2 case = 0). Degrees and mm.
- Study values are numbers or expressions of `t` (0 to 1): `sin cos` take **degrees**; user parameters may be used.
- Closed loops (four-bar links, suspension, steering) need no special care: give every joint, the solver closes them. **Do not over-constrain**: in a chain with two ball joints use `inline` or `cyl` for the third.

## Commands
`asm.pose {study,t,drive}`, `asm.play`, `asm.stop`, `asm.home`, `asm.values {names}`, `asm.point {comp,at}`,
`asm.sweep {study,steps}` (closing error, limits, range of each joint: run it after each change),
`asm.check {only,skip,may,min,study,steps}` (clashes in mm3, at rest or in motion), `asm.gap {a,b}`, `asm.bake {study,frames,path}` (matrices for a film).

`asm.set` answers with `not_found`: names in the joint list that no body has. Read it every time, such a part stands still while the rest moves.
`asm.check` without a study uses the pose shown now: call `asm.home` first when the modelled position is meant. In a study every pair is listed once, at the first step where it touches, so the depth shown is not the greatest one. A pair with `failed: true` got no answer from the geometry kernel.
`asm.check` first compares the display triangles. Pairs that are more than 0.05 mm apart are finished there (`quick` counts them), all others get an exact boolean.
In motion (`steps`) every pair is measured on the triangles (`depth` in mm): exact booleans of balls in their sockets can take tens of GB. `exact:true` forces them.
Bodies with a large free-form skin (a face with more than 600 poles) and pairs whose boolean gives no answer are measured on their meshes instead:
the answer is then `depth` (mm that the one lies in the other) and `at` (where) in place of a volume. `depth` (default 0.08) is the smallest depth that is reported.
`may: [["*nipple*","*line"], ...]` lists the contacts that are meant to be (press fits, glued strips, hoses on nipples).

## Parts, components, assemblies
Several parts are a **component**, several components an **assembly**, and assemblies can hold assemblies. The place of a part is a path: `Power unit/Engine/Crank drive`.
- Left panel: eye, select, zoom, show only, material and rename work on every level. Drag parts and components onto another one to sort them, or use the right-click menu.
- `group.tree {tree:{"Power unit":{"Engine":{"Crank drive":["Crankshaft","Piston*"]},"Clutch":["group:Clutch"]}}}` sorts a whole project at once, without `tree` it returns the present one.
- `group.into {group,to}`, `group.rename`, `group.ungroup` (one level up), `group.material {group,material}`, `group.visible {group,on,only}`.
- `group:X` in any command means the component or assembly X wherever it is in the tree, with everything in it. Scripts that build into `Clutch` keep working after `Clutch` was sorted into `Power unit`.

## Can it be made? (INSPECT > Production Check)
One window for three checks, a click on a line shows the place:
- **Walls** (`part.walls {min,only,bought,area}`): rays through every part find where it is thinner than it may be. By material: metal 0.6 mm, printed plastic 1.0 mm. `bought` parts and screws are left out (also as `bought:[..]` in `asm.set`).
  `asm.set {asm:{bought:[..], walls:2, wall_area:1.5}, merge:true}` keeps the list and the limit (mm, mm2) in the design: the window and every script then use them without being told. In the left panel: right click > Bought part.
- **Screws** (`asm.screws {wall,hold,skip}`): every body named `.. screw .. MdxL`. *open* = the thread breaks out of the part, *thin* = less than `wall` mm of material around it, *short* = the thread holds on less than `hold` x diameter.
- **Interference**: at rest, through one study, or through all studies (`may` and `skip` of `asm.set` are kept).

## Pictures, films, files
- `view.render {path,w,h,cam,...}`: one picture at any size, without the window.
- Section views (`clip:[nx,ny,nz,d]`, or INSPECT > Section Analysis) show closed cut faces with a dark outline. `cut:0` plain in the colour of the part, `cut:1` hatched in the 4D CASE colours (ember, stone, steel; parts that touch get different ones, and a part keeps its colour while the plane moves), `cut:2` hatched in the colour of the part. Without `cut` the choice of Preferences > Section views counts.
- `view.film {path, ffmpeg, fps, w, h, codec, base:{...}, frames:[{study,t,drive,cam,move,clip,hide,show}]}`: every frame is drawn at full size and goes straight to
  ffmpeg. No screen recording, so the PC can be used and no frame is ever lost. Keep one call below about 600 frames, the app does nothing else meanwhile.
- `export.parts {dir, items:[{file, bodies}], origin}`: one file per part; with `origin:true` each part stands on z = 0 at the origin, ready for the slicer.

## Rules learnt with MANTA RC
1. Model in the zero pose with all links in line, then the joints need no offsets.
2. Name bodies so that a pattern catches a group: `Hub bearing 1 inner`, `Hub bearing 1 outer`.
3. Split ball bearings into inner and outer ring, each belongs to another component.
4. After `asm.set` run `asm.sweep` for each study. A worst error above 0.001 mm means a wrong axis or one constraint too many.
5. Check clashes at rest first, then in motion with 8 to 12 steps per study.
6. Run the production check before any picture is shown: a wall of 0 mm beside a screw head and a groove that opens a thread look like small drawing faults, but the part cannot be made.
7. Leads and hoses with plugs need open slots or notches, a closed hole cannot be assembled.
8. Ball ends are flat on both sides (6 mm wide for a 4.8 ball), otherwise the round housing touches the lever.
