# Surfacing: NURBS, continuity, Class-A

Surfaces built from curves: loft through sections, sweep a section along rails, boundary / network surfaces from a grid
of curves, patches filling a closed boundary. This is how production car and bike bodywork is made: Alias, ICEM Surf,
CATIA / NX, Rhino, Creo Style.

## Continuity

| level | means | what you see |
|---|---|---|
| G0 | position: the surfaces touch, no gap | a visible edge / kink |
| G1 | tangent: same direction at the boundary | the highlight is continuous but bends sharply |
| G2 | curvature: same curvature at the boundary | the highlight flows; the standard for visible surfaces |
| G3 | rate of curvature change matches | "perfect" highlights; Class-A for premium exteriors |

- Production surfacing asks for G0, G1 and G2 to tight tolerances. Class-A ("Strak") is the final production surface
  data of a car's visible parts, often G3 between patches.
- Car bodies are curvature continuous except at deliberate creases and styling lines.

## Rules

- **Layout before surfaces.** Decide where patches start, flow and end before building any. The patch boundaries follow
  the feature lines: character lines, panel splits, the main highlight. Fewer, larger patches are easier to keep fair. Many
  small patches mean many boundaries to control.
- **Fair curves make fair surfaces.** Use the fewest control points and the fewest curves that give the shape; rebuild
  curves to degree 3 with few points; check the curvature comb before making a surface from them.
- **Sections and rails.** A fairing or tank is defined by its silhouettes (side, top) and a few cross-sections. A loft
  through sections, guided by the silhouettes as rails, gives the body (the same idea as `surfaces.stations_for`).
- **Details later.** Get the main sections right first; local features (a light bulge, an intake) come after.
- **Boundary conditions.** At a shared edge choose position, tangent or curvature on purpose. A G1 blend between two
  G2 surfaces is the usual source of a "kink" in the highlight.

## In 4D CASE

- Loft (`loft`, sections on offset planes), sweep, patch (closed boundary), ruled, stitch, thicken, offset surface: present.
- No rails / guide curves for loft yet, no continuity options at loft ends, no network (curve grid) surface, no G2 blend
  between surfaces (backlog.md #3, #4).
- FORM (subdivision) converted to B-rep gives G2 inside the converted body (each cage quad becomes a B-spline face).
  It is the fastest route to a fair doubly curved body today.

## Sources

- Autodesk Alias, *Understanding Class A modeling*: https://help.autodesk.com/cloudhelp/2024/ENU/Alias-Getting-Started/files/theory-builders/GUID-64611955-D2CC-44F2-98F0-D4F1FE931D8B.html
- Autodesk Alias, *Curvature continuity in surface modeling*: https://help.autodesk.com/cloudhelp/2014/ENU/Alias/files/GUID-9DD73E22-A5EF-4952-BB84-2CEE2109993C.htm
- Autodesk Alias, *Surface construction* (layout: where features begin, flow, end): https://help.autodesk.com/cloudhelp/2014/ENU/Alias/files/GUID-FDDA71B2-ABC0-4906-8832-A40FB9751E94.htm
- Wikipedia, *Class A surface*: https://en.wikipedia.org/wiki/Class_A_surface
- SOLIDWORKS blog, Power Surfacing for automotive (C2 except deliberate creases): https://blogs.solidworks.com/tech/
- Rhino user's guide, boat hull loft (fewest control points, fewest curves): https://docs.mcneel.com/rhino/5/usersguide/en-us/html/ch-16_boathull.htm
- ASEE, *Surface modeling techniques for automotive and product design*: https://strategy.asee.org/surface-modeling-techniques-for-automotive-and-product-design.pdf
- Onshape, surface modelling and continuity: https://cad.onshape.com/help/Content/surfacing.htm
