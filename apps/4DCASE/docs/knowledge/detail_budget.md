# Detail budget: how far x10 / x100 / x1000 goes (measured 2026-11-25)

The designer: raise details and surface count x10, x100, x1000, find the limit, then set the balance between model quality and
app performance.

Machine for these numbers: the cloud test box (Wine, software OpenGL llvmpipe, 1920 x 935 viewport). Absolute frames
per second are far below a desktop GPU; the empty scene spins at about 11 fps here. The ratios carry over. Build time
and memory are what the kernel costs on any machine.

## The hypercar at each level (`LEVEL=1|10|100 python3 products/hypercar.py`)

| level | what it adds | bodies | B-rep faces | triangles | build | memory | spin fps |
|---|---|---|---|---|---|---|---|
| x1 | Class-A patches, trims, wheels, lights, mesh plates | 73 | 3,112 | 220,584 | 86 s | 597 MB | 6.0 |
| x10 | + tread (24 grooves), drilled discs (24), lug nuts, LED blocks (4), intake fins (6), cockpit, grille honeycomb (60) | 104 | 4,818 | 245,174 | 135 s | 694 MB | 5.5 |
| x100 | + honeycomb in every mesh (~300 cells each), tread 72, discs 72, LEDs 32, fins 20, dash buttons 60 | 189 | 18,378 | 338,486 | 383 s | 1,139 MB | 4.4 |
| x1000 | honeycomb 3,000 per plate, tread 240, discs 216, LEDs 320, fins 80, 600 buttons | (extrapolated) ~1,000 | ~150,000 | ~1.5 M | > 40 min | > 2.5 GB | ~1-2 |

From the overview camera x1 and x100 look the same; the extra detail only shows in close-ups. Detail is worth what the
camera can see.

## Where each resource runs out (micro benchmarks, `/tmp/micro.py`)

| test | 10x | 100x | 1,000x | 3,000x / 30,000x |
|---|---|---|---|---|
| one boolean cut with N hole tools | 9: 0.3 s | 100: 2.1 s | 1,024: 61 s | (n^1.8: 3,000 ~ 8 min) |
| N separate bodies (parts) | 9: 0.6 s, 11.5 fps | 100: 0.9 s, 10.2 fps | 1,024: 4.2 s, 9.9 fps, 521 MB | 3,025: 10 s, 7.5 fps, 715 MB |
| N boxes in ONE body (6N faces) | 100: 0.6 s, 10.4 fps | 1,024: 3.0 s, 11.2 fps, 357 MB | 10,000: 25 s, 6.5 fps, 753 MB | 29,929: 75 s, 4.3 fps, 1,559 MB |

Read-outs:

- **Booleans are the wall.** One boolean grows about n^1.8 with its tool count: 300 tools take ~7 s, 1,000 take a
  minute, 3,000 would take minutes more. A honeycomb or tread cut stays at <= 300 tools per boolean.
- **Thick Class-A panels make booleans crawl** (offset quintic surfaces): cut openings on the surface first, thicken
  last (the arch cut on a thick panel took 60 s; on the surface it is instant).
- **Bodies cost memory and draw calls.** About 0.2 MB and a draw call each. Repeated small parts go into one body as a
  compound (`pattern op=compound`): 1,024 parts cost 357 MB as one body against 521 MB as separate bodies.
- **Faces and triangles set the frame rate.** Past ~60,000 faces (or ~350,000 triangles) the software frame rate halves.
  On a GPU the knee moves out roughly tenfold, but memory (1.5 GB at 180,000 faces) does not.

## The balance point

| budget per vehicle | value |
|---|---|
| bodies | <= 300 (repeated parts as compounds) |
| B-rep faces | <= 20,000 (x100 hypercar: 18,378) |
| display triangles | <= 400,000 |
| tools per boolean | <= 300 |
| build time | <= 6-7 min (x100), 2 min for the overview look (x10) |
| memory | <= 1.2 GB |

Default: **x10 for overview builds and turntables, x100 for hero close-ups**. x1000 is past the limit on every resource.
Later: level of detail by camera distance (close-up detail as lightweight display meshes, B-rep only where it is edited).
