# Vehicle modelling workflow, compared across tools

The same vehicle job done in different tools. The steps line up even though the tools differ; 4D CASE should support
each step.

| step | Blender / 3ds Max / Maya (polygon) | Alias / ICEM / Rhino (NURBS) | Fusion (Form + Solid) | 4D CASE |
|---|---|---|---|---|
| 1. References | blueprints as background images in each view, lined up | sketches / scans on planes | Canvas per plane, calibrated | Canvas + CALIBRATE by the wheelbase (0.0.11) |
| 2. Key layout | rough proportions, wheel positions | layout curves: silhouettes, sections, feature lines | sketches on planes | trace (`trace.py`), stations from the outlines |
| 3. Blockout / master | low-poly guide mesh of the whole body | primary surfaces on the main sections | one T-spline body | FORM cage from stations (`surfaces.form_body`) |
| 4. Feature lines | support loops / creases | patch boundaries on feature lines | Crease, Insert Edge | crease rows, weighted creases |
| 5. Panels | each panel a mesh shrinkwrapped to the guide mesh | panels split from the primary surfaces, flanges | convert, split body / surface | sheets + thicken + trim; master cut: backlog #1 |
| 6. Thickness, gaps | Solidify, gap loops, bevels | offset, flanges, gap curves | thicken, shell | thicken, shell |
| 7. Openings, details | knife / boolean then retopology; lights, vents | trims, blends, NACA ducts in NURBS | Solid features | extrude cut with targets |
| 8. Mechanical parts | modelled or kitbashed | parametric CAD | Solid | `detail.py` |
| 9. Check | reflection / matcap flow check | zebra, isophotes, curvature combs | zebra, curvature map | backlog #2 |
| 10. Present | materials, render | visualisation | render | colours by group, views, turntable, chaptered video |

## Rules

- **The guide (master) surface carries the shape; panels borrow it.** Each panel is projected onto it, or cut from it,
  so panels line up and highlights run across panel gaps.
- **Separate parts like the real vehicle.** Body panels, trims, lights, wheels and the chassis are separate bodies. This
  makes each simpler and allows layered panels with real gaps.
- **Work in halves.** Model one side and mirror it; the centre line stays on the plane.
- **Openings through shrinkwrap / cut on the master, not by pushing points**, to avoid pinching.

## Sources

- Blender: blueprints, guide mesh, shrinkwrap, solidify (course outlines): https://www.udemy.com/course/3d-cars-inside-and-out-in-blender/ ;
  Corvette course chapters (guide mesh first, then panels): https://store.steampowered.com/app/953676/
- BlenderNation, separate parts and shrinkwrap for holes: https://www.blendernation.com/2020/06/15/daily-blender-tip-car-modeling-basics-part-3/
- Polycount, panel lines as natural breaks: https://polycount.com/bestof/src?Page=p406
- Alias, surface construction and layout: https://help.autodesk.com/cloudhelp/2014/ENU/Alias/files/GUID-FDDA71B2-ABC0-4906-8832-A40FB9751E94.htm
- Rhino SubD -> NURBS for car panels: https://discourse.mcneel.com/t/can-this-functionality-be-replicated-in-rhino/153994/52
