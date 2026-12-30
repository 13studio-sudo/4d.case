# Changelog

## 0.2.8 (30 December 2026)

- The window stays on the screen when a script or an MCP helper moves or sizes it, or when the display or its scale changes. Before, it could stand out over the edge. Moving and sizing by hand stays free, and hidden windows (background mode, films) keep any size.

## 0.2.7 (30 December 2026)

- The title bar buttons say what they do when the pointer is on them: Minimise, Maximise or Restore Down, Close.
- All other changes of this version are in 4D CASE.

## 0.2.6 (29 December 2026)

- Same version number as the other apps. The changes of this version are in 4D CASE.

## 0.2.5 (29 December 2026)

- Same version number as the other apps. The change of this version is in 4D CASE.

## 0.2.4 (26 December 2026)

- A case that was moved or copied together with its folder opens: the model file is looked for beside the case and in the folders around it. The log says where it was found.
- A case that cannot be opened shows a window with the reason and the missing file. Before, only the log said so.
- Commands check their values: `u abc` is refused with the range that is allowed. Before, it set the wind speed to 0.
- The answer to a command now says if it was carried out.
- A broken line or a value of the wrong type no longer ends the program or its MCP server.

## 0.2.3 (26 December 2026)

- A run with a transient part: the RESULTS view now follows it. The time steps are listed in the order they were calculated, first the iterations of the steady part, then the seconds. Before, every new step sent the view back to the last iteration.
- Benchmark `pisoFoam/LES/motorBike`: the steady part stopped at the first iteration, because the case was written without the function that its convection scheme needs. It is written now.
- Resume in the transient part: the run went on with the control files of the steady part. It now uses those of the transient part.
- The command `resume`, listed in the help, now exists.
- A time step is loaded only when the solver has finished writing it, so no surface is missing.
- A time step you pick during a run stays on screen. Pick the newest one to follow the run again.
- The command `panel <name>` also opens a panel that was closed, by hand or by `film on`.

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
- The first start takes the display scale of Windows.

## 0.1.0 (25 December 2026)

First version of 4D CASE HYBRID X.

- New name, new local ports, settings of its own.
- Three ways to control the app: manual, Claude or an open source model, both over MCP. Asked at the first start, then in SETTINGS > Control.
- In manual mode no local server runs.
- `open_model_chat.py` connects a model on your own computer to the tools of the app.
- Reads the settings and runs of earlier versions.
- Full source in the GitHub repository, with one build for all four apps.

The history of the predecessor is in `docs/history/CHANGELOG_3DCASE.md`.
