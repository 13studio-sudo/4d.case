# 4D CASE design system

Version 0.2.6, 29 December 2026. One set of rules for the four apps, the website, the readme files, the thumbnails and the films.
Change it here first. The next version of the suite (X2) then takes the change over everywhere.

## What is in here

| Folder | Content | Used by |
|---|---|---|
| `tokens/` | colours, type and spacing as `tokens.json` and `tokens.css` | everything; made by `make_tokens.py` from the two sources below |
| `fonts/` | Michroma and Share Tech Mono (SIL OFL 1.1) | website, thumbnails, film titles |
| `logo/` | cube mark, icon, app icon | everything |
| `shared_ui/` | the interface code of the apps in C++ | copied into the apps by `tools/build/sync_shared.py` |
| `web/` | `site.css`, the page style, and the scripts of the website: `site.js` (menu, galleries, films), `paper.js` (charts), `viewer.js` (3D models), `assembly.js` (the assembly slider) | website, project pages |
| `templates/` | thumbnail template, 1280 x 720 | YouTube, GitHub, website |

## Names

- The brand is **4D CASE**. It belongs to **13STUDIO**. The first product is **HYBRID X**; X2 and X3 follow.
- The apps: 4D CASE, 4D CASE RENDERING, 4D CASE CFD, 4D CASE HUB. Always in capitals, always in this order.
- File and folder names use `4DCASE`, `4DCASE_CFD`, `4DCASE_RENDERING`, `4DCASE_HUB`.
- The fourth dimension is time: a design is built step by step, moves, and stands in a flow that changes.

## Colour

One accent on neutral grey. The accent marks what can be done or what is chosen, never decoration.

| Token | Dark | Light | Use |
|---|---|---|---|
| accent | `#FF7A18` | app `#FF7A18`, website text `#C2410C` | action, choice, section titles |
| page background | `#1E1E1E` | `#F0F0F0` | website |
| app background | `#1B1C1F` | `#EDEDEF` | apps |
| panel | `#232428` | `#F7F7F8` | apps |
| panel header | `#2C2D32` | `#E3E3E6` | apps |
| border | `#3A3B41` | `#C9C9CE` | apps |
| text | `#E4E4E6` | `#1E1F22` | apps |
| dim text | `#8E8F96` | `#6C6D74` | apps |
| error, ok | `#FF5555`, `#5FD38D` | the same | state only, always with a word beside it |

Cross sections use ember, stone and steel, never pastel colours. Pressure pictures always carry their scale.

## Type

- Website, thumbnails, film titles: **Michroma** in capitals for headings, **Share Tech Mono** for everything else. Five sizes, no others:
  h1 `clamp(38px, 6.2vw, 92px)`, h2 `clamp(24px, 3.1vw, 44px)`, h3 `clamp(18px, 1.5vw, 22px)`, text 16 px, label 12 px.
- Apps: **Roboto** 15 px for the interface, **Inconsolata** for logs. The UI scale goes from 100 to 300 percent. A heading is 1.35 times the text.

## Shape

- No rounded corners, in apps, on the web, in thumbnails and in charts.
- Icon lines join. Arrow tips are sharp. Icons are drawn as vectors, never as pictures.
- Even margins on all sides. Nothing touches the edge of a picture. No line crosses a label.
- Layouts are balanced: the same card sizes in one row, one layout for the same kind of content.

## The same in every app

1. **Start choice**: manual, Claude (MCP) or an open source model (MCP). Asked at the first start, then hidden. SETTINGS > Control changes it or asks every time.
2. **SETTINGS**: pages General, Control, Appearance, Colors, Panels, Toolbox, Keyboard, Presets, always in this order. Pages of one app only, such as Recorder, Viewport and Render, stand between Colors and Panels. The HUB has no tools to arrange, so it has no Toolbox page.
3. **ABOUT**: mark, name, version, WHAT IT DOES, CONTROL, PRIVACY, SCOPE, BUILT WITH, REFERENCES, OPEN SOURCE COMPONENTS, TRADEMARKS, copyright and licence.
4. **MCP panel**: state, connect, tools, recent calls, other apps.
5. Title row (`titleBrand`: cube, name, then File, View and Settings without frames), ribbon, docked panels, theme, colours, sizes, the SETTINGS window and its Panels and Presets pages come from `C4dUi`. The start choice, the Control page and ABOUT come from `C4dSuite`. An app fills in its own rows and draws no page of its own for these.
6. **Work folder**: Claude and an open source model need a folder first, in the start window or in SETTINGS > Control. The rule lives once, in `shared_ui/C4dFolder`: every place that writes asks `mayWrite` (or `mayStore` for its own settings and logs) and takes its default from `place`. Test: `tools/tests/t_folder.py` of the source.
7. **State dot** (`stateDot`), left of the settings button: green ready, orange working, amber look here, red broken.
8. In manual mode no server runs, and the MCP server refuses commands.
7. **Presets** are .zip files. An app that opens the preset of another app takes over the look (theme, colours, sizes) and leaves the rest.
8. The first start takes the scale of Windows, for example 150 %.
9. The words in the apps use American spelling: color, gray, center.

## Local ports

| App | Port |
|---|---|
| 4D CASE | 47400 |
| 4D CASE RENDERING | 47410 |
| 4D CASE CFD | 47420, film copies 47421 |

They are fixed, so each app finds the others.

## Website

- An app page has two sections: a gallery with five pictures of the key features, then the full text.
- A project page reads like a journal article: numbered chapters, figures with captions, sources, and a download chapter.
- Films are YouTube embeds. A film loads only after a click. The one exception is a CFD comparison: it plays in the page's own player, see the next section.
- Pictures are real renders, real screens and real solver results. Every number comes from a log.

## CFD comparisons

The standard form for two runs of one project, such as with and without a part. AQUILA, Le Diamant Noir and MANTA use it. The chapter is called "The flow in time" and has two figures, one under the other.

**First film: side by side.** Two columns, one for each run, and three rows from the same side camera:

| Row | Content | Colour scale at the left |
|---|---|---|
| 1 | pressure in a plane beside or in the middle | pressure coefficient Cp, red over white to blue, -1 to 1 |
| 2 | vorticity in the same plane, on black | vorticity x in 1/s, cyan and blue over black to red and yellow, the same limit on both sides of zero |
| 3 | the vortices, coloured by air speed | air speed in m/s, black over blue to white, from 0 |

**Second film: one above the other.** The vortices of both runs from one fixed camera. The names stand at the left, the colour scale of the air speed below them.

**Rules for both films**

- The flow time stands at the top right, at exactly the same place in every CFD film, also in one that shows a single run. In a picture of 3840 x 2160: Share Tech Mono, 28 px, colour 242 242 240, the last pixel of the "s" at x = 3724, the top of the capitals at y = 121 (baseline y = 141). Text: `FLOW TIME  0.0361 s`, two spaces before the number, four decimals.
- The flow time is drawn on the finished 4K picture, on whole pixels. A picture that already has the text is never scaled up or stretched. Smaller versions are made from the finished 4K film.
- Heading of a run: its name in Michroma, one line in gray below it that says what is different, a thin white upright line, then Cd and Cl. More numbers only when the text needs them.
- Both runs have the same camera, the same colour limits and the same flow time in every picture. Otherwise the eye compares the settings and not the flow.
- The numbers are the means of the runs that are shown, and the same as in the text and the tables.
- Black background, no program name, no logo, no frame.
- 2560 x 1440, 60 pictures a second, about 24 seconds, in a loop. A 1280 version as mp4 and webm for phones.
- Player: start and pause, a time bar in the accent colour that can be dragged, and the time. The film starts when it is seen and loads nothing before.
- Caption: "Fig. N." and then what the rows show, from the top, and what is transparent or cut.

The films carry no program name, so a finished film can be used again as it is. Nothing has to be solved again.

## Words

- Short full sentences in plain English. Say what was measured and what was guessed.
- Credit every source with author, year, title and link. A project page says that it is not peer reviewed.
- Third-party parts keep their licence and are listed in ABOUT, in `CREDITS.md` and in the readme.

## Thumbnails

1280 x 720, below 2 MB. Words at the upper left, the object at the lower right.

| Part | Place, in pixels from the upper left corner |
|---|---|
| Title | x = 60, up to three lines in Michroma, capitals from y = 48 to 208. White, gray, white |
| Amber line | x = 60, capitals from y = 238 to 255, Share Tech Mono: `NAUTILUS  /  4D CASE MCP` |
| Object | the middle of its outer box at x = 898, y = 480. At most 591 wide and 443 high: x from 600 to 1191, y from 257 to 700 |

- Measure the outer box from the visible pixels of the object, not from the picture it was cut from.
- A long wake or a second picture may run to the edge. Then the main object is centred, not the wake.
- The object keeps clear of the words, and the background runs on to all four edges.
- Make one with `python templates/thumbnail.py engine.png "HOW CLAUDE|BUILDS A TURBOFAN|OF 200 PARTS" "NAUTILUS  /  4D CASE MCP" out.jpg`.

## Changing the system

1. Change the master here and raise `VERSION`.
2. `python tokens/make_tokens.py`, then `python ../tools/build/sync_shared.py`.
3. Build the apps and the website. `sync_shared.py --check` reports a copy that differs.
4. Pack `zips/4DCASE_DESIGN_SYSTEM_<version>.zip`. A zip is never overwritten.

Built on the look of 13studio.co by 13STUDIO.
