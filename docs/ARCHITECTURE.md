# How it works

```
browser ── HTTP ──> meshkiln (C++11)                       one process, all in memory-safe pieces
                      Web       requests, rights, uploads
                      Editor    settings screens (INIx) <─> meshkiln.ini
                      Queue     fair line, kept in work/jobs/ID/
                        │ queue.concurrent child processes at a time
                        ├─ trellis-cli        picture -> raw.ply (skin) or raw.glb (textured)
                        └─ meshkiln-finish    skin -> closed, solid, simplified final.glb (a closed skin is only simplified)
                        └─ meshkiln-split     the STL -> pieces and pins, if asked for
                      Draw      one picture at a time, kept in work/pictures/ID/
                        ├─ sd-server          words and pictures -> out.png; stays while no model is made
                        └─ sd-cli             the same, loaded for each picture
                      Library   final.glb -> size, base, position -> CONVERTED/NAME.stl
```

## Why child processes

A crash or an out-of-memory kill in the engine ends one request, not the server. Cancel ends the
process group at once. All the engine's memory is returned between requests.

## From skin to solid

The networks decode a surface about two voxels thick with small holes, not a volume. The engine's
own watertight step wraps that skin on both sides. The result has no open edge, so every checker
calls it watertight, yet it is an eggshell: the test goblin at 100 mm held 9.9 cm3 instead of 67.9.
`engine/solid.h` finds the inside first:

1. distance from every grid node to the skin; nodes nearer than one voxel are wall;
2. inside by count: along each axis a line through the node crosses the skin, to either side, an odd number of times when
   the node is inside. Six such lines vote, and four make the node inside. A skin with a large opening, an arm or a body cut
   off at the edge of the picture, has no inside for a flood to find, and this gives it one, with a lid where the opening
   is. Thin flakes of it beside loose sheets (hair) are taken away again. With the bed known, a line down that meets
   nothing counts as crossed (spec.md, D56);
3. flood from outside, which stops at the wall and at what the count found. While the flood leaks in, thicken the wall by
   a voxel, up to 6% of the model, then let the outside grow back by as much so that real hollows stay open;
4. `joinLoose`: a part that does not touch the body, such as a wheel, is joined to it with a rod through its middle, or at
   the nearest point; crumbs go, and parts far away stay apart (spec.md, D38);
5. marching tetrahedra around everything that is not outside: closed by construction;
6. pull the vertices 90% of the way back onto the skin, which restores sharp detail.

A cup stays a cup: its inside is reached by the flood, and a line from it crosses the cup's wall twice, in and out, so the
count says outside too. An opening narrower than 6% of the model
counts as damage and is closed only if the inside cannot be held otherwise. Settings, Surface,
Solid inside turns this off.

After that: drop crumbs, optional smoothing, quadric simplification (the engine's).

The colored copy keeps the engine's textured mesh. The STL beside it is made solid from the same
mesh, so the two are separate files with the same outline.

## Other AI models

`shape.model` picks the networks per request; the page calls them Everyday (`trellis`), Look-alike
(`pixal3d`) and Sharpest (`direct3d`). `src/Weights.cpp` lists their files once; `modelFault`
refuses a request whose files are missing or that asks for what the model cannot do. The files lie in
`models-extra` and are hard links in every `models-TYPE`, because the engine reads one folder.

- **Direct3D-V3** makes the TRELLIS.2 shape at 512, then works out the surface anew at 512, 1024 and
  1536 in turn. Without color it writes `raw.glb`, not `raw.ply`. Above 20,000 blocks of surface the
  engine shrinks the object in its grid, which costs detail.
- **Pixal3D** is TRELLIS.2 trained further, with its own three networks. No colors at 512. It builds the
  shape through the camera of the picture, so it is told the lens (`shape.fov`, `--fov`).

Direct3D-V3 sees the front picture only. Pixal3D takes several where `lookSides` (`src/Weights.cpp`) finds the
folder `meshkiln-views` beside the engine, which `engine/finish.cmake` leaves when `engine/views.patch` was applied,
and where the four `pixal3d_mv_*` files are in the weights folder (the extra `pixal3d-views`). The patch lets
`--model pixal3d` take `--view`: every view projects the grid through its own camera, the front one turned around
the upright axis, and the projected features and the overall description are averaged, as Pixal3D's own
multi-view pipeline does; the networks trained for that are read instead of the single-picture ones. One
description for all views, so a step costs what it costs with one picture. Everyday's blending settings
(`image.blend`, `image.yaw`, `image.turns`, `image.stages`) do not apply.

Those networks are published as safetensors only. `src/Convert.cpp` (`meshkiln --weights`) writes one as the
engine's GGUF: names kept, tables of two sides and more at 16 bits, rows at 32, the makers' JSON inside. Its
output is the same to the byte as that of the engine's own Python converter. `tools/get-models.sh pixal3d-views`
downloads, converts and deletes. The solid remesh after all of them is the same.

## Pictures from words

`src/Draw.cpp` has a line and a thread of its own, and draws with stable-diffusion.cpp; its list at the top names every model, its files and its steps. `make painter` builds it with its
own ggml, apart from the engine's.

A picture and a 3D model never use the graphics chip together: `Queue::takeChip` waits until the models
being made are done and keeps new ones from starting until `freeChip`. So a picture waits for one model at
most, not for the whole line. Drawn together both are slower than one after the other (E46).

Qwen-Image and its Turbo have a second set of files, `kFull` in `src/Draw.cpp`: the network at full
precision and a larger reader of words and pictures. `draw.precision = full` uses them where all are on
the server, and the standard ones otherwise, so the setting never stops a drawing.

A chip that hung leaves rubbish and still reports success, so a statue with colors in it is drawn again once, with the program started anew.

`src/Memory.cpp` answers `GET /api/memory`, the indicator at the top right of every page: the chip's totals from
`/sys/class/drm`, the memory from `/proc/meminfo`, and for each program the server started what it holds on the chip
(`/proc/PID/fdinfo`) and in memory. It reads only; a program named `sd-*` is a picture model, any other a 3D model being made.
It also tells what the chip may use (`chipLimit`), the computer's memory and whether the chip takes its share from it.
With those, `Queue::roomFor` starts a 3D model beside others only where all fit (the most each kind held, learned as
`chip:KIND` and `ram:KIND` in `work/times.json`, never below the table `kHeld`), and marks one that fits only without the
picture model (`Job::crowded`), for which `Queue::clearing(true)` has the picture model leave the chip. The page gets the
same figures as `room` and greys what does not fit alone (`fits` and `fitsPicture` in `web/app.js`).
While a model is made, `Queue::run` asks `chipHeld` every second what its programs hold, and the most is kept by kind in `work/times.json`
(`chip:512-color`). `Queue::plan` and `Draw::plan` turn that and the settings into what the work would take at once; the page shows it as "Reserved for work".

`src/Keeper.cpp` keeps the model in memory: it starts `sd-server` as a child, on a socket file in
`work/pictures/` instead of a port, and asks it for each picture. It is stopped before a 3D model is made
(`Queue::clearing`), unless `draw.beside` says the chip has room for both and the model to be made fits beside it, and started again with a tiny picture when nothing has wanted the chip for five seconds. If it
cannot stay, or with "Keep it in memory" off, `sd-cli` loads the model for each picture.
Choosing another model loads it and draws a small test at once: "online" on the page means that it worked, not
that a setting was saved. The steps on the panel come from what the program reports.

`draw.concurrent` pictures are drawn at the same time (D48). `Draw` has four hands, each a thread with a
`Keeper` of its own (`painter.sock`, `painter-2.sock`, ...); those beyond the setting rest. The lowest free
hand takes the next picture, and a further copy of the model is started only when the ones before it have
answered, so it is the newest copy that finds the memory full. When a copy falls while others are in memory,
that many do not fit: its picture goes back in line, and `together()` allows fewer until the model, the
precision or the setting changes or the server starts again. The further copies give their memory back
when no picture waits, before another model is tested, and always before a 3D model (`Draw::clear`).
Pictures share the chip with each other (`Queue::takeChip(..., shared)`), never with a 3D model.
`Draw::fit` is the first limit: the chip's memory as Linux reports it for an AMD chip, divided by the model's
files plus 7.5 GB of work. It is needed because Linux does not refuse memory at the chip's limit; it moves
idle memory aside, so nothing falls until the whole machine is short (E56).

## The subject first

On the Create page a picture is first drawn again as a statue (`Draw::add` with `statue`, the fixed words in
`Draw::statueWords`): grey clay, or with `color` painted in the picture's colors, which is what the page asks for when a
colored copy is wanted. It waits in `work/pictures/ID/` until the person says it is good; `POST /api/jobs` with `statue=ID`
then uses it as the front picture.

A picture with several views of one thing is found by `web/views.js` in the page (spec.md, D37), which sends them as one
sheet of equal cells with `sides` and `cols`. `Draw::statueWords` then asks for all views at once, and `Draw::views` cuts the
drawn sheet along the cells into front, right, back and left for the engine. What the person sent is kept beside it as
`original.png` or `.jpg`, only to be shown. `Draw::load` counts how often the server died while drawing an item (`fell`) and
gives up at two.

With `turn` the other sides are drawn from the one picture (spec.md, D41): the front first, then each side from that front
with `Draw::turnWords`, all kept as `one-SIDE.png`. `join` puts them on one sheet, which goes the same way as a sheet the
person sent.

Before the engine runs, `meshkiln-finish --subject` (`engine/subject.h`) cuts the main subject out of every picture with the
engine's own BiRefNet: also from pictures that arrive partly clear, where the engine would skip that step. With
"Only the main subject" on, the largest thing stays and what lies more than 3 % of the picture away from it goes.
The result is `NAME.cut.png` beside the picture; the page shows it as the request's picture. If no subject is found the engine's
own way decides (after `settleAlpha`).

## Pieces

An STL that was added is cut from a sound copy, `sound.stl` in the request's folder, when it needs one: holes are closed by
`meshkiln-finish`, more than a million triangles are reduced, a text STL is written as binary. The added file stays as it is. When
it is sized again, the file as it came is kept as `.meshkiln/NAME.came.stl`, and every later change starts from that.

`splitter/` is a program of its own (C++17, with Manifold for the cutting). `Queue::cut` runs it on the finished
STL, after the model is in the library, so a failure never costs the model.

1. `--sheet` draws the model from four sides, grey, in one picture. The picture model repaints it with a
   legend (`Draw::colorParts`): one colour for the head, one for the upper body, and so on, as a model kit is
   divided, or the pieces a person named (`parts.list`, checked by `piecesOf` in `Params.cpp`). The picture stays
   with the model (`Library::setMap`), so that somebody can look at it first (`parts.first`) and the cut that
   follows uses that very picture; the last four paintings stay, and `useMap` picks another. The colours are read
   back onto the triangles (`Labels.h`). The cutter is told which colours were asked for (`--paints`, from
   `paintsOf`): each shade of the picture gets the name of the one nearest in hue, or none, so that a darker
   shade of one colour is no part of its own (D68).
2. `Shape.h` starts from 1500 patches. First the two sides of anything thin become one, then what has one colour,
   whatever its shape; then the least separate parts join until few enough are left. Without paint, thickness
   and creases decide. A small part that holds a good share of one colour is a thing the painter named (a spear,
   a horn) and no crumb; it is joined only when there are too many parts, and after borders nobody painted.
3. `Plan.h` fills a grid with the parts. A thin part lying on a body owns only its own thickness of the inside, two
   areas of one colour that meet inside become one part, and thin films of one piece on another go (`fins`). Then it
   finds an order in which each slides out in a straight line. A part that is caught gives cells to its neighbours;
   one that still is stays joined. Before that, `thread` joins two parts of one long thin thing that lie on one
   line with what holds it between them, a spear in a fist: the holder gets a hole, the shadow of the thinner half
   along the line, and the rod comes out along itself only (D68).
4. `Joint.h` places loose pins, as large as both sides allow, and the holes for them. A pin that clicks has two prongs
   at each end with a bulge that opens in a chamber inside the hole; the prongs are thin enough to bend 2.5 % (up
   to about 3.5 % on the smallest). Where nothing that clicks fits it places a plain peg.
   Where no such pin fits, a stud grows on one of the two pieces (`studSizes`, `roomStud`), the smaller one if it can, with
   prongs at its free end; they bend less, since layers may run across them. Then a plain peg, then glue. A stud is
   refused if its foot does not stand on its piece, or if something would run into it on the way in or out.
5. Each piece is cut, laid on its best flat side, and written with the pins, the snap test (`test.stl`), all in place,
   and `parts.json`. In `assembled.stl` the loose pins are numbered from 1001, and `links` in `parts.json` names the two
   pieces of each. `--verify on` slides every piece out and pulls every pin.

## Virtual supports

`supports()` in `web/viewer.js` works in the browser, when "Overhangs" is first pressed. It lays a grid over the model from
above, takes the lowest underside steeper than 46 degrees in each square, and sends one line through it: from
each such underside down to the next upward face, or to the bed. Gaps under 1 mm are left out. A slicer decides on
its own; this shows where to expect supports before printing.

## Coordinates

GLB: Y up, unit cube. STL and the page: millimetres, Z up, front toward -Y, resting on Z = 0,
centred in X and Y. `src/Mesh.cpp: place()` does it all from the `print.*` values, which is why size
and base can change later without the engine.

## The queue

A request is a folder: `job.json`, its pictures, `log.txt`. The order is worked out each time: with
"Take turns" on, people alternate, so a batch does not block the others. Restarting the server puts
an interrupted request back at the front.

`queue.concurrent` threads work on the line, each with its own engine process; a request that ends
wakes the others. Waiting times are worked out by handing the line to the first free place.

A model's last steps (closing gaps, making it watertight, simplifying) are the processor's alone. With
`queue.overlap` such a request is marked `tail` and gives up its place, so the next one starts on the chip
meanwhile: `Queue::chip` counts those that hold a place. Not before pieces, which are painted on the chip.

Models from several views are timed apart (`1024-4v`); a number not measured yet lies between its neighbours, or counts every view in full.
Time left comes from what this machine did before: `work/times.json` holds a moving average for
each detail level and AI model, with and without color, at 12 steps; `512@2` is
a run that shared the machine with one other. Without a measurement, n models are taken to need n
times as long. The bar's stages are in `src/Queue.cpp`
(`kStages`). Measured on a Ryzen AI 9 HX 370 (Radeon 890M, Vulkan) with q4, detail 512, 12 steps,
in seconds:

| Stage | No color | With color |
|---|---|---|
| cut-out and reading the picture | 10 | 11 |
| rough form | 84 | 85 |
| detail | 40 | 40 |
| surface | 9 | 9 |
| coloring | | 34 |
| unwrapping and writing | under 1 | 11 |
| finishing, with the solid remesh | 10 | 8 |
| in all | 154 | 198 |

## Speed

`engine/views.patch` is a second patch of the same kind, on four files, one of them a header (its copy's folder
goes in front of the engine's `include`) and two of them sources of `trellis-cli` itself. Each patch is applied
alone: one that no longer fits is left out with a warning, and the other stays.

`engine/speed.patch` changes copies of nine engine files at build time (spec.md, D16). To change it:
edit the copies in `build/engine/meshkiln-speed/`, and write the difference from the originals with paths
`a/src/...` and `b/src/...`, one file after the other in the order they are in now:
`diff -u --label a/F --label b/F external/trellis.cpp/F build/engine/meshkiln-speed/F`. `make engine`
applies it, or warns. `engine/finish.cmake` swaps the copies in for the engine's library and, for the one
file of the graphics layer, for `ggml-vulkan`.

Three things in it are not about the networks' arithmetic:

- Results are read back through the staging buffer (`ggml_vk_buffer_read_2d`). On a chip that shares the
  computer's memory the buffers are mapped for writing, and the processor reads such memory many times
  slower. Same numbers, less waiting: E49.
- `MESHKILN_ROUGH_STEPS` gives the first network steps of its own (`shape.rough_steps`, D46).
  `Queue::engineCommand` sets it through `/usr/bin/env`, so each request has its own; an engine built
  without the patch ignores it.
- `MESHKILN_VIEW_TURNS` lets four or more views take turns, the even ones in one step and the odd ones in
  the next, each weighted among those of its turn (`image.turns`, D47). The server keeps the views as
  front, right, back, left, so the turns are front and back, then the sides. Set as the line above.

## The page

`web/app.js` draws the form from the schema the server sends; no parameter is listed twice.
What is on its way is one box (`box()`), the same in the middle and on the right, updated in place.
`web/viewer.js` is a small WebGL viewer for STL and the engine's GLB. All files are compiled into
the program. Every text from people is set as text, never as HTML.

## Files kept

| Where | What |
|---|---|
| `CONVERTED/NAME.stl` | the result; add or remove files by hand as you like |
| `CONVERTED/.meshkiln/NAME.*` | `.glb` shape for resizing, `.color.glb`, `.tex.png`, `.png` thumbnail, `.src.*` picture, `.json` facts and settings |
| `CONVERTED/.meshkiln/NAME.parts/` | its pieces: `01.stl` and on, `pins.stl`, `assembled.stl`, `parts.json` |
| `CONVERTED/.trash` | deleted models |
| `work/` | queue, pictures from words, logs, learned times |
| `meshkiln.ini`, `.meshkiln.ini.history/` | settings and earlier versions |
