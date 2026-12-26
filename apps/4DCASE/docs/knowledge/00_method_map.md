# Method map: which method for which shape

The first question for any part is what kind of shape it is. The kind decides the method; the tool comes after.

| shape kind | examples | method | 4D CASE now |
|---|---|---|---|
| Prismatic, machined, dimension-driven | brackets, clamps, calipers, rear sets, triple clamps, engine covers | **parametric CAD**: sketch + extrude / revolve + fillet / chamfer, driven by a few parameters | sketch, extrude, revolve, fillet (radius list), `detail.py` |
| Rotational | tyres, rims, discs, axles, exhaust cans, fork tubes | **revolve** a section; repeats by pattern or generated copies | revolve, cylinder, `detail.tyre/rim/brake_disc` |
| Tubular along a path | frames, exhaust headers, handlebars, cables | **sweep / pipe** along a 3D path | sweep, pipe (path from sketches) |
| Doubly curved, one smooth piece | fuel tank, nose cone, seat, helmet, espresso machine body | **subdivision (FORM)** cage fitted to the views, converted to B-rep; or **loft** through sections | `form` + `form.convert`, `loft`, `surfaces.form_body / loft_body` |
| Doubly curved with hard character lines | race fairings, tail units, car body sides | **SubD with creases**: sharp, semi-sharp and variable-weight creases on the feature lines. Or **NURBS patches** split on the feature lines (Class-A route) | creases + weighted creases (0.0.11), `crease_rows` |
| Thin panels and covers | fairing panels, fenders, side covers, belly pan, screens | **surface + thicken**: a sheet, or a cut from a master surface, then shelled 2-3 mm, trimmed to the outline, with gaps | sheet + `thicken`, outline extrude + intersect, `surfaces.side_panel` |
| A body of many panels | sport bike fairing, car body | **master surface + panel cuts**: one smooth master shape, cut along the panel lines into separate thin panels, some layered outward (motorcycle_bodywork.md) | planned for build 3 (`backlog.md` #1) |
| Openings in a curved panel | headlight, intakes, vents, number holder recess | cut on the master, then edge loops / a small return flange around the opening | extrude cut with targets; flange: backlog |
| Organic, sculpted | rider figure, seats with stitching folds | sculpt / dense SubD; not a CAD job | out of scope |

## Rules

- **Big forms first, details last.** Block out with few control points; add edges only where a feature needs them.
  Detail added early makes later changes expensive ([subdivision_polygon.md](subdivision_polygon.md),
  [surfacing_nurbs.md](surfacing_nurbs.md)).
- **One master shape, many panels.** Do not model each panel as its own blob. Panels taken from one master surface
  share its highlights; separate blobs never line up.
- **Use the drawing's lines.** Panel boundaries, feature lines and openings are drawn in the reference. Trace them
  (`trace.py`) rather than invent them.
- **Prismatic parts stay parametric.** A caliper or a clamp is faster and truer as sketch + extrude than as a sculpted
  shape.
- **Hard lines are deliberate.** Race machines have hard character lines and crisp panel edges; soft "bread" shapes come
  from too few creases and too large fillets (2026-11-24).
