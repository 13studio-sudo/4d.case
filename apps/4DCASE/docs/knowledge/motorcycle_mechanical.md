# Motorcycle mechanical parts: parametric CAD recipes

Mechanical parts are built with CAD features, never FORM ([surface_logic.md](surface_logic.md): the reference
models' mechanical parts are planes, cylinders, cones and tori). Each recipe lists the user parameters that drive it
(MODIFY > Change Parameters, API `param.set`). Feature values reference these parameters as expressions, for example
`"rim_d/2 + tf_h"`.

## Master parameters (sport bike)

| name | meaning | typical |
|---|---|---|
| WB | wheelbase | 1,400-1,460 mm (S1000RR 1,411-1,432) |
| rake | steering axis from vertical | 23-24.5° |
| fork_off | fork offset: steering axis to fork tube centre, perpendicular | 25-32 mm on sport bikes (motocross 20-22) |
| tf_w, tf_ar | front tyre width / aspect | 120 / 70 (section height 84) |
| tr_w, tr_ar | rear tyre width / aspect | 180-200 / 55 |
| rim_d | rim bead seat diameter | 17 in = 431.8 mm |
| rimf_w, rimr_w | rim widths | MT3.50 (89 mm) / MT6.00 (152 mm) |
| fork_d, stan_d | fork outer tube / stanchion | 55 / 43 mm (USD) |
| bar_d, bar_incl | clip-on bar diameter / incline | 22 mm / 7° (Renthal clip-on: 7°, 20 mm forward offset) |
| shock_l, shock_stroke | rear shock eye to eye / stroke | 290-320 mm / 55-67 mm |
| sa_len | swingarm pivot to axle | 560-620 mm (HP4 Race swingarm 604 mm) |
| disc_f, disc_r | brake discs | 320 / 220 mm |

## Recipes

- **Tyre**: a revolve of the section about the axle. Width tf_w, height = tf_w x tf_ar / 100, crown arc,
  sidewalls into the bead. Tread: a sketched groove patterned around the tyre (circular pattern), cut. The references
  carry the tread as faceted solid blocks.
- **Rim**: revolve the rim profile (flanges, bead seats, well) of width rim_w; the hub is a cylinder with bearing
  bosses. One spoke is sketched on the wheel plane (a Y or tangential spoke), extruded, filleted, then circular-patterned
  (spokes = 5 to 10) and joined. Valve and bolt holes are patterned cuts.
- **Disc**: a ring (disc_f, inner about 0.62 x) with one drill hole patterned in rows; the carrier ring with windows
  patterned; floating buttons patterned.
- **Caliper**: a radial four-piston body. The side profile is sketched round the disc edge, extruded across the disc
  with a slot for it, then pistons are cylinder bosses, mount ears are extrusions, and everything is filleted.
- **Fork**: revolve stepped profiles. Outer tube (fork_d) with a top cap and adjusters; stanchion (stan_d); axle
  clamp foot (extruded profile, axle hole, pinch slot). Built upright, then rotated by rake and placed by fork_off.
- **Triple clamps**: sketched in the plane square to the steering axis. The outline wraps both fork holes
  (fork_d + wall) and the stem (offset fork_off behind the fork line). Extrude, cut the holes, add pinch slots,
  pockets and fillets. The top clamp is thinner, the bottom clamp deeper.
- **Clip-ons and controls**: a ring clamp round fork_d, then a bar (bar_d) inclined bar_incl down and swept back; grips
  are revolved profiles with a flange; levers are sketched profiles extruded; master cylinders are small bodies with
  reservoirs.
- **Dashboard**: a TFT housing (a drafted, filleted box) on a bracket off the top clamp, with an inset screen face.
- **Rear shock**: revolve the body, reservoir and eyes; the spring is a coil feature (dia, pitch, revs, section)
  between the collars; the length is shock_l.
- **Swingarm**: the side profile (deep at the pivot, slim at the axle) is extruded, then intersected with the top-view U
  shape. Add an underslung brace (sketch + extrude), pivot bosses, chain adjuster blocks and lightening slots
  (sketch + cut).
- **Frame (twin spar)**: two beams join the steering head and the swingarm pivot around the engine by the shortest path.
  Sketch the spar's side profile, extrude per side (wall about 40 mm), then the headstock tube on the steering axis,
  pivot plates, pockets and fillets.
- **Tubular frame / exhaust**: sweep a circle along a path of lines and arcs: straight runs are cylinders, bends are
  tori, as in the XS 650 frame and exhaust.

## Sources

- Bicycle and motorcycle geometry (fork offset = perpendicular distance from steering axis to wheel centre): https://www.wikipedia.org/wiki/Rake_and_trail
- Triple tree offset: https://motorcyclespecs.co.za/Techinicale/Triple_Tree.html ; https://motocrossactionmag.com/ten-things-about-triple-clamp-offset
- Tyre size code (width, aspect, rim): https://twotyres.co.uk/?p=16121 ; https://www.michelin.com.my/auto/advice-motorbike/tyre-basics/motorcycle-tyre-size
- Rim widths for 17 in tyres: https://www.scribd.com/document/528317460/Tire-to-Rim-Sizing-Chart ; Avon data (120/60ZR17 on MT3.50, 580 mm overall): https://www.gregmarsh.com/MC/ViewPDF.aspx?key=AVON24
- Öhlins shocks, eye-to-eye and stroke: https://www.teknikmotorsport.com/ohlins-du957-ttx-36-ec-supersport-shock-rear-for-ducati-streetfighter-v4-s-2020-2021 ; https://www.alpharacing.com/en/oehlins-rear-shock-ttx40-mkii/su-nh041
- Clip-ons (55 mm forks, 22 mm bars, 7° incline, 20 mm offset): https://motorworks.co.uk/clip-on-handlebars-haa11300-1.html ; https://www.wrs.it/en/half-handlebars/240044-ma050-universal-clip-on-handlebar-kit-for-o-55mm-forks-rizoma.html
- Swingarm and frame (underslung bracing, 604 mm swingarm, adjustable pivot): https://www.pressreader.com/uk/mcn-uk/20181114/281672550970592 ; https://roadracingworld.com/?p=11431
- Twin-spar frame: https://Www.Wikipedia.org/wiki/Trellis_frame ; https://www.motogp.com/pt/blog-articles/motogp-chassis-design-explained-why-the-frame-needs-to-flex/1184150
- Fusion parameters and sketch practice: https://www.autodesk.com/products/fusion-360/blog/sketching-basics-in-autodesk-fusion/ ; https://www.autodesk.com/products/fusion-360/blog/intent-driven-design-guide-autodesk-fusion/
