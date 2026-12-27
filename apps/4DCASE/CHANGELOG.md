# Changelog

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
