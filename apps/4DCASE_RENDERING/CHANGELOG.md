# Changelog

## 0.2.6 (29 December 2026)

- Same version number as the other apps. The changes of this version are in 4D CASE.

## 0.2.5 (29 December 2026)

- Same version number as the other apps. The change of this version is in 4D CASE.

## 0.2.4 (26 December 2026)

- New command `render.cancel`, and the MCP tool `render_cancel`: stops a running render.
- Size and samples of a render are checked before it starts.
- A film whose pictures cannot be written, for example on a full disk, stops with an error. Before, pictures were missing without a word.
- A broken line or a wrong value for `viewport.screenshot` no longer ends the program.
- MCP on Windows: names with letters such as é or 漢 arrive unchanged.
- Python client: it connects again by itself when the app was closed and started again, and a late answer is no longer taken for the answer to the next question.
- Error messages say which value is missing. Old menu names in the guides are gone.

## 0.2.3 (26 December 2026)

- Same version number as the other apps. The changes of this version are in 4D CASE CFD.

## 0.2.2 (26 December 2026)

- The chat for open source models no longer ends without a word when the model calls a tool that does not exist: it tells the model what there is, and says so if no answer comes.
- That chat asks for short thinking, which makes a small model many times faster. `--think` turns long thinking on.

## 0.2.1 (26 December 2026)

Tested with a real open source model: Qwen3 8B in Ollama.

- The chat for open source models stops when the model sends the same failing command three times.
- Tool names that a model can take for its own chat format get another name in that chat.

## 0.2.0 (26 December 2026)

- With Claude or an open source model you choose a work folder first. The app then writes designs, runs, pictures and films only into this folder, whoever gives the command, and refuses every other path. Manual control needs no folder. Files from other places still open.
- A dot in the title row shows the state in all four apps.
- The title row, SETTINGS (order of pages, Control, Panels, Presets, reset) and ABOUT come from one shared source and are the same in all four apps.
- SETTINGS > Control shows the local server and its port in every app. ABOUT lists the same connection components in every app.
- One spelling in the interface: color, gray, center.
- Arrows of trees, lists and panels are filled triangles, as in the other apps.

## 0.1.0 (25 December 2026)

First version of 4D CASE HYBRID X.

- New name, new local ports, settings of its own.
- Three ways to control the app: manual, Claude or an open source model, both over MCP. Asked at the first start, then in SETTINGS > Control.
- In manual mode no local server runs.
- `open_model_chat.py` connects a model on your own computer to the tools of the app.
- New file types `.4dcr` and `.4dcrm`. Studios and materials of earlier versions still open.
- Full source in the GitHub repository, with one build for all four apps.

The history of the predecessor is in `docs/history/CHANGELOG_3DCASE.md`.
