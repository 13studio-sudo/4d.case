# Changelog

## 0.2.8 (30 December 2026)

- The window stays on the screen when a script or an MCP helper moves or sizes it, or when the display or its scale changes. Before, it could stand out over the edge. Moving and sizing by hand stays free, and hidden windows (background mode, films) keep any size.

## 0.2.7 (30 December 2026)

- The title bar shows two squares (Restore Down) while the window is maximised. Before, it always showed one square.
- The title bar buttons say what they do when the pointer is on them.
- All other changes of this version are in 4D CASE.

## 0.2.6 (29 December 2026)

- Same version number as the other apps. The changes of this version are in 4D CASE.

## 0.2.5 (29 December 2026)

- Same version number as the other apps. The change of this version is in 4D CASE.

## 0.2.4 (26 December 2026)

- MCP: a broken line, a value of the wrong type or a name with broken letters no longer ends the server. The answer is an error.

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
- Presets are a .zip as in the other apps, and their colors, sizes and keys can be exchanged. New page Keyboard: every command of the File menu can have a key.

## 0.1.0 (25 December 2026)

First version of 4D CASE HYBRID X.

- New name, new local ports, settings of its own.
- Three ways to control the app: manual, Claude or an open source model, both over MCP. Asked at the first start, then in SETTINGS > Control.
- In manual mode no local server runs.
- `open_model_chat.py` connects a model on your own computer to the tools of the app.
- Has its own copy of every library, so it builds alone.
- Finds the 4D CASE apps on their new ports.
- Full source in the GitHub repository, with one build for all four apps.

The history of the predecessor is in `docs/history/CHANGELOG_3DCASE.md`.
