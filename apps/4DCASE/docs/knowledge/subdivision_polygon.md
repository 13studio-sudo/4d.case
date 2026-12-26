# Subdivision and polygon modelling

A low-polygon control cage; Catmull-Clark subdivision makes it a smooth limit surface. This is used in 3ds Max
(TurboSmooth / OpenSubdiv), Maya (smooth mesh preview), Blender (Subdivision Surface modifier), Rhino SubD, and
Fusion Form (T-splines). 4D CASE's FORM workspace is the same kind of tool.

## Topology rules

- **All quads where it matters.** Catmull-Clark works best on quads; triangles and n-gons subdivide into pinches.
  Keep non-quads out of visible curved areas.
- **Poles (extraordinary vertices, valence not 4).** Use them on purpose: a 5-pole gathers diverging loops, for example
  where three surfaces meet. Place them in flat or hidden areas, never on a highlight.
- **Edge loops follow the design.** Loops run along the feature lines (arches, scoops, bezels, character lines), around
  every opening and along every panel edge. A loop never crosses a panel gap.
- **Even density.** Quads of similar size; density rises only where a feature needs it. Uneven spacing shows as wobbles
  in reflections.
- **Panels are separate meshes.** Car and bike bodies are modelled panel by panel (the real panel lines are natural
  breaks). This keeps each mesh simple and lets density rise locally for small details.
- **Mirror.** Model half and mirror it (symmetry), and keep the centre loop on the plane.

## Sharp edges: three ways

| way | how | effect |
|---|---|---|
| Support (holding) loops | an extra loop close to the edge | the closer the loop, the tighter the edge; costs geometry |
| Crease (sharp) | mark the edge as creased: sharp rules at every level | a knife edge; as a NURBS conversion it becomes a sharp edge (then a small fillet) |
| Semi-sharp / weighted crease | crease weight in levels: sharp for that many levels, then smooth | a tight radius that keeps the cage light |
| Variable crease | the weight changes along a chain of edges (0% -> 90% -> 50% -> 0%) | a character line that fades in, sharpens and fades out (refs: variable crease) |

- Sharpen by moving loops closer (slide edge, insert edge) as well as by creasing. Fusion: **Crease** for a sharp edge,
  **UnCrease** to restore, **Insert Edge** to add control, and edges closer together for sharper corners.
- A crease ending at a star point (pole) needs care; it can spread or end badly.

## From cage to CAD

- SubD to NURBS: each quad becomes a NURBS face ("unpacked"), or regular quad grids merge into larger surfaces ("packed").
  Creases become sharp edges. Extraordinary points convert only approximately.
- The usual pro route: **big forms in SubD, convert, then details in NURBS** (trims, booleans, fillets, ducts). Booleans
  belong after the conversion.
- Check smoothness (zebra, environment map) **before** converting; fix wobbles in the cage, not in the NURBS.
- Reverse engineering: scan / mesh, then quad remesh, then SubD, then NURBS.

## Car modelling workflow (Blender / Max / Maya)

1. Blueprints on planes (front, side, top, rear), lined up.
2. Blockout / guide mesh: a low-poly overall shape following the blueprints.
3. Panels: each panel modelled separately and **shrinkwrapped** (projected) onto the guide mesh, so all panels share one
   smooth surface. Openings are cut with shrinkwrap to avoid pinching.
4. Thickness (Solidify), panel gaps, bevels; then details (lights, vents, grille, trim).
5. Flow check with a reflective material / reflection map to find wobbles.

## In 4D CASE

- FORM: cage, Catmull-Clark, creases (sharp), and **weighted (semi-sharp, variable) creases** since 0.0.11
  (`crease: [[a, b], [a, b, w]]`), symmetry, edge loop / ring, insert edge loop, split face, extrude faces, convert to
  B-rep: present.
- Generators: `surfaces.form_body` (stations -> rings of 8 -> quads, crease rows), `sheet` (open grid), `side_panel`.
- Missing: shrinkwrap / project a sheet onto a master, slide edge, edit-by-curve, crease weight in the UI, a reflection
  flow check (backlog.md).

## Sources

- Pixar OpenSubdiv, *Modeling tips* (topology, extraordinary vertices, semi-sharp creases): https://graphics.pixar.com/opensubdiv/docs/mod_notes.html
- Polycount, automotive panels and blockout: https://polycount.com/bestof/src?Page=p406
- Pluralsight, *10 tips for automotive modeling* (move loops to tighten a crease): https://www.pluralsight.com/resources/blog/software-development/0-stunning-10-tips-automotive-modeling
- Tripo, *Mesh topology for vehicles* (flow follows design lines, never across panel gaps): https://www.tripo3d.ai/blog/explore/smart-mesh-topology-for-vehicles-and-mechanical-parts
- Fusion, *Crease edges of T-Spline body*: https://help.autodesk.com/cloudhelp/ENU/Fusion-Sculpt/files/GUID-B9D4880F-C1B5-4C20-AD18-6628D8C834A3.htm
- Fusion, *Sharpen edges on a T-Spline body*: https://help.autodesk.com/cloudhelp/ENU/Fusion-Sculpt/files/GUID-7B0C153F-83FF-4A12-B600-50A6AF1BE5AB.htm
- Fusion, *Form modify tools* (Edit Form, Edit By Curve, Insert Edge): https://help.autodesk.com/cloudhelp/ENU/Fusion-Sculpt/files/FRM-MODIFY-TOOLS.htm
- Fusion blog, *Adding creases to your forms - deep dive*: https://www.autodesk.com/products/fusion-360/blog/adding-creases-to-your-forms-deep-dive/
- Rhino, *SubD objects* (crease / corner / dart vertices; ToNURBS, QuadRemesh): https://docs.mcneel.com/rhino/8/help/en-us/seealso/sak_subd.htm
- Rhino, *ToNURBS* (packed / unpacked, extraordinary vertices approximated): https://docs.mcneel.com/rhino/9/help/en-us/commands/tonurbs.htm
- Novedge, *Rhino SubD to NURBS best practices*: https://novedge.com/blogs/design-news/rhino-3d-tip-subd-to-nurbs-best-practices-for-cad-cam-bim-handoffs
- McNeel forum, SubD big forms then NURBS details: https://discourse.mcneel.com/t/refusing-to-accept-these-subd-corners-cannot-be-better-eeep/167841
- Blender courses / tips on blueprints, guide mesh, shrinkwrap: https://www.udemy.com/course/blender-create-realistic-bmw-507-from-start-to-finish/ , https://www.blendernation.com/2020/06/15/daily-blender-tip-car-modeling-basics-part-3/
