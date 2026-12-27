# `part`: one body from one description

`part {name, ops:[...], inst:[{at,ax,name}], place, group, color, material, opacity}`. The list `ops` runs from top to bottom and gives one timeline step.
The same name again replaces the part. All sizes in mm, angles in degrees, numbers may be expressions of user parameters.

Every operation has `k` (kind) and `op`: `add` (default), `cut` or `int`. Place: `at` [x,y,z], `ax` (direction of the local z: `"x"`, `"-y"`, [a,b,c]), `x` (direction of the local x), `rot`, `mirror:"xz"`.
Copies: `circ {n, ang, from, at, ax}`, `lin {n, d}`, `to [[x,y,z],...]`, `sym "xz"`.

| kind | fields |
|---|---|
| `box` | `s` [w,d,h], `r` corner radius; origin in the middle of the base |
| `cyl` | `d`, `h`, `d2` (cone), `di` (bore) |
| `sph`, `tor` | `d`; `D`, `d` |
| `ext` | profile (`pts` with optional corner radius [x,y,r], `spline`, `slot` [x1,y1,x2,y2,w], `rect` [w,d,r], `ell`, `d`), `holes`, `h` |
| `rev` | profile `pts` [radius, height], `ang` |
| `hex` | `af` across flats, `h`, `n` |
| `gear` | `edge` (radius on the edges of every tooth, made on one tooth and repeated), `m`, `z`, `h`, `pa`, `helix`, `shift`, `back` (backlash), `turn`, `ha`, `hf` (stub teeth), `scale2` (bevel) |
| `pulley`, `belt` | `p` pitch, `z`; `pul` [[x,y,teeth],...], `phase` |
| `pipe` | `pts`, `bend` radius, `d`, `di` |
| `coil` | `D`, `d`, `h`, `n`, `dead` (closed coils) |
| `loft` | `sec`: profiles with place |
| `nurbs` | `cv`: rows of control points along the body, each row a closed ring that starts and ends at the same point; optional `du`, `dv` (3), `ku`, `kv` (knots). One smooth surface with few control points, for bodywork. A row that is a single point closes the tip, else a flat end |
| `grid` | `pts`: rows of points, at least 4 x 4. One smooth surface through all points. Closed by flat ends (first and last row in planes, end points of the rows on two lines), or `down`: a block of that depth |
| `ref` | `body`: a copy of another body, `scale` |
| `group` | `ops`: a part inside a part |
| `fillet`, `chamfer` | `r` / `d`, `sel` (edges): `"all"`, `{near:[[x,y,z],..]}` or limits that all must fit: `x`, `y`, `z` (value or [from,to]), `dir`, `circ` (true or diameters), `corner` `"inner"` (as a cutter leaves it) or `"outer"`, `ang` [12,168] angle between the faces, `len` shortest edge. Edges that cannot take the radius are left out and reported |
| `soft` | `r` (0.1), `ang` [70,110], `limit` seconds, `inner` false leaves straight inner corners out (roots of gear teeth): a small radius on every edge where two faces meet at about a right angle, inside and outside. `corner` `"inner"` or `"outer"` takes only the corners a cutter leaves or only the outer edges, also with radii of 2 to 5 mm on a milled part (`ang` [25,150]). `skip` [{at,ax,d}] leaves everything inside a cylinder alone (bearing bores), `faults` is the number of kernel faults after which it stops. Order on milled parts: outer edges of each web first, then join the webs, then the inner corners, then the bores, a radius of 0.6 mm last. Edges that cannot take it stay sharp, each with its place in the log. Put it last |
| `shell`, `offset` | `t`, `open`; `d` |
| `mirror` | `p` |

## Hollow a free-form body
`shell` and `offset` do not work on large car surfaces (no answer in minutes). What works:
1. Sample the outer skin, move the points inwards by the wall, smooth them, give them to `grid` as inner body.
2. Cut section by section: `ref` skin, `box` int (section), `group [grid, box int 3 mm longer]` cut. One cut through the whole body fails without a message: compare the volumes.
3. Rings (hatch frames) in two halves.
4. Flat trims, meshes and grilles: take the outline from the skin points and draw them as `ext`.

## Speed
Finished parts and meshes are kept: changing one part does not rebuild the others. Cutters outside the body are left out at once.

## Faults that were met, and the way round
- A sphere joined with a rod (`sph` + `cyl`): give the sphere the direction of the rod as `ax`. Otherwise its poles may fall on the cut and the kernel gives an access violation, often only on the mirrored side.
- An open O-ring groove or a thread that only touches a face gives no boolean. Let parts overlap by 0.05 mm or keep them apart by 0.05 mm.
- Coincident free-form faces (a strip glued to a skin) take minutes in a boolean. Do not cut them against each other.

Many parts at once: `part {parts:[{name, ops, ...}, ...]}`. The design is replayed once for all of them, so a module of 100 changed parts takes seconds instead of minutes.
