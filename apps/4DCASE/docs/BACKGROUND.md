# Background mode

Automated work (MCP, scripts, tests, renders) must not disturb the person at the PC. Start such a copy with

    C4D_BACKGROUND=1700x1100      size of the hidden window; 1 = default size
    CASE4D_PORT_OVERRIDE=47xxx    a port of its own
    C4D_USER_DIR=...\user         settings of its own

or `4DCASE.exe --background=1700x1100`. The Python helper `c4d_bg.py` (folder `build`) does all of this and adds one memory guard.

| | Normal | Background |
|---|---|---|
| Window, taskbar, focus | yes | never |
| Claude's cursor and keys (`drive.*`) | the PC's real mouse and keyboard | inside the program only; actions, `shot` and results are the same |
| `drive.start` files | `bridge` in the work folder | `bridge` in the settings folder |
| Screen recording | yes | no: `ui.film` and `view.film` draw films without the screen |
| File dialogs | yes | no: use `doc.open`, `doc.save`, `import`, `export` with a path |
| Browser, folders, PowerShell, crash message | open | stay closed; the log and temp/error tell |
| Clipboard | the PC's | its own |

Helper programs: start them with `CREATE_NO_WINDOW` (0x08000000). `DETACHED_PROCESS` (0x8) is wrong: a program without a console makes Windows open a new
black window for every console program it starts. Watch a process with OpenProcess and WaitForSingleObject, never with `tasklist` in a loop.
