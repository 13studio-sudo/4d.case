# How surfaces work: what the reference models show

This page is built from measuring 20 professional and hobby models in `ref_3d` (2026-11-24): 9 vehicles and bodies,
then 6 frames, engines and race-bike / car bodies, then 5 chassis parts (shock, fork, wheels, swingarm). The tool is
`tools/claude_drive/step_stats.py`: surface type of every face, B-spline degree, control-net size, spans, rational or
not, per part. Data: `studies/data/*.json`. Model cards: `studies/README.md`.

## The numbers

| model (tool) | faces | B-spline | plane | cyl | torus | cone+sph | B-spline degrees (top) | rational | single-span | ctrl pts (median) | spans (median) |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Le diamant noir, MotoGP fairing study (Fusion, the designer) | 2,114 | 57% | 8% | 14% | 16% | 5% | 3x3 1038, 2x2 55, 1x3 49, 3x5 32 | 7% | 13% | 40 | 8 |
| Rocketman cruiser (Fusion) | 16,235 | 29% | 37% | 24% | 5% | 5% | 3x3 2913, 1x3 1614, 2x3 112 | 40% | 35% | 20 | 4 |
| XS 650 flat track (SolidWorks) | 35,204 | 11% | 46% | 29% | 8% | 7% | 2x3 1738, 3x3 995, 1x3 571, 1x2 420 | 77% | 36% | 30 | 4 |
| McLaren F1 (SolidWorks) | 5,407 | 42% | 12% | 29% | 13% | 4% | 2x3 821, 1x3 662, 3x3 619, 5x5 58 | 52% | 41% | 24 | 4 |
| Ferrari SF71H F1 (SolidWorks) | 12,646 | 74% | 9% | 10% | 5% | 2% | 1x1 6459 (helmet mesh), 2x3 2094, 3x3 374, 5x5 35 | 23% | 79% | 4 | 1 |
| Mercedes F1 concept (SolidWorks) | 13,318 | 67% | 14% | 14% | 4% | 1% | 1x1 6459 (helmet mesh), 2x3 1557, 3x3 459 | 19% | 82% | 4 | 1 |
| Ferrari F1 car (SolidWorks, IGES) | 668 surf. | - | - | - | - | - | 1x1 410, 3x3 107, 1x3 87, 2x3 60 | 31% | 86% | 4 | 1 |
| Brabham BT62 (polygon model exported) | 251,514 | 0% | 100% | 0% | 0% | 0% | - (every face a flat triangle) | - | - | - | - |
| Ferrari 499P (SolidWorks native only) | - | - | - | - | - | - | renders studied only | | | | |
| Triumph T120 frame + swingarm (SolidWorks) | 2,425 | 24% | 24% | 34% | 11% | 8% | 2x3 448, 3x3 62, 1x3 49 | 99% | 32% | 30 | 4 |
| Ducati 1100DS engine (Creo / SolidWorks) | 10,532 | 16% | 24% | 39% | 12% | 9% | 3x3 1641 | 36% | 13% | 35 | 6 |
| Honda CBR600RR engine (CATIA, one body) | 9,109 | 7% | 38% | 16% | 2% | 3% | 5x5 506, 1x5 49, 4x5 29; plus 35% linear-extrusion faces | 0% | 26% | 54 | 2 |
| 2.0 L 4-cyl engine (Creo) | 29,723 | 8% | 29% | 42% | 11% | 10% | 3x3 2234 | 83% | 6% | 44 | 8 |
| Radical 999 race bike on Ducati 999 (SolidWorks, Parasolid) | - | - | - | - | - | - | x_t only: renders studied | | | | |
| Seguracing hypercar / F1 2020 (CATIA native only) | - | - | - | - | - | - | renders studied only | | | | |
| Ohlins DU362 shock + Ducati 1198 link (SolidWorks) | 3,085 | 27% | 15% | 33% | 14% | 12% | 2x3 649, 1x3 149 | 81% | - | 24 | 3 |
| Ohlins FG9700 fork + wheel, disc, calipers, clamps (SolidWorks) | 3,896 | 8% | 31% | 39% | 13% | 10% | 2x3 276, 1x3 23 | 92% | - | 24 | 3 |
| 5-spoke rear wheel, one solid (SolidWorks) | 840 | 50% | 7% | 33% | 7% | 3% | 2x3 420 | 100% | - | 42 | 6 |
| 17 in superbike front wheel, tyre, rotor (IGES) | 1,008 B-spl. + 884 revolved | - | - | - | - | - | 1x1 414 (planes, IGES style), 3x3 266, 2x3 186; 42 instanced sub-figures | 45% | 71% | 16 | 1 |
| Ducati Panigale 1199 rear train: swingarm, wheel, shock (CATIA, IGES) | 5,512 B-spl. + 16,177 revolved | - | - | - | - | - | 5x5 4264, 6x6 814 (CATIA) | 0% | 62% | 36 | 1 |

Per part (the split that matters):

| part kind | examples | faces mostly | B-spline mix |
|---|---|---|---|
| Free-form bodywork | Le diamant noir fairing 77%, swingarm 96%, rider 100%; Rocketman tank/body part 94%; McLaren body 70%; XS 650 seat shell 54%, tank 39% | B-spline | Fusion: 3x3 multi-span (8-64 spans, 40-200 control points) = converted T-spline; SolidWorks: 2x3 rational + 3x3 (lofts, boundary surfaces, fillets); McLaren body also 54 patches of 5x5 (high degree, Class-A style) |
| Wheels / rims | XS 650 spoked rims 0%; SF71H wheels 34-36%; McLaren wheels 32-55%; 5-spoke rear wheel 50%; FG9700 front wheel 27%; rim alone 4% | cylinder, torus, plane, sphere | the rim and hub are revolved (cylinders, tori); the spokes are lofted and filleted (2x3 rational) and patterned round the axle (the IGES wheel keeps them as instanced sub-figures) |
| Brake discs, calipers, clamps | Brembo 320 disc 0% (358 cylinders: patterned holes); AP calipers 0%; triple clamps 0%; master cylinder 19%; lever 44% | cylinder + plane + cone | prismatic, drilled and patterned; only hand-shaped parts (levers) carry B-splines |
| Shock absorber | Ohlins top casting 49% (2x3 + 1x3), valves 19%, adjuster 14%; tubes, eyes, caps 0-5% | cylinder + torus | revolved body, coil spring, one cast head with free-form blends; link plates 26% |
| Single-sided swingarm | Panigale 1199 (CATIA 5x5 / 6x6) | B-spline casting skin + revolved hub | a casting: free-form arm, revolved eccentric hub, machined pads |
| Tyres | XS 650 flat-track tyres: 3,900+ faces each, 0% B-spline | plane + torus | tread blocks modelled as faceted solids around a revolved carcass |
| Frame, tubes, exhaust | XS 650 frame 1% B-spline (cyl 393, torus 60); silencer tube 0%; Triumph top tube and down tube 0% | cylinder + torus | tubes swept along paths: straight runs = cylinders, bends = tori |
| Frame nodes, lugs, brackets | Triumph steering head 34% (172 faces, all 2x3), lower attach 31%, engine bracket 48%, rear sub frame 27% | cylinder + plane + 2x3 rational | where tubes meet a head stock or a plate, the joint is a lofted or filleted 2x3 rational patch; the tubes stay cylinders right up to it |
| Swingarm (CAD) | Triumph swingarm 4% B-spline (plane 122, cyl 105, torus 29) | plane + cylinder + torus | box / tube sections, extruded and filleted (contrast: The designer's FORM swingarm is 96% B-spline) |
| Castings: crankcase, covers, heads | Ducati covers 14-28%, crankcases 22-25%, cylinder 8-33%; 2.0 L sump lower 42%, valve cover 15%, head 8% | cylinder + plane + torus, then 3x3 B-spline | prismatic core, then drafted walls and blends; the free-form share is the casting skin between bosses |
| Engine internals: crank, rods, gears, rings | 2.0 L crankshaft, timing gear, oil ring, timing belt 0%; con-rod 5% | cylinder + plane + cone | turned and extruded parts; teeth and belt cogs are patterned planes |
| Engine, covers, calipers, levers | XS 650 head 26%, block 17%, side covers 33-51%, caliper 13-19%; grips 0% | plane + cylinder + cone + torus | B-splines are 2x3 rational (variable fillets, drafts) |
| Fork | Le diamant noir fork 25%; XS 650 fork legs 26% | cylinder + torus + plane | revolved and extruded, filleted |
| Helmets / riders | SF71H / Mercedes helmet 99% "B-spline" of degree 1x1 (6,459 flat quads) | 1x1 patches | a polygon mesh converted to surfaces, not CAD |

## What it means: the logic of surfaces

1. **Two worlds, chosen by part.** Mechanical parts are planes, cylinders, cones and tori: sketch, extrude, revolve,
   sweep, fillet. Their few B-splines are fillets and blends (rational 2x3). Bodywork is B-spline. Even the best
   free-form models keep the mechanical parts analytic. This matches the designer's rule: FORM for exterior, CAD for mechanical.
2. **Fillets are tori.** A constant-radius fillet on a straight or circular edge becomes a torus (or a cylinder). On a
   curved edge it becomes a rational 2x3 B-spline strip. That is why every mechanical part has 5-16% tori: fillets
   are what make a CAD part look finished.
3. **The degree tells the tool.**
   - **3x3 multi-span**: converted T-spline / SubD (Fusion Form): one B-spline face per smooth region, many spans
     (8-64), seams only at creases and star points.
   - **2x3 rational**: SolidWorks lofts / sweeps of arcs and fillets.
   - **1x3**: a spline extruded straight (degree 1 along the extrusion): flat-sided ruled faces such as side panels, wings.
   - **5x5 single-span**: high-degree Class-A patches (McLaren body, the helmet visors).
   - **1x1**: in STEP, with thousands of 4-point patches, a polygon mesh in disguise. In IGES, a 1x1 patch is often
     just a plane (IGES writers store planes as bilinear B-splines), so check the count and context.
   - **5x5 / 6x6 everywhere**: CATIA's default, not necessarily Class A.
4. **Large faces, few seams.** Good free-form bodies have **few, large faces**, and their edges sit only on feature lines
   (creases, panel splits) and at star points. The designer's fairing has 688 faces for the whole fairing, with medians of 44
   control points and 8 spans per face. A seam in the middle of a smooth area is a defect, because the highlight
   breaks there.
5. **Feature lines carry the design.** On the Rocketman tank, the patch boundaries are the character lines: the
   sharp line round the tank, the tank / side-cover split, the seat edge. On the McLaren they are the door, intake and
   panel cuts. Surfaces are laid out between feature lines, not on a grid.
6. **Panels are separate bodies.** In every model the bodywork is several bodies: tank, seat shell, side covers, tail,
   fenders. On the cars it is the body, lights, wings, floor. Each is simple; together they read as one design.
7. **Tread and detail are solid features.** Tyre tread, louvres, perforations (XS 650 silencer) are patterned solid
   features on a simple base, not sculpted surface.
8. **Frames are tubes plus nodes.** The Triumph frame (and the Radical 999 trellis in its renders) is straight and
   bent tubes, which stay pure cylinders and tori, joined at a few nodes: steering head, swingarm bracket, engine
   mounts. Only the nodes carry B-splines (2x3 rational blends). Build a frame as swept tubes on a 3D sketch of the
   centrelines, then plates and lugs at the nodes, then fillets.
9. **Engines are castings over a prismatic core.** About 85-90% of an engine is analytic: bores, bosses, shafts, bolt
   holes, fins. The B-splines (3x3 in Creo, 5x5 in CATIA) are the drafted casting skin and the blends between bosses.
   A good engine stand-in for a styling model is a few blocks and cylinders (crankcase, cylinder, head, covers) with
   generous fillets and finned cylinders as patterned extrusions.
10. **Chassis parts are revolved + patterned.** Wheels, discs, fork legs, shocks and caps are revolutions with
    patterned holes and spokes. The free-form share is only where a part is cast or hand-shaped: spokes (lofted,
    filleted), shock head, swingarm, levers. Build the spoke once and pattern it.
11. **One body is a smell.** The CBR600RR engine is a single 9,050-face body with 35% linear-extrusion faces: hard to
    edit and impossible to break down. Keep one body per real part.
12. **How the designer made their fairing** (`le-diamant-noir` Modelling.png): one Fusion FORM cage over a side photo of the
   MotoGP bike. The cage is coarse, about 12-15 spans along the fairing, and its edges follow the silhouette and the
   main lines. The rider is a FORM cage too. Then it is converted and meshed for CFD (SnappyHexMesh.png).

## The gold sample: le-diamant-noir (2026-11-25)

The designer set their own MotoGP study as the bottom line of surfacing quality for 4D CASE. What it shows:

- **A coarse cage.** About 12-15 spans along the whole fairing and 4-6 across, black points only where needed, pairs of
  points only to hold a sharp edge. Smoothness comes from the subdivision, not from many points. A dense or noisy cage
  is never smooth.
- **How the designer builds it** (2026-11-25): plain polygon meshes, very simple, then Smooth Mesh Preview level 3 (keys
  screen and side panels are ONE cage. A strip of 13 rectangles runs on without a break from the screen lip down along
  the side panel's top band; continuous quad strips are what make the surface smooth. Narrow rectangles (about 10-15 mm)
  along every edge (top edge, rear edge, bottom, screen lip) make the edges sharp, instead of creases.
  cover, seat / tail, belly, fender), 2-5 spans along and 2-4 across, big flat facets, and a narrow band of support edges
  along every open edge (it keeps the edge crisp and turns it in for the thickness).
- **Open shells, no caps.** The fairing, tail and seat cover are panels open underneath and where they meet other parts.
  Nothing is a closed tube with a lid. An n-gon cap (build 3a's tank: one 16-gon, so a 16-way star pole) can never be
- **Automotive patch logic.** Each panel is a 4-sided grid whose lines run parallel to its edges. Lines continue across
  split lines. At a visible end the rows turn round it (a U-loop) instead of meeting at a pole. Poles only of 3 or 5, in
- **Slim proportion.** On our axles (WB 1450): fairing half width about 225 from the knee to the nose, nose 234 at its
  widest, coming to a point at about x = -900; tail 150-175 at the seat, 140 to 86 over the tail, 43 at the tip; front
  fender 2 x 131. Build 3a was wrong because its width tables were never applied (interp wants x ascending), so the
  tank, seat and tail came out as tubes of one end width.

How build 3c uses it:

- `data/ldn_hwmap.json`: the gold sample's half width at every (x, z) on a 10 mm grid. It is derived numbers, not the
  model: max |y| of the exterior, nearest-filled, smoothed (sigma 30 mm).
- `form3.shell`: a coarse 4-sided grid (4-6 arcs, 2-3 spans per side), plus a support loop next to every open edge, each
  arc leaning with the design, each point taking its width from the map at its own (x, z). No caps and no poles,
  converted, then thickened 2.5 mm inward.
- `form3.fairing2`: the fairing in one piece (nose, screen band, both side panels, the cockpit opening left out), 12 mm
  narrow rectangles along every edge, the outline from the gold sample's side silhouette.
- `form3.fit_cage`: moves the cage so the Catmull-Clark limit surface passes through the target points (a coarse cage
  otherwise shrinks: the fairing came out 204 mm half width instead of 230; fitted, 230).
- Check: `tools/claude_drive/gold_compare.py cmp` draws the gold exterior (grey) and ours (orange) in side, top and front views from an OBJ
  export, and lists the half width per 25 mm of x.

## Fitting low-poly cages to a reference (subd_fit, 2026-11-25)

`tools/claude_drive/subd_fit.py`: the cage keeps the generator's topology; only the points move. It is a sparse
least-squares fit of the Catmull-Clark surface (P = S C) to the reference, iterated like ICP:

- **Point-to-plane terms.** The surface can slide along the reference.
- **Narrow bands follow their edges.** Band points are tied to the edge and the next row (`band_basis`).
- **Fairness.** A Laplacian term keeps the cage clean.
- **Inline term** ( "always align vertices inline"). Every vertex is kept on the line between its two opposite
  neighbours, the open edges straightest, designed corners exempt (`line_operator`).
- **Mirror symmetry.** The cage is held symmetric.

Share of our surface within 5 mm of le-diamant-noir:

| part | before | after |
|---|---|---|
| tank | 26 % | 97 % |
| tail | 45 % | 97 % |
| fairing | 30 % | 88 % |

Fairness traded for accuracy: a stronger fairness term made the fairing both cleaner and *more* accurate (less
over-fitting).

The designer's CPRG model (`ref_3d/CPRG_25NOV26.obj`, their low-poly build of the GP factory drawing, with a rider) shows how few
pieces he uses:

- One cage for nose + side panel + belly.
- One cage for tank cover + seat + tail.
- FORM boxes for the swingarm and the front fender.
- About 120-240 vertices per big piece; three vertices along the whole bottom edge.

Build 4 fitted to their smoothed cages: 93-94 % of tank and tail within 5 mm, 74 % of the fairing (ours keeps the belly
separate).

Next: follow their split (fairing with the belly; tank, seat and tail in one cage) and fewer stations along the edges.

## Building on the designer's theory (Claude, 2026-11-25)

The designer's rules (coarse cages, one piece, continuous strips, narrow bands on the lines) are the base. What the tools add:

1. **Measure, then fit.** The reference's surface is sampled (width map, outlines from its silhouette), the cage is laid
   out by the designer's rules, then `fit_cage` solves for the cage points whose *limit* surface passes through the samples. Every
   cage stays coarse and every surface still lands on the reference: an inverse subdivision fit.
2. **Bands by data (next).** A character line is where the reference's curvature jumps. The width map's second
   derivative across a section can place the narrow bands automatically, instead of a fraction picked by eye.
3. **Check by numbers.** `gold_compare.py` and `step_stats.py` turn "looks right" into half widths per 25 mm and face
   statistics, so a build can be scored against the gold sample after every change.

## Rules for 4D CASE builds

- **Exterior = FORM.** A coarse cage whose edges follow the silhouette and the feature lines, converted. Never
  extrude-and-fillet bodywork.
- **Panels, not tubes.** Every exterior part is an open 4-sided quad grid. Never cap with an n-gon. Ends wrap (U-loop)
  or stay open where parts meet.
- **Proportion from the gold sample.** Widths come from le-diamant-noir (`data/ldn_hwmap.json`), not from guessed
  tables. Check every build against it in side, top and front views.
- **Big cells, narrow bands.** Cells as large as the shape allows; narrow rectangles (10-15 mm) only on character lines
  and edges (`shell(lines=[...], xlines=[...])`, `fairing2(band=12)`). Evenly spaced cells look soft, not aggressive
  .
- **Creases and Thicken.** A C0 crease row makes Thicken fail (BRepAlgo_Image). Thicken panels without creases; put a
  character line in with support rows instead.
- **Mechanical = CAD.** Sketch, extrude / revolve / sweep, then fillet (tori) and chamfer. Patterns for spokes, holes
  and teeth. Tubes are swept along a path: cylinders plus torus bends.
- **Frames = tubes + nodes.** Centreline sketch, swept tubes, then node plates and lugs, then fillets.
- **Engines = core + skin.** Prismatic blocks and cylinders first, then drafts, fillets and patterned fins.
- **Faces follow lines.** Place cage edges (and so B-rep face edges) on feature lines; keep smooth areas free of extra
  seams.
- **Panels separate.** Tank, side covers, seat, tail, fenders: one body each, with gaps.
- **Detail by features.** Tread, vents, perforations and bolts are patterned features, added last.
- **Check like a pro.** Use step_stats on a finished build. Bodywork should be over 70% B-spline with seams on lines;
  mechanical parts should be mostly analytic with tori from fillets.

## In 4D CASE

- FORM convert makes one B-spline face per cage face ("unpacked"). Fusion converts a smooth region into one
  multi-span face ("packed"). A packed convert would give cleaner faces (backlog #12). Until then, the cage edges *are*
  the visible face layout, so they must follow the design lines.
- step_stats.py can audit our own exports (doc export STEP, then step_stats).
