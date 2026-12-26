# Industry tool -> 4D CASE

Where each common tool lives in 4D CASE (UI, API, generator), and what is missing.

| industry tool | 4D CASE UI | API / generator | status |
|---|---|---|---|
| Canvas / blueprint, calibrate | INSERT > Canvas, CALIBRATE | `canvas`, `recipes.canvas_cal` | yes |
| Sketch line / spline / circle / slot / polygon | SKETCH > CREATE | `sketch.line/spline/poly/circle/slot/polygon` | yes |
| Trace an outline from an image | - | `trace.py` (seeds -> outline mm) | tool, not in the UI |
| Extrude / revolve (new, join, cut, intersect) | SOLID | `extrude`, `revolve` with `targets` | yes |
| Loft (sections) | SOLID > Loft | `loft {last: n}` | yes; no rails, no end conditions |
| Sweep / pipe | SOLID | feature `sweep`; `pipe {pts, bend, spline, dia, hollow, thickness}` (3D bent tube: frames, headers, cables) | yes |
| Fillet / chamfer | MODIFY | `fillet {r: [list]}` keeps the first radius that works | yes; no G2 (curvature) fillet |
| Shell / thicken / offset surface | MODIFY / SURFACE | `shell`, `thicken`, feature `soffset` | yes |
| Patch / ruled / stitch / trim / extend | SURFACE | features; `surface.bspline {poles, knots, mults}` (exact patch), `surface.trim {body, tools, keep\|drop, keepTools}`, `stitch`, `body.delete` | yes |
| Class-A conversion (quintic, knots from G marks) | FORM > Convert Class-A | `form.convert {classa}` -> deviation report | yes |
| Mark G0/G1/G2/G3 (edges or area) | FORM > Edit > Continuity | `form.continuity {g, edges\|faces}`; G3 fairs the area | yes |
| Tangency handles on border vertices | FORM > Edit (TanH) | `form.tangent {vertex, dir, length}` | yes |
| Continuity check between faces | - | `analyze.continuity` (gap, angle, curvature per edge) | API |
| Mirror / pattern / move-copy | MODIFY | `mirror`, `move {copy}`, feature `pattern` | yes |
| T-spline / SubD body | FORM | `form`, `form.convert`; `surfaces.form_body`, `sheet` | yes |
| Crease / uncrease | FORM > Crease | cage `crease [[a, b]]` | yes |
| Semi-sharp / variable crease | - | cage `crease [[a, b, w]]` | kernel + API (0.0.11); no UI weight yet |
| Insert edge, edge loop / ring, split face, extrude faces, bevel edge | FORM | cage edits | UI yes; API partly |
| Edit by curve, slide edge, bridge, shrinkwrap / project | - | - | missing (backlog) |
| Zebra / curvature analysis | VIEW | `view.analysis {mode: none\|zebra\|curvature\|draft\|iso}` | yes |
| Performance probe | - | `app.perf` (bodies, faces, triangles, spin fps, memory), `view.spin {seconds}` | API |
| Part from one description | - | `part {name, do:[..]}` (docs/PART.md): boxes, turned parts, gears, pulleys, belts, springs, pipes, lofts | API |
| Assembly, joints, motion study | SOLID > ASSEMBLE > Motion | `asm.set`, `asm.pose`, `asm.play`, `asm.sweep` (docs/ASSEMBLY.md) | yes |
| Interference, also in motion | INSPECT > Production Check | `asm.check {study, steps}` | yes |
| Wall thickness, screw check | INSPECT > Production Check | `part.walls`, `asm.screws` | yes |
| Section view with closed cut faces | INSPECT > Section | `view.render {clip, cut}` | yes |
| Component tree, material per part | BROWSER | `group.tree`, `group.into`, `group.material` | yes |
| One file per part | - | `export.parts` | API |
| Film without the window | - | `view.film {frames}` | API |
| Construction planes (offset, angle, 3 points) | CONSTRUCT | `plane.offset {visible}`, "last-plane" ref | yes |
| Parameters / equations | - | feature params accept expressions | partial (no user parameter table in builds) |
| Named bodies, groups, colours | BROWSER | `body.rename`, `body.group`, `body.props` | yes |

Drive references (Claude sessions): `last-sketch`, `last-body`, `body-N`, `name:<body>`, `last-plane`; profile `largest`
/ `smallest`.
