# Edge flow: the direction and angle of cage edges

The designer's comparison (2026-11-24, MotoGP reference against build 2) found two problems. In the reference, the edges on the
tank fan up and forward, and on the lower fairing they run diagonally down toward the front wheel. Build 2 had a coarse
grid of vertical and horizontal lines. The edge direction is part of the design, not a by-product.

## Rules

- **Edges follow the form.** On hard-surface objects, loops run along the silhouette and along the bevel and
  feature lines. They go around the form, not across it at random.
- **Patches define flow.** Draw the patch boundaries (the panel outline, the feature lines). Each patch's quad grid
  then runs parallel to its own edges, and the number of edges on each boundary sets the density. This is how
  sketch-based quad meshing works, and it is what the references show: lines parallel to every panel edge.
- **Coons / transfinite grids.** A four-sided region is filled from its four boundary curves (a Coons patch). With
  evenly sampled boundaries the grid is regular, and it keeps the spacing ratios along each direction. This is the
  algebraic way to get a structured, body-conforming grid. In 4D CASE: `form3.coons_sheet`.
- **Fanned sections for volumes.** A tank, tail or nose is built from section rings. The rings do not have to be
  vertical. They lean with the design, and their angle changes along the part: the tank sections fan from about 20°
  at the front to 45° at the rear ('s arrows). In 4D CASE: `form3.fan_body`.
- **Poles redirect flow.** 3- and 5-edge vertices turn loops and are fine where the surface is flat or hidden. 6+
  makes visible artefacts. Place poles off highlights.
- **Density where the form changes.** Even quads in smooth areas; tighter spacing next to creases and openings.
  Uneven spacing shows as wobbles.
- **Few, large faces after conversion** ([surface_logic.md](surface_logic.md)). 4D CASE's convert makes one face
  per cage face, so cage edges become the visible face lines. They must sit on the design's lines.

## Recipes (from the designer's reference)

| region | flow A (long lines) | flow B (cross lines) |
|---|---|---|
| tank | along the tank's top and shoulder lines, front to rear | fanned sections, leaning forward: 20° (front) to 45° (rear) |
| lower fairing | from the panel's upper-rear edge down toward the front wheel | parallel to the panel's front edge (the wheel arc) |
| upper side panel | parallel to its top and bottom edges (rising toward the rear) | parallel to its front edge |
| nose / upper fairing | from the nose tip back along the top contour | rings round the nose, leaning back |
| tail | along the tail's top edges toward the tip | sections across, leaning with the tail's rake |
| fender | along the wheel arc | across the fender, with a creased centre ridge |

## Build 2 vs the reference (overlay, 2026-11-24)

the axles land on the reference axles (`/tmp/overlay.py`).

| area | reference | build 2 | fix in build 3 |
|---|---|---|---|
| wheels | - | match | keep (parametric) |
| fairing | upper + lower panel down to the belly line | upper only, ends at the engine top | Coons sheets for upper side, lower side, belly |
| nose | big volume over the front wheel, screen on top | small, high | fan body nose + screen sheet |
| tank | rings leaning 20 deg front to 45 deg rear | axis-aligned slices | `fan_body` with lean |
| seat / tail | one long rising line, high pointed tail | short, flat | fan body tail, seat pad on top |
| flow | dense diagonal rings, 16 per ring | coarse grid | 12+ stations, 16 points per ring |
| mechanical | full detail | blocky | parametric CAD parts |

## Sources

- Novedge, *Building clean quad topology in Cinema 4D* (edge flow follows the shape): https://novedge.com/blogs/design-news/cinema-4d-tip-building-clean-quad-topology-in-cinema-4d
- Blender topology notes (hard surface: along the silhouette and bevel lines; 3- / 5-poles redirect; avoid 6+): https://michael-vl.github.io/learning-wiki/blender/topology/
- Disney Research, *Sketch-based generation and editing of quad meshes* (flow from sketched patch boundaries): https://la.disneyresearch.com/wp-content/uploads/Sketch-Based-Generation-and-Editing-of-Quad-Meshes-Paper.pdf
- Coons interpolation keeps regular spacing (patent text): https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/5844564
- Transfinite interpolation / Coons patch: https://Www.Wikipedia.org/wiki/Transfinite_interpolation ; https://arxiv.org/pdf/math/0607382
- SolidSmack, *Concept modeling in Fusion 360* (tank and seat as four edge loops with the middle filled; patch division needs star points): https://www.solidsmack.com/cad/concept-modeling-fusion-360
