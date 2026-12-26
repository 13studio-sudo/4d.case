# Glossary

- **Cage (control cage)**: the low-poly mesh whose subdivision gives a smooth surface (FORM, T-splines, SubD).
- **Catmull-Clark**: the subdivision scheme for quad meshes used by most SubD tools.
- **Class-A (Strak)**: the final, highest-quality production surfaces of visible parts; G2 or G3 between patches.
- **Crease**: an edge kept sharp through subdivision. **Semi-sharp / weighted**: sharp for a number of levels, then
  smooth (a tight radius). **Variable**: the weight changes along a chain of edges.
- **Design intent**: how a model should react to change, built into its references and dimensions.
- **Edge loop / ring**: a chain of edges through quads end to end / the parallel edges across a strip of quads.
- **Extraordinary vertex (pole, star point)**: a vertex with other than 4 edges in a quad mesh.
- **Fair**: free of unintended wiggles; curvature changes smoothly.
- **Feature / character line**: a designed line on a surface: a crease, a highlight break, a panel edge.
- **G0 / G1 / G2 / G3**: position / tangent / curvature / curvature-rate continuity between curves or surfaces.
- **Guide mesh / master surface**: one smooth overall shape that panels are projected onto or cut from.
- **Isophote**: a line of equal brightness on a surface under a light, used to judge fairness.
- **Loft**: a surface through a series of sections. **Rail**: a curve that guides it.
- **NURBS**: rational B-spline curves and surfaces; the exact geometry of CAD.
- **Panel gap**: the designed space between two body panels.
- **Shrinkwrap**: projecting a mesh onto another surface (Blender modifier).
- **Skeleton / layout sketch**: the master geometry a parametric product is driven from.
- **Station**: a cross-section position along a body (x for a vehicle).
- **Support (holding) loop**: an edge loop placed close to an edge to tighten it after subdivision.
- **Zebra**: a striped reflection shader for checking continuity.
