# Mechanical assemblies in 4D CASE

Learnt on MANTA RC (1:10 nitro car, about 550 parts, 101 joints), December 2026. The rule: every part must be producible, must be assembled piece by piece, and must move without touching another part.

## Order of work
1. **Skeleton first.** Axles, shaft centres, hinge points and ball centres as numbers in one file. Every part takes its position from there.
2. **Parts by description** (`part` command: a list of solids and cuts), one script per module, so any part can be built again in seconds.
3. **Production check** after every module: `part.walls` and `asm.screws` (window: INSPECT > Production Check). 250 parts take about 10 seconds. Do not wait until somebody finds it.
4. **Joints**, then `asm.check` at rest and through every motion study.
5. **Assembly order**: every step needs a free way in and a screwdriver that reaches the screw.
6. STEP pack, parts list, tolerance sheet, assembly guide.

## Walls
**Rule (22 December 2026): no own part is thinner than 2 mm anywhere.** That covers webs, lips, fins and the wall beside a screw head too.
Exceptions need a reason in the list `FINE` of `make_list.py`: sheet gaskets, gear and belt teeth, wire, brass nipples, steel tube, rubber. Bought parts keep their real size.
Start with it: a design made for 0.6 to 1.0 mm cannot be thickened afterwards, everything around it has to move. Version 1 of MANTA RC was thrown away for that reason.

Places where thin walls came from, and what cured them:
- **Screw head bore beside a flat side or an edge.** Move the screw in, or make the part wider. Distance hole edge to outside: at least 1 mm.
- **Tapped hole beside a groove or a slot**: the thread shows in the groove. End the groove before the screw boss.
- **Two holes from two directions** that nearly meet (king pin over a bearing seat, set screw beside the end of a hub). Move the bearing, not the hole.
- **A pocket that stops just before a bore**: leaves a skin of 0.1 mm. Either go right through or stop 1 mm before.
- **Cut that ends 0.1 to 0.4 mm before the end of a part** (cone in a tube end, slot in a ring): make the cut longer than the part.
- **Tab and slot joint with a screw between the tabs**: hole radius + 1.1 mm to the slot, slot to the edge 1.5 mm.
- **Lip that holds a bearing**: 0.8 mm. Move the bearing 0.4 mm instead of accepting a 0.2 mm lip.
- **Pipe with a bend radius smaller than half the outside diameter** folds into itself.

How to work through a list of thin places (245 on MANTA RC version 2, 4 left after three rounds):
1. **Look at each one as a section before changing a number.** `thin.py` draws the cut through the thin place, across the wall, with a cross on the point. The number alone does not say which of the two faces has to move.
2. Correct all parts in one round, build only these modules, then check again. Two or three rounds are enough.
3. A thin place of 1 to 2 mm2 at the end of a round is a sharp wedge beside a bore: open the bore to the outside (a notch) or move the end by 0.3 mm.
4. **A wall change is a new part. Repeat the clash check at rest and in motion.** Making walls thicker brought back 4 contacts.
5. Compare the picture from below with the round before: a cut that is too complex can drop one side of a mirrored shape. Cut left and right in two steps.

## Nothing holds by itself
Go through every sleeve, cap and cover and name the thing that stops it from sliding off. The exhaust header of MANTA RC sat on its spigot with a groove, and nothing in the groove.
Cure for a sleeve on a spigot: two set screws from opposite sides, tips in a groove, groove 2 mm away from the end.

## Screws
- M3 x 10 through a 3 mm plate does not reach the far side of a nut that sits 6 to 8 mm away: count seat, plate, gap, full nut height.
- Hold in metal at least 1.0 x diameter, in a standard nut the full nut (0.8 x).
- Clamp ears: clearance hole on the head side, thread on the far side, slit right through.
- Set screws need a flat on the shaft and at least 0.7 mm hub on both sides.
- No thread in a 3 mm carbon plate. Screw from below, nyloc nut on top.

## Interference
- Test the mesh against the mesh with a depth, not only boxes. Ignore pairs that are meant to touch (`may`: belt on pulley, press fits, O-rings).
- **Always through the whole motion**: steering lock, bump and droop, throttle and brake, one turn of the engine, all together. Parts that are clear at rest hit at full lock.
- A flat lever is a hub disc, a round eye and the two outer tangents. Bosses stay inside the plate outline.
- Ball end: one turned ring with a ball socket plus the shank. Keep 0.5 mm to the lever beside it.
- Check **at rest from the modelled pose** (`asm.home` first), with every screw and without blanket exceptions such as "all cables may touch everything". Compare the number of pairs with the run before: fewer pairs means something was skipped.
- In motion each pair is listed at its first contact only. A small depth there can grow: work out the full travel (a throttle slide showed 0.4 mm and really needed 4.7 mm of space).
- Read `not_found` in the answer of `asm.set`. One wrong name (a brake wire) and that part stands still, and the check blames its neighbours.
- Screws that come from both sides of a part need room between their tips. Set screws end exactly on their flat. A nut in a slot lies with its flats against the slot, not with its corners.
- Drive pins in a slotted cup tilt with the steering: slot depth = pin half length x sin(steering + suspension angle) + pin radius + 0.4 mm.
- Leads and hoses cross moving parts: check them against rockers and dampers in every study, not only at rest.

## Assembly
- Shaft end flange inside, bearings from both sides, nut outside. Nothing may be locked in by a lip.
- Screws that sit under a later part are put in first or moved.
- Horizontal and vertical sheets with tabs, slots and captive nuts make a light and stiff chassis.
- Body shell: one piece, **no posts, clips or gaps that can be seen.** The floor plate closes the underside flush with the skin (0.6 mm play), three quarter-turn studs from below (stud, cross pin, spring washer)
  turn in key slots of bosses inside the shell. Refused in review: body posts with clips and also visible carriers with magnets.
- Side plates that stand up between floor and deck (tabs, slots, captive nuts, cross tubes), tall and arched with triangular windows: far stiffer than a flat chassis. Shafts may run in housings bolted to these plates.
- A plate with a shaft through it: the shaft unit goes down beside its place and then sideways through the plate. Leave that way free.
- Tail and wheel arch edges end in a clean closed face, never in a cut that shows the inside.
- Name the way in for every single part (direction, sometimes a step aside first) and let the program push the real shape along it, against everything that is already there: `the project script block.cpp`.
  Do the same with the screwdriver (a 60 mm rod on the screw axis). MANTA RC: 350 steps in half a minute, 30 of them blocked at first although the finished car had no clash.
- A slanted way after a step aside starts from the place after that step. Ours was tested from the old place, and a blocked push rod looked free: test the checker with a part that must fail.
- Order is a cure too: the tank before the servo, the rod from outside with its lower ball end screwed on from inside. Change the order first, then the shape.
- A screw that clamps a lever on a servo spline needs the spline 0.3 mm shorter than the lever, else it clamps the spline and the lever stays loose.

### Assembly guide
One picture per step, straight from the step list (`the project script guide.py`): the new part in full orange pulled back along its way, an arrow, all others light grey.
Look at the number of orange pixels: below 260 the neighbours turn to glass. The view covers part and way, so nothing is cropped. Short lines of parts, one note in orange only where something must be known (oil, thread lock).
350 pictures take 6 minutes; look at all of them as contact sheets (`the project script sheet.py`), then at 8 pages of the PDF. JPEG quality 80 keeps 77 pages at 14 MB.

### STEP pack
Folders by way of making (3D print resin / nylon, CNC, turning, cut from stock, springs, bought), equal parts once with their quantity, `parts_list.csv`, `TOLERANCES.md`. Count files against the list and refuse to write into an old folder.

## 4D CASE commands
| Command | Use |
|---|---|
| `asm.set`, `asm.pose`, `asm.check` | components, joints, studies; one pose; clashes at rest or through a study |
| `part.walls`, `asm.screws` | thin walls; open threads, thin threads, too little hold |
| `group.tree`, `group.into`, `group.material` | assembly / component / part tree, material per part or per component |
| `view.render` with `clip` and `cut` 0, 1, 2 | section picture: flat part colour, hatched in the 4D CASE colours (touching parts differ), hatched in the part colour |
| `export.parts` | many STEP or STL files in one call |
| `asm.set {asm:{bought:[..], walls:2, wall_area:1.5}, merge:true}` | the design itself remembers bought parts and the thinnest wall |
| `knowledge {query}` (MCP tool) | search in these rules and in the manuals of 4D CASE |

## Rebuild and save
- One script builds everything again (`build2.sh`), one step per body for slow shapes, so a change does not start from zero. Save the `.case` file at the end, not only the shell.
- Run a watchdog on the memory of the app (`wd.py`, 12 GB). A hose cut by a torus or a clash check that includes the construction bodies of a free-form skin can take 20 GB.
- Leave construction bodies (`Skin`, `Shell inner` ...) out of every check.
- Doubtful parts one at a time: `RCONE=1 python part.py` prints the name before it is built, the last name is the culprit.
- **Open the saved file once and count the bodies** before calling it saved. Bodies that only help to build others (skins, cutters) are hidden before saving, else they cover the model and slow every opening.

## Kernel habits (OpenCASCADE)
- More than about 8 cutting tools in one batch can lose cuts without an error. End the batch with an `int` step and compare volumes.
- A cut that follows a surface exactly can fail: overlap by 0.01 to 0.1 mm.
- Hollow shell with internal bosses: take the bosses out of the void **before** cutting it, they then grow exactly into the skin.
- Fillets on a free-form shell: first the arches, then the underside, then the rear, each as its own step with `near` points and `tol` 4. A fillet that crosses the end of a feature line can crash: move the line first.
- S-shaped outlines (NACA duct): tangent arcs with `[x,y,r]` corners, never a chain of arcs through points, it shows kinks.
- A part that must follow the skin (servo bracket): take a block and `int` it with the inner shape of the shell.
- Build a socket inside a ball as one revolved profile, not as sphere minus sphere.

## Test the program like a user
- A second copy of the program in its own folder, with its own port and user folder, runs beside the one that builds. Pictures, clicks and films go there, the work goes on.
- Send a click as one burst (move, down, up) and wake the window, else it is lost when the window sleeps. Then look at a picture of the window after every click.
- Restart the building copy after some hours of rebuilds and save before every long check. It closed by itself once after 17 caught kernel faults.
- Close every window that is not needed: standing rule.
