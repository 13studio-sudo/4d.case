# Surface quality: how it is checked

A surface can look smooth in shaded mode and still be wrong. Reflections show the truth, which is why the industry
inspects surfaces with simulated light.

| check | shows | catches |
|---|---|---|
| Zebra stripes | parallel light bands reflected on the surface | broken stripes = G0 / G1 problems; kinked stripes = G1 only; smooth flow = G2 |
| Isophotes / highlight lines | lines of equal illumination | uneven highlight flow, bumps |
| Curvature comb (curves) | curvature plotted along a curve | wobbles, flat spots, peaks at joins (G2 vs G3) |
| Curvature map (surfaces) | Gaussian / mean curvature in colour | dents, unintended flat or saddle areas |
| Reflection / matcap flow check | a shiny material or environment map | polygon modelling artefacts, pinches, uneven quads |
| Continuity at boundaries | the measured G0 / G1 / G2 deviation along a shared edge | gaps and kinks between patches |
| Model check | the whole model: gaps, small edges, duplicates | export problems |

## Rules

- Check **before** converting SubD to NURBS; fix the cage, not the result.
- Inspect from several directions; a highlight problem may only show at one angle.
- Character lines should look intended: crisp and continuous across panels, not wavy.
- For each build: front, top and side views against the drawing (proportions), then a reflection check of the
  bodywork.

## In 4D CASE

- Views, turntable, screenshots per chapter: present.
- Missing: zebra / isophote shader, curvature map, curvature comb on sketch curves, boundary continuity report
  (backlog.md #2).

## Sources

- Novedge, *Surface interrogation in CAD: history and techniques* (zebra, isophotes, curvature combs):
  https://novedge.com/blogs/design-news/design-software-history-surface-interrogation-in-cad-history-techniques-and-industrialized-fairness-analysis
- Alias, *Understanding Class A modeling* (Surface Continuity, Model Check): https://help.autodesk.com/cloudhelp/2022/ENU/Alias-Tutorials/files/GUID-64611955-D2CC-44F2-98F0-D4F1FE931D8B.htm
- Polycount / EbalStudios flow check with a reflection map: https://polycount.com/bestof/src?Page=p406
