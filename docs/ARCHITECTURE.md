# How it works

```
browser ── HTTP ──> meshkiln (C++11)                       one process, all in memory-safe pieces
                      Web       requests, rights, uploads
                      Editor    settings screens (INIx) <─> meshkiln.ini
                      Queue     fair line, kept in work/jobs/ID/
                        │ queue.concurrent child processes at a time
                        ├─ trellis-cli        picture -> raw.ply (skin) or raw.glb (textured)
                        └─ meshkiln-finish    skin -> closed, solid, simplified final.glb (a closed skin is only simplified)
                      Draw      one picture at a time, kept in work/pictures/ID/
                        └─ sd-cli             words and pictures -> out.png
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
2. flood from outside. While the flood leaks in, thicken the wall by a voxel, up to 6% of the
   model, then let the outside grow back by as much so that real hollows stay open;
3. marching tetrahedra around everything that is not outside: closed by construction;
4. pull the vertices 90% of the way back onto the skin, which restores sharp detail.

A cup stays a cup: its inside is reached by the flood. An opening narrower than 6% of the model
counts as damage and is closed only if the inside cannot be held otherwise. Settings, Surface,
Solid inside turns this off.

After that: drop loose pieces, optional smoothing, quadric simplification (the engine's).

The colored copy keeps the engine's textured mesh. The STL beside it is made solid from the same
mesh, so the two are separate files with the same outline.

## Other AI models

`shape.model` picks the networks per request. `src/Weights.cpp` lists their files once; `modelFault`
refuses a request whose files are missing or that asks for what the model cannot do. The files lie in
`models-extra` and are hard links in every `models-TYPE`, because the engine reads one folder.

- **Direct3D-V3** makes the TRELLIS.2 shape at 512, then works out the surface anew at 512, 1024 and
  1536 in turn. Without color it writes `raw.glb`, not `raw.ply`. Above 20,000 blocks of surface the
  engine shrinks the object in its grid, which costs detail.
- **Pixal3D** is TRELLIS.2 trained further, with its own three networks. No colors at 512.

Both see the front picture only. The solid remesh after them is the same.

## Pictures from words

`src/Draw.cpp` has a line and a thread of its own, and runs `sd-cli` of stable-diffusion.cpp for each
picture; its list at the top names every model, its files and its steps. `make painter` builds it with its
own ggml, apart from the engine's.

A picture and a 3D model never use the graphics chip together: `Queue::takeChip` waits until the models
being made are done and keeps new ones from starting until `freeChip`. So a picture waits for one model at
most, not for the whole line.

No model stays loaded between two pictures, so there is nothing to restart when another is chosen.
Choosing one still loads it and draws a small test at once: "online" on the page means that it worked, not
that a setting was saved. The steps on the panel come from what `sd-cli` prints.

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

`engine/speed.patch` changes copies of eight engine files at build time (spec.md, D16). To change it:
edit copies of the files, and write the difference from the originals with paths `a/src/...` and
`b/src/...`. `make engine` applies it, or warns.

## The page

`web/app.js` draws the form from the schema the server sends; no parameter is listed twice.
`web/viewer.js` is a small WebGL viewer for STL and the engine's GLB. All files are compiled into
the program. Every text from people is set as text, never as HTML.

## Files kept

| Where | What |
|---|---|
| `CONVERTED/NAME.stl` | the result; add or remove files by hand as you like |
| `CONVERTED/.meshkiln/NAME.*` | `.glb` shape for resizing, `.color.glb`, `.tex.png`, `.png` thumbnail, `.src.*` picture, `.json` facts and settings |
| `CONVERTED/.trash` | deleted models |
| `work/` | queue, pictures from words, logs, learned times |
| `meshkiln.ini`, `.meshkiln.ini.history/` | settings and earlier versions |
