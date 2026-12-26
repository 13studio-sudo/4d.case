# Engineering drawings

`drawing` turns the bodies of the open design into drawing sheets: sections, cutaways, details, dimensions, tolerances,
balloons, parts lists. Files: PDF (vector, all sheets in one file), SVG and DXF R12 (one file per sheet).
Everything is measured on the model. You give points, the program gives the values.

Two ways:

- **One sheet by itself.** FILE > Drawing, or `drawing {path, auto:{size:"A3", section:true, bom:true, iso:true, hidden:false, title, number}}`.
- **A described set.** `drawing {paths:["set.pdf","set.svg"], sheets:[...]}`. Claude writes this; so can a script.

## How to work (Claude and user)

1. Read the model first: `bodies` for names and boxes. Decide what each sheet has to explain. One sheet, one question.
2. Start with the general assembly: one full section, balloons, parts list. Then one sheet per module, then single parts.
3. Choose the section plane so that it meets what matters. Blades, bolts, shafts and rolling elements are listed in
   `nohatch` (ISO 128-3:2022: solid parts cut lengthwise stay unhatched).
4. Draw, then **read `warnings`**. "does not touch a drawn corner" means that the point of the dimension is in free space.
   For bearing centres and other virtual points this is right, anywhere else the point is wrong.
5. Keep it easy to read. Leaders do not cross, do not run over the whole object and do not touch each other. They are short and
   run outward from the part (radial) or side by side (parallel). Start each one at the side of the part that is nearest to
   the outside. With more than about 15 parts in one view, use no long leaders at all: `balloons` with `layout:"on"` puts
   the numbers on the parts, and two tables with `plain:true`, left and right of the view, give the names.
6. **Margins are always even and the sheet is balanced.** Give every sheet an `arrange` (see below): the program then shares out the free space, so the
   gaps between views, lists and frame are equal. Do not place blocks by hand. If it warns that the smallest margin is too
   small, draw a view smaller. Never let a list touch a dimension, or a section letter touch the frame.
7. Look at the PDF. Text on text, views on views, and leaders through other notes are only visible there. Move, draw again.
8. Compare `dims` in the answer with the design data. A dimension is a test of the model too.
9. Use the scales of ISO 5455: 1:2, 1:5, 1:10 and 2:1, 5:1, 10:1. 1:2.5, 1:3 and 1:4 only if nothing else fits.

## Units and places

Model points are `[x,y,z]` in mm. Places on paper (`at`, `sheet`, `labelat`) are mm from the lower left corner of the sheet.
The frame is 20 mm from the left edge and 10 mm from the others. The title block is 180 x 42.5 mm, lower right.

## Set

| Field | Meaning |
|---|---|
| `path` / `paths` | file, or list of files: .pdf .svg .dxf |
| `sheets` | list of sheets |
| `defaults` | fields that every sheet takes over |
| `dec` | decimals, default 2 (trailing zeros are dropped) |
| `first`, `of` | number of the first sheet, number of sheets |
| `angle` | mesh angle in rad, default .25. Smaller is smoother |

## Sheet

`size` A4 to A0 or `paper:[w,h]`, `scale`, `title`, `subtitle`, `number`, `rev`, `date`, `author`, `company`, `material`,
`mass` ("auto" = volume x density), `density` (g/cm3, else the density of each body), `finish`, `tolerance`, `units`,
`projection` "third" or "first", `theme` "dark", `text` (height), `frame` (false = no frame), `views`, `tables`, `texts`.

- Table: `{at:[x,y] (top left), title, head:[...], rows:[[...]], widths:[...], align:"lcr", split: rows per column}`
- Text: `{at, text, h}`; `\n` starts a new line.

## Even margins: `arrange`

A block is a view together with its dimensions, labels, marks and caption, or a table, or a text. `arrange` says which blocks
stand side by side and which under each other. Positions come from that, `at` only serves the places inside the view.

```json
"arrange": [["table1", "A", "table2"],
            {"cols": ["front", "side", "iso", {"rows": ["text1", "title"]}], "axis": true}]
```

- The outer list holds rows, from the top. A list inside it holds columns, from the left. Deeper lists change direction again.
- Names: the `id` of a view, `table1`, `table2`, `text1` ... in the order of the sheet (or an own `id`), and `title`.
- `title` is the title block. It stands last in its list and keeps the lower right corner; the others stay clear of it.
- `{"rows": [...]}` and `{"cols": [...]}` name the direction. `"axis": true` puts the views of a row on one height.
- `{"group": ["front", "top", "right"]}` moves views together, so that projections stay in line.
- `{"rows": [...], "align": "left"}` starts all blocks of a column on one line, for lists with a note under them.
- `{"hang": "A", "to": "left"}` in a column: block A may be wider than the column and reach into an empty corner beside it, for
  example a small section under the lists, beside a large cutaway. A warning names the block that it comes too near to.
- The answer holds `balance` for each sheet. `offset` is the way from the middle of the frame to the centre of weight in per
  cent (aim for less than 6), `empty` the side of the largest empty square in per cent of the frame height (aim for less than
  30), `at` its middle. Is a place empty, put a small view or a list there, or draw the small views larger.
- `margin` (default 10 mm) is the least distance. A sheet that cannot keep it gets a warning with the real value.
- The answer holds `shift` for each block. `"shift": [x, y]` in a view or table repeats that place without `arrange`, for
  example for a series of pictures that builds one sheet step by step.

## View

| Field | Meaning |
|---|---|
| `type` or `dir`+`up` | front, back, top, bottom, left, right, iso, or the direction towards the viewer |
| `at`, `ref` | the model point `ref` lies at `at` on the paper |
| `scale` or `fit:[w,h]` | scale, or the largest standard scale that fits |
| `bodies`, `exclude` | names, `*` allowed |
| `section:{p,n,depth}` | removes everything on the side of `n`. `depth` limits how far one sees behind the plane |
| `cut:[{p,n},{p,n}]` | removes the corner that is in front of all planes. A list of lists removes several |
| `wedge:{p,axis,zero,from,to}` | opens the model about an axis, angles in degrees |
| `uncut`, `nohatch` | bodies that are not cut, bodies without hatching |
| `detail:{c,r}` | round detail about point `c`, radius `r` in model mm |
| `hidden`, `tangent`, `hatch`, `lines`, `axes` | switch edges, hatching and axes on or off |
| `shaded`, `light`, `colors:[{bodies,color:[r,g,b]}]` | picture behind the lines, colours 0 to 1 |
| `centerlines:[[a,b]]`, `circles:[{c,r}]` | centre lines and pitch circles |
| `autodims` | overall sizes |
| `balloons:{items:[{n,body}],layout,r,margin}` | `layout`: `on` numbers on the parts, `radial`, or rows, columns, top, bottom |
| `labels:{items:[{text,body or p}],centre,margin}` | names outside the view, short radial leaders, placed by the program |
| `dims`, `marks` | below |
| `label`, `labelat`, `showscale` | caption |

## Dimensions

| `type` | Fields |
|---|---|
| `h`, `v`, `aligned` | `a`, `b`, and `sheet` (line at this x or y on the paper) or `off` (distance) |
| `dia` | as above, with the diameter sign |
| `radius`, `diameter` | `c`, `p` |
| `angle` | `v` (corner), `a`, `b`, `r` |
| `note` | `p`, `text`, `at`, `dot`; `auto:true` instead of `at`: placed by the program |
| `finish` | `p`, `text` "Ra 0.8" |
| `datum` | `p`, `letter`, `dx`, `dy` |
| `tolerance` | `symbol`, `value`, `datums`, `p`, `at` |

For all sizes: `tol` as "H7", "±0.1" or ["+0.015","+0.002"], `text` instead of the value, `pre`, `suf`.
Points catch the nearest true corner within 1.2 mm on paper, a point of the display mesh only within 0.3 mm. Corners come from the true curves of the model, not from the
display mesh, so a bore of 92 reads 92.

Symbols: straightness, flatness, roundness, cylindricity, profile, parallelism, perpendicularity, angularity, position,
concentricity, symmetry, runout, totalrunout.

## Marks

`{type:"cut", letter, a, b, flip, ext}` draws the cutting line with its arrows. `{type:"detail", letter, c, r, angle}` draws the circle.

## Example: a shaft

```json
{"paths": ["shaft.pdf"], "sheets": [{
  "size": "A3", "scale": 0.5, "title": "FAN SHAFT", "number": "13S-E2-04", "material": "AISI 4340", "density": 7.85, "mass": "auto",
  "views": [
    {"id": "A", "dir": [0,-1,0], "up": [0,0,1], "at": [70,180], "ref": [0,0,0], "bodies": ["Fan shaft"],
     "section": {"p": [0,0,0], "n": [0,-1,0]}, "label": "SECTION A-A", "centerlines": [[[88,0,0],[360,0,0]]],
     "dims": [{"type": "dia", "a": [345,0,66], "b": [345,0,-66], "sheet": 254, "tol": ["+0.015","+0.002"]},
              {"type": "h", "a": [100,0,-108], "b": [345,0,-66], "sheet": 99},
              {"type": "tolerance", "symbol": "totalrunout", "value": "0.01", "datums": ["A"], "p": [312,0,66], "at": [190,232]}]},
    {"id": "iso", "type": "iso", "at": [345,110], "scale": 0.32, "bodies": ["Fan shaft"], "shaded": true}]}]}
```

The complete set of the turbofan 13S-E2 (12 sheets, 200 bodies) is on https://4d.case.13studio.co.

## How it works

Each view is rendered to a depth buffer at the print resolution; every edge, silhouette and cut line is compared with it.
That is why 200 bodies with thousands of blades take seconds per sheet, where an exact hidden line removal takes minutes or
fails. Edges come from the B-rep (or from the feature angles of a mesh body), cut faces are triangulated per body and hatched
with their own angle and spacing. Code: `src/io/Sheet.cpp` and the `Sheet*.inl` files; command line tool: `tools/drawtest`.

Limits: no broken views, no exploded views yet, no weld symbols, and only the lines of a DXF are exchanged, not associative dimensions.
