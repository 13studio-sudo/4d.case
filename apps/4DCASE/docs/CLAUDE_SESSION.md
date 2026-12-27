# Claude session — Claude builds with the real cursor

The designer gives Claude a reference image of any industrial product (technical drawing, sketch, photo, render), and
Claude builds a 1:1 model in front of them with the real mouse and keyboard. It explains each step in TIPS and records the
whole session.

## The designer's side

1. Choose **Use Claude MCP** and a work folder in the start window, or later in SETTINGS > Control (Enable MCP in the AGENT
   panel opens it). A Claude session is not available with fully manual control.
2. Open the AGENT panel and click **Connect Claude**. Screen recording starts, and Claude watches the chat. The chat shows
   CLAUDE WATCHING and REC.
3. Paste the reference image with Ctrl+V, or click **Image**, or drop the file onto the panel. Then type what you want,
   for example "please build a 3D superbike based on the reference picture". Send it.
   You don't need to tell Claude anything anywhere else. Clicking Send is the signal. The chat shows "Claude is watching"
   while Claude is connected. If it says "Claude is not watching yet", your message waits and is picked up as soon as Claude
   connects.
4. Claude replies in the chat. It asks what it needs to know as clickable option cards: product, real size, level of
   detail, how many parts. Click your answers.
5. Claude takes the cursor. An orange frame appears around 4D CASE, and a bar reads "Claude is driving 4D CASE · Pause (P) ·
   Stop (Esc)". Neither the frame nor the bar shows in the recording.
   - **Esc** stops Claude. Claude drops what it was doing and gives the cursor back.
   - **P** pauses or resumes.
   - **Shaking the mouse hard** also pauses Claude, and so does clicking. A slight touch or small move of the mouse does
     not. Press P to let Claude go on.
   - Keys only count while 4D CASE is the active window. Typing elsewhere is never taken.
6. When the build is finished, Claude gives the cursor back. Click **End Claude session**. The video is saved to
   `videos\claude_<time>.mp4` in the work folder. Next to it you get `.chat.json` (the conversation) and `.drive.json` (when each batch
   ran, on the video clock). The video is recorded one file per plan task in `claude_<time>_chapters\` and joined at the end;
   `.chapters.txt` lists the chapter times (paste into a YouTube description). To drop a chapter, delete it in `.chapters.json`
   and drag that file onto `tools\video\Join chapters.bat`.

Settings > General > AGENT > CLAUDE SESSION has these options:

- Record the screen during a session.
- Show clicks and keys while Claude drives.
- Bridge folder.

## The process Claude follows (any product category)

1. **Read the reference.** Work out what the product is, which views the image contains, and how they are laid out. Look
   for front / side / top / rear views, sections, a perspective sketch, or a single photo. Note any printed dimensions.
2. **Clarify** with Ask cards, one card at a time, recommended option first. The next card appears after the answer:
   - Which product it is, and which variant.
   - The real size: one key dimension. Use a printed one if there is one. Otherwise ask, and offer typical values for that
     category.
   - The level of detail and number of parts. The default is about 20 named parts.
   - **The surfacing style** for curved bodywork, with these two options:
     - **Low-poly**: coarse FORM cages with big facets and narrow bands on the edges, like le-diamant-noir.
     - **High-refinement mesh**: an even, dense quad mesh, like a car body mesh.

     Both stay editable FORM bodies. Claude builds a basic model in that style and then hands over with TIPS, and the
     designer finishes the surfaces. Generators read it as `STYLE=lowpoly|refined` (`form3.STYLE`); `solid` (converted,
     thickened panels) stays available for a finished-looking model.
   - Anything the image leaves open, such as the hidden side or symmetry.

   Then post the build plan: parts grouped into assemblies, in build order.
3. **Slice the drawing into views.** Crop each orthographic view to its outline and show the crops in the chat. Assign each
   view to its plane, using X as the length axis and Z as up:

   | view | plane | image axes |
   |---|---|---|
   | side (elevation) | XZ (FRONT) | x = length, z = height |
   | top (plan) | XY (TOP) | x = length, y = width |
   | front / rear | YZ (RIGHT) | y = width, z = height |

   Only the views the drawing really has are used. A photo or perspective sketch stays in the chat as a reference.
   Calibrate each view by setting the canvas width so that a known dimension is true to size. Line up the views on a common
   datum, such as the ground line and the axle or centre line. Set the opacity to about 50 %.
4. **Insert the canvases with the cursor.** For each view: Create Sketch → pick the plane in the browser → INSERT → Canvas
   → type the file path into the file dialog → set Width, Centre X and Centre Y → OK.
5. **Build part by part, big to small.** Start with the main volumes, then the secondary parts, then details:
   - Sketch on the plane where the part's outline is truest, and trace the canvas with Line or Fit Point Spline.
   - Then Extrude (symmetric for centred parts), Revolve (wheels, knobs, shafts), Loft or Sweep, or use primitives.
   - Repeated parts are made once, then copied (Move with Create copy) or mirrored.
   - Each step is explained in TIPS: what, why, and how to do it yourself.

   API calls are used where a step has no sensible mouse path. They are listed in the chat as steps.
6. **Organise.** Rename the bodies, group them into assemblies, give them appearances, and hide the canvases.
7. **Present.** Show the standard views, then a 360° turntable. Give the cursor back.

## The protocol (for Claude, add-ins and tests)

### Bridge folder

The bridge folder is `bridge` in the work folder, or the folder set in SETTINGS. Use it when Claude reaches the PC's files.
The first time, Claude asks you to allow access to the work folder.

| path | content |
|---|---|
| `claude.json` | Written by Claude as `{status, expires}`, where `expires` is a unix time. While it is fresh, the chat shows "Claude is watching". While `status` is set, the chat shows what Claude is doing, with a spinner and a timer, for example "Reading your drawing 12s". |
| `state.json` | Twice a second while a session is open: on, control, paused, busy, the current batch, thinking time, recording, the window and viewport rectangles, tool, sketch mode, body and feature counts. |
| `inbox/msg_NNN.json` | The designer's messages: `{n, text, images: [file names beside it], t}`. Answers to Ask cards arrive here too. |
| `cmd/NNNN.json` | Claude writes a batch here. Write `.tmp` first, then rename. The batch is either `{actions: [...], tempo: 1}` or a control command `{control: release \| end \| pause \| resume}`. |
| `out/NNNN.json` | The batch result: `{id, state: done \| error \| stopped \| rejected, results: [...], error, status}`. Screenshots also go here. |
| `out/timeline.json` | When each batch ran, on the session clock and the video clock. |

The same batches go through the API (`drive.run`, `drive.status`, `drive.start`, `drive.end`, `drive.release`,
`drive.pause`). They also go through the MCP tools `drive` and `drive_session`.

### Targets

| form | meaning |
|---|---|
| `[x, y]` | Window pixels. |
| `"btn:sketch.create"` | A named widget. |
| `{ui: name, fx, fy, dx, dy}` | A point inside a named widget. |
| `{world: [x, y, z]}` | A model point. It fails if it falls outside the viewport or under a panel. |
| `{vp: [fx, fy]}` | A fraction of the viewport. |

Widget names:

- Toolbar and menus: `btn:<tool id>` (see `tool.list`), `grp:<workspace>/<group>` (a toolbar group's dropdown),
  `menu:<tool id>`.
- Browser: `browser:<row name>`, `browser:node:Origin`, `browser:group:<g>`, `browser:rename`.
- Context menu: `ctx:Rename`, `ctx:Group`, `ctx:newgroup`, `ctx:group:<g>`, `ctx:Appearance`.
- Tool dialogs: `field:<label>`, `option:<label>:<key>`, `check:<label>`, `sel:<label>`, `dlg:ok`, `dlg:cancel`,
  `swatch:<material>`.
- View cube: `cube:front|back|top|bottom|left|right`, `cube:home`.
- AGENT panel: `agent:input`, `agent:send`, `agent:image`, `ask:<msg>:<option>`.
- Panel areas, used to keep clicks off them: `win:agent`, `win:tips`, `win:cmddlg`, `win:cube`.

### Actions

Every action is `{do: ...}`. Options that work on any action:

- `optional`: an error does not stop the batch.
- `if` / `unless: "ui-name"`: run only when that widget is (or is not) on screen.
- `timeout`: how long to wait for a widget to appear.

| action | parameters | what it does |
|---|---|---|
| `move` | `to`, `dur` | Moves the cursor along an eased, slightly curved path. |
| `click` | `to`, `button`, `count`, `mods: ["shift"]` | Clicks. `dclick` double-clicks and `rclick` right-clicks. |
| `down` / `up` | `button`, `to` | Presses or releases a mouse button. |
| `drag` | `from`, `to` (one target or a list), `button`, `mods`, `dur` | Drags. |
| `orbit` | `yaw`, `pitch` (degrees), `at` | Shift + middle drag. |
| `pan` | `dx`, `dy` (px) | Middle drag. |
| `wheel` | `to`, `clicks` (+ is up) | Turns the mouse wheel (zoom). |
| `key` | `key: "e" \| "ctrl+z" \| "Escape" \| "Enter" \| "Tab" \| "F6"`, `times` | Presses a key or chord. |
| `type` | `text`, `cps` | Types text into a field, the sketch HUD, or a file dialog. |
| `wait` | `s` | Waits. |
| `until` | `ui` (+`gone`), `tool`, `notool`, `sketch: true\|false`, `idle` (camera settled), `timeout` | Waits for a condition. |
| `api` | `method`, `params` | Any API method. Design commands are listed in the chat as steps. Relative paths are inside the bridge folder. |
| `say` | `text`, `images` | Posts a chat message with pictures, for example the views cut from the drawing. |
| `ask` | `question`, `options: [{label, description}]`, `multi` | Shows an Ask card. The answer arrives in `inbox/`. |
| `tips` | `title`, `text` (lines starting `- ` are bullets), `step`, or `hide: true` | Updates the TIPS panel. |
| `shot` | `name`, `w` | Saves a screenshot of the whole window to `out/<name>.png` for Claude to look at. |
| `focus` | | Brings 4D CASE to the front. |

Batches that only talk (`say`, `ask`, `tips`, `api`) do not take the cursor. While a native file dialog is open, `type`,
`key` and `wait` keep working, so Claude can type a file name into it.
