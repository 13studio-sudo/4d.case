# Changelog

## 0.2.8 (30 December 2026)

- The window stays on the screen when a script or an MCP helper moves or sizes it, or when the display or its scale changes. Before, it could stand out over the edge. Moving and sizing by hand stays free, and hidden windows (background mode, films) keep any size.

## 0.2.7 (30 December 2026)

- Parasolid text files (`.x_t`) open. The reader is our own: parts, names and places come in as in the file, and the faces are exact, so the parts can be edited. Binary Parasolid (`.x_b`) does not open: save it as `.x_t` or STEP.
- Find in browser: the row of the part blinks with an amber frame, eye included. New command `body.find`.
- Right-click on a part: Hide, with the key H. The key can be changed in SETTINGS.
- Right-click on Bodies in the browser: Show all. It shows every hidden body. New command `body.show_all`.
- The title bar buttons say what they do when the pointer is on them: Minimise, Maximise or Restore Down, Close.

Found and repaired while every file in the projects folder was opened:

- Volume and area: parts with long curves of many segments, such as a wing profile, were measured up to 25% too small. They are right now, and so is the mass.
- After an import of more than 100 parts, the next step could write its body over one of those parts. The numbers of the bodies no longer overlap.
- STEP files with Chinese, Japanese or Korean part names in the code page of Windows open. Before, the import stopped with "invalid UTF-8".
- IGES: an error in the packaged Open CASCADE library could stop the import of a large assembly. The app brings a repaired copy of that function (`third_party/occt_fix`). Parts keep their names from the file, and stray copies of parts no longer appear.
- Cut, join and intersect: a cut that runs all the way round a closed face, such as a tyre cut flat, changed nothing or left half of the shape out. The result is now checked with points on both shapes, and a wrong one is done again with the closed faces split.
- Parts made of steps (`part`): the kernel can answer "done" and leave a cut out. The check that looks for this now also finds a lost cut at the end of a long cutter, and the cut is done again. In a cam cover one of ten screw pockets had been missing without a word.
- Large assemblies open faster: repeated parts are meshed once and faces that need repair are repaired side by side. A motorcycle of 541 parts opens in 78 seconds instead of 200.
- `body.list` no longer fails when a step has removed all of a body, and it measures parts only once, wherever they stand.

Found and repaired while the 4D CASE DESIGN CENTRE was built through MCP:

- `export` takes `quality` from 0 to 1 for `.stl` and `.obj`. 0 writes the mesh that is on the screen: a car of 36 parts takes 3 seconds instead of 17. Live links to other programs use it.
- `sketch.profiles` also returns the `center` of every profile, so that a script can choose the right one.
- `body.props` and `body.rename` give an error for a body that does not exist. Before, the answer looked right.

## 0.2.6 (29 December 2026)

- The box that opens with a file lists everything it does, line by line: reading, each part checked, each step built, each part meshed, with OK or FAILED and the time. A ring turns while it works. The list can be scrolled, also while the file opens, and stays until you close it.
- `.case` designs open the same way: the window keeps answering while the steps are built, and Cancel stops between two steps.
- The origin planes, axes and point follow the size of the model. Around a small part they were many times larger than the part and covered it.
- Zoom to fit works for parts smaller than 2 mm.
- New command `work.log`: the lines of that list.

## 0.2.5 (29 December 2026)

- Opening a large STEP, IGES, BREP, STL, OBJ, FBX or Blender file no longer freezes the window. A box shows the step, the time and a bar, and Cancel stops it: the design stays as it was. Before, Windows said "not responding" until the file was open.
- STEP: the parts of a large file are checked in several threads. A file of 369 MB with 200 parts opens in about 85 seconds instead of about 110 on the PC it was tested on.
- New commands `work.state` and `work.cancel`: how far the opening of a file is, and stop it. They answer while the file is being read.

## 0.2.4 (26 December 2026)

A test sent wrong and missing values to every command. What it found is repaired:

- A broken line, a missing value or a value of the wrong type no longer ends the program. The answer is an error that says what is wrong.
- A fault deep inside the geometry kernel, or in the program itself, no longer ends it. The step is marked as failed and the design stays open.
- Stitch: a body that is no longer in the design gives a message. Before, it ended the program.
- Pictures (`view.render`) and joints: a list that is too short gives an error. Before, it ended the program.
- Lengths over 100 km, polygons with more than 360 sides and patterns with more than 20000 copies are refused. Before, they could freeze the program.
- Parts (`part`): new shape `nurbs`, a closed body from rows of control points. Edges can be chosen by `corner` (inner or outer), `ang` and `len`, and `soft` takes `corner` and `skip`.
- Springs (`coil` in a part): sizes that ended in "coil failed" work now, and a spring is meshed faster.
- New command `doc.close` closes a tab. A design with unsaved changes needs `discard: true`.
- Claude session: commands that only read or measure no longer wait for the step tempo.
- An unknown operation (`op`) is refused with the list of the four that exist.
- Claude session: numbers typed while a shape is drawn in a sketch now reach the size fields. Before, the first one was lost.
- Python client: it connects again by itself when the app was closed and started again, and a late answer is no longer taken for the answer to the next question.
- Tutorial: all eight pictures are new and show the present windows. The texts name the present menus.
- Guides: old version numbers and old menu names are gone.

## 0.2.3 (26 December 2026)

- Same version number as the other apps. The changes of this version are in 4D CASE CFD.

## 0.2.2 (26 December 2026)

- The chat for open source models no longer ends without a word when the model calls a tool that does not exist: it tells the model what there is, and says so if no answer comes.
- That chat asks for short thinking, which makes a small model many times faster. `--think` turns long thinking on.
- Shell: walls too thick for the body give a message. Before, they ended the program.
- Shell: a closed hollow no longer fails now and then with "cut failed".
- MCP: the description of `box` and `cylinder` says where they stand and how to cut a hole.

## 0.2.1 (26 December 2026)

Tested with a real open source model: Qwen3 8B in Ollama.

- The chat for open source models stops when the model sends the same failing command three times.
- Tool names that a model can take for its own chat format get another name in that chat.
- MCP: every modeling command answers with the names and ids of the bodies, a failed feature says how to go on, and `combine` takes one tool body without a list.

## 0.2.0 (26 December 2026)

- With Claude or an open source model you choose a work folder first. The app then writes designs, runs, pictures and films only into this folder, whoever gives the command, and refuses every other path. Manual control needs no folder. Files from other places still open.
- A dot in the title row shows the state in all four apps.
- The title row, SETTINGS (order of pages, Control, Panels, Presets, reset) and ABOUT come from one shared source and are the same in all four apps.
- SETTINGS > Control shows the local server and its port in every app. ABOUT lists the same connection components in every app.
- One spelling in the interface: color, gray, center.
- Settings and colors of a preset from the other three apps work here too; the panel layout stays.

## 0.1.0 (25 December 2026)

First version of 4D CASE HYBRID X.

- New name, new local ports, settings of its own.
- Three ways to control the app: manual, Claude or an open source model, both over MCP. Asked at the first start, then in SETTINGS > Control.
- In manual mode no local server runs.
- `open_model_chat.py` connects a model on your own computer to the tools of the app.
- Tutorial, SETTINGS and ABOUT use the shared design system.
- Opens `.case` files of earlier versions.
- Full source in the GitHub repository, with one build for all four apps.

The history of the predecessor is in `docs/history/CHANGELOG_3DCASE.md`.
