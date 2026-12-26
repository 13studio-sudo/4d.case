# Vehicle surfacing: what the research says, and how 4D CASE builds it (2026-11-25)

The designer's verdict on the fleet test: the bottleneck is surfacing. One big soft object with its vertices pushed around
can never carry a complicated vehicle surface (the GT car came out wavy, skirts drooping between sections). Build the
surface piece by piece: each piece simple and smooth, trimmed, stitched.

## What the sources agree on

1. **Curves first, fair and light.** Class-A work starts from a few feature curves (silhouettes, sections, character
   lines). Each curve uses the fewest CVs that hold its shape, single span where possible, degree 5 for products and
   7-9 for cars; every CV has a job, and the CV spacing flows evenly (Alias Golden Rules 1-3; ASEE paper).
   Fairness is measured by curvature variation: a fair curve has a continuous curvature plot made of a few monotone
   pieces (Moreton & Sequin, minimum variation curves; Farin's Class A Bezier curves).
2. **Patch layout follows the features.** Each area of one curvature character gets its own surface; define where each
   feature starts, ends and merges; don't make one surface do too much (Kimball, GM/Cadillac surfacing).
   NURBS patches are four-sided; aim for four-sided patches (Golden Rule 5).
3. **Overbuild, intersect, trim.** Build simple primary surfaces past their final edges (to the theoretical, unfilleted
   edge), intersect them and trim; n-sided regions and holes come from trimming a four-sided surface, not from an
   n-sided patch (Golden Rules 6, 7, 9). Don't build new surfaces from trimmed edges.
4. **Secondary surfaces join the primaries:** fillets / blends / transition (railed) surfaces with tangency or
   curvature to the primary panels. Shut lines can hide a tangency break (Alias wheel-arch tutorial).
5. **Wheel arch recipe:** circle at the arch centre in side view; inner arch as a railed surface; project the arch curve
   onto the body side and trim; few transition sections pivoting about the arch centre (one at 12 o'clock); curvature
   only at the body-panel end; a fillet finishes the lip.
6. **Continuity:** G0 position, G1 tangent, G2 curvature, G3 curvature rate (Class-A highlights). Industry accepts a
   normal mismatch below about 0.1 deg on seams (Karciauskas & Peters). Tensor B-splines are curvature-continuous only
   on regular layouts; Catmull-Clark near extraordinary points bunches highlights - one reason a single subdivision
   "soft body" never reaches Class A.
7. **Curve networks to surfaces:** Coons (four boundaries), Gordon (a grid of profiles and guides: skinned-u +
   skinned-v - tensor, after making the network compatible: common intersection parameters, same degree and knots;
   TiGL on OpenCASCADE does exactly this), transfinite n-sided patches (Varady & Salvi) where a corner is not
   four-sided.
8. **Check with highlights:** zebra stripes that break or bend sharply at an edge show G0/G1; stripes flowing across
   show G2; iterate build -> analyse -> rebuild.

## 4D CASE method (from today)

- `nurbs.py` (Python, exact math): fair curve fitting (least squares + third-derivative fairness, ends fixed, end
  tangents optional), skinning through sections, Coons from four boundaries, splitting a B-spline at a parameter
  (exact trim on an isoparm), G1/G2 alignment of the first rows across a shared edge.
- `surface.bspline` (C++): a face from exact poles and knots, so what Python designed is what OpenCASCADE holds.
- Trim with OpenCASCADE where the cut is not an isoparm: projected curves (arches, openings) cut as prisms through the
  surface bodies - before any thickening (a boolean on a thick quintic panel crawls; on the surface it is instant).
- Stitch the pieces (`stitch`), mirror the half, thicken last.
- Evaluate: `view.analysis zebra`, `analyze.continuity` (gaps, angles, curvature jumps on every shared edge).

## Sources

- Alias Golden Rules: https://help.autodesk.com/cloudhelp/2019/ENU/Alias-Tutorials/files/GUID-21501AEB-9E7A-4F9F-A0B3-0A4B3431B9BD.htm
- Alias, Understanding Class A: https://help.autodesk.com/cloudhelp/2019/ENU/Alias-Tutorials/files/GUID-64611955-D2CC-44F2-98F0-D4F1FE931D8B.htm
- Alias, wheel arch tutorial: https://help.autodesk.com/cloudhelp/2014/ENU/Alias/files/GUID-545A5B42-8EC5-479D-9739-6C4ACE21DE2B.htm
- Kimball, surface construction: https://help.autodesk.com/cloudhelp/2014/ENU/Alias/files/GUID-FDDA71B2-ABC0-4906-8832-A40FB9751E94.htm
- ASEE, surface modeling techniques for automotive and product design: https://strategy.asee.org/surface-modeling-techniques-for-automotive-and-product-design.pdf
- Karciauskas & Peters, can bi-cubic surfaces be class A: https://www.cise.ufl.edu/research/SurfLab/papers/15bi3C0.pdf
- TiGL, Gordon surfaces on B-splines (OpenCASCADE): https://www.arxiv.org/pdf/1810.10795
- Salvi & Varady, G2 surface interpolation over general topology curve networks: https://diglib.eg.org/handle/10.1111/v33i7pp151-160
- Moreton, minimum curvature variation curves, networks and surfaces (thesis): https://digicoll.lib.berkeley.edu/record/134037/files/CSD-93-732.pdf
- Aesthetic curves survey: https://arxiv.org/pdf/1304.7881
- OpenSubdiv modeling notes (edge-loop transitions): https://graphics.pixar.com/opensubdiv/docs/mod_notes.html
- Polycount, loops around wheel arches: https://polycount.com/discussion/comment/2709262
