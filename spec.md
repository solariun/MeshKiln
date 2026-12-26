# MeshKiln - specification (spec-driven development)

What this repository is, what was decided, what is proven and what is open. Updated with every
change. How it works inside: `docs/ARCHITECTURE.md`.

### Changelog

| Date | Change |
|---|---|
| 2026-12-26 | **Every piece clicks where it can, and the pins are shown** ("what I am missing is the snap in place we agreed on"): pins built into thin pieces, plain pegs only as a last way, loose pins drawn in white in the Pieces view, which opens a little apart. D30, E27. |
| 2026-12-26 | **The chip's memory in the installer, and a way to try others** ("put this memory option in install_linux.sh, also an option to test others"): D29, E26. Chips with 4 GB or more from the BIOS were left out before. |
| 2026-12-26 | **Virtual supports in the overhang view** ("arrows toward the plate or to where it touches, almost like a support, but only virtual") and **the original picture as a view** beside it (both asked for): `supports()` in `web/viewer.js`. |
| 2026-12-26 | **Pieces that make sense** ("this pieces does not make any sense", "the cut must make sense for printing separately"): the painter gets a fixed legend of body parts instead of "every separate part", colour leads and shape follows: D26, E23. |
| 2026-12-26 | **Pins that click and hold** ("a pin with some bulge that when placed inside holds in place"): two prongs, a bulge, a chamber in the hole, and a snap test to print first: D27, E23, P12. |
| 2026-12-26 | **The main subject is cut out first, always** ("the first step is to always get the main subject out of the picture"): `engine/subject.h`, `image.subject`: D28, E22. |
| 2026-12-26 | **Images has its own page**, and "Start from pictures" stands beside the words (both asked for). **Opening a picture or a model shows a gauge** with what has arrived, so a slow phone does not look stuck (asked for). |
| 2026-12-26 | **Pieces to print and paint apart** ("divided into coherent pieces so it is easy to print in parts, and to be manually colored", "pop in place", "visible in the main create screen"): `splitter/`, `make splitter`: D24, E20, E22. |
| 2026-12-26 | **The page**: words first, with an Advanced button; picture models only on the AI model page; panels dragged wider; pictures and models together on the right; every request a box with gauge, time, Stop and Delete, chosen as soon as it is sent and shown in the middle too (all asked for): D25. |
| 2026-12-26 | **Drawn pictures no longer get a wall behind the model**: Qwen-Image leaves single pixels slightly transparent, and the engine took that for a finished cut-out, so the white background became a plate as large as the picture. `settleAlpha` makes such pictures opaque before the engine sees them (E22). |
| 2026-12-26 | **The picture model stays in memory** ("if possible always loaded"): D22, E21. |
| 2026-12-26 | **Qwen-Image 2.1 Turbo is the picture model a new install starts with**, instead of the full Qwen-Image: nearest to the drawing in E18 and about four times as quick (chosen by the owner). The others stay one click away: D21. |
| 2026-12-26 | **Pictures from words** ("a prompt with the images to generate another custom one, or only a prompt", "one click change and a panel with the status in real time"): `src/Draw.cpp`, four models, `make painter`, and the installer sets all of it up: D21 to D23, E18. |
| 2026-12-26 | **A surface that arrives closed is kept**: the finisher no longer welds or remeshes it, it only simplifies. Direct3D-V3's is; the remesh had put teeth along its creases, and welding tore small holes (E15). |
| 2026-12-26 | **Other AI models**: Direct3D-V3 and Pixal3D can be chosen per request, and the installer downloads them for every Detail ("install all the available model for the 512, 1024 and next above and any other you deem good for us"): D20. Hunyuan3D 2.1 was looked at and left out: its license does not apply in the EU, not even for home use. |
| 2026-12-24 | **One whole core stays free**: `engine.threads` starts as all threads less those of one core, at least 1: on a first run, with `--force`, and whenever it is 0, not set. A number set by hand stays (asked for; it was all threads less one). |
| 2026-12-24 | **The graphics chip may use all memory but 5 GB** by default, instead of 25 GB ("all the memory less 5G to run the server and linux smoothly"): D18. |
| 2026-12-24 | **One click changes the type** on the AI model page, and **a panel says which model is online** and when another has arrived ("make choosing easy as clicking", "a panel in the screen to say when the new model is online"): D19. |
| 2026-12-24 | **The installer turns on f16**, downloads all three types and missing files on every run, without `--update`, goes on after a broken download, and sets all threads but one (all asked for). `engine.threads` now also limits the finisher and the patched engine parts (`engine/threads.h`). |
| 2026-12-24 | **mesh.local opened after 5 s on a Mac**: only an IPv4 address was announced. `deploy/name.sh` announces the IPv6 one too (D17). |
| 2026-12-24 | **Home server** ("services for enabling mesh.local", "25G ram as vram for the GPU", "at least 4 sessions", "use all the power from it"): `install_linux.sh` announces mesh.local, raises the GPU memory limit, sets full speed, updates code and weights, and goes back to defaults (D17, D18). Port 80 works without root (`--port 80`). q4 starts with 8 steps (E9). |
| 2026-12-24 | **Speed** ("enhance the speed to the limit"): `engine/speed.patch` (D16, E8, E9). |
| 2026-12-24 | **Crash on Linux fixed**: the thumbnail of every finished model called `stbi_write_png` with a parameter missing, because the engine's copy of stb has one more and `Mesh.cpp` declared it by hand. All stb calls now go through `src/Stb.h`. |
| 2026-12-24 | **`install_linux.sh`** ("download Q4 and Q8 and also add all the files for that, make the q4 enabled"): D15, E7, the service template, `--get` and `--set`, a Linux build on GitHub. |
| 2026-12-24 | **Several models at the same time** (D13, E6) and **the AI model page** (D14), both asked for. `running` in `GET /api/jobs` is now a list. Progress positions with color follow E5. |
| 2026-12-24 | **First real run with color through the page** measured (E5); P6 closed. |
| 2026-12-24 | **Settings as graphical panels** ("a full graphical interface to show each parameter on section internal panels, a graphical element for each item", "a panel that explains each one"): groups, effects and icons for all 60 parameters; folder picker. The work is in INIx (its D12, D13). |
| 2026-12-24 | **Truly solid models** (D6, E3): the engine's watertight step gave a closed but hollow shell. `engine/solid.h` replaces it. |
| 2026-12-24 | **First version.** Asked for as a C++11 web server that only uses the engine for the best local image to STL model, with a page laid out as picture and parameters left, newest model in the middle, finished models right from a `CONVERTED` folder set by INI, and graphical management. Then added on request: shared queue, INI library and editor as a submodule, port 8080, these documents. |

## 0. Decisions

| # | Decision |
|---|---|
| D1 | **Model: Microsoft TRELLIS.2-4B through trellis.cpp** (MIT, GGML). The strongest open image to 3D model found with a C++ GGML runtime that has Metal, CUDA, Vulkan and ROCm. Q8 weights by default. |
| D2 | **The server is strict C++11** with stb as its only third-party code. The engine and `engine/finish.cpp` are C++17. |
| D3 | **The engine is a child process per request**: a crash or lack of memory costs one request, and its memory is returned. |
| D4 | **The engine's repository is not modified.** `engine/finish.cmake` adds our program to its build from outside, so updates stay easy. |
| D5 | **INI work lives in INIx**, a separate reusable repository, used as a submodule. One schema in `src/Params.cpp` makes the form, the settings, the file's notes and the checks. |
| D6 | **"Watertight" is not enough; models must be solid.** The inside is found by flooding from outside, on by default. |
| D7 | **The queue is fair**: with "Take turns" on, people alternate. Everybody sees every request; only its sender or the settings holder can cancel it. Restarting loses nothing. |
| D8 | **Anyone may change settings**, as asked, except the parameters tagged `local` (programs, folders, address, port), which could harm the server: only from the server itself. A password can restrict the rest. |
| D9 | **Finished models are plain files.** `CONVERTED/NAME.stl` can be added, copied and removed by hand. Deleting on the page moves to `.trash`. |
| D10 | **STL in millimetres, Z up, resting on 0.** Size and base can change later without the engine. |
| D11 | **Default port 8080.** |
| D12 | **Own name, look and pictures.** The layout follows the screenshot given; no name, art or text of the service in it is used. |
| D13 | **`queue.concurrent` (1 to 8, default 1) models are made at the same time**, each in its own engine process with its own weights in memory. The default stays 1 because two would not fit well in 16 GB and share one graphics card. Lowering it stops nobody. |
| D14 | **The weights are explained and linked, not downloaded, by the page**: `src/Weights.cpp` is the one list of files, types and links. Downloading stays with `tools/get-models.sh`, on the server. |
| D15 | **The Linux installer gets q4, q8 and f16 and turns on f16** (asked for; q4 before); every run downloads missing files, and keeps a later choice of type. It builds as the normal user and uses root only for packages and the service. NVIDIA uses CUDA if its toolkit is there, else Vulkan. It lets the port through `ufw` from local addresses only, if that is on (asked for: "access. permission and so on"), and stops if another program has the port. The default elsewhere stays q8. |
| D16 | **Speed changes are a patch on copies of the engine's files** (`engine/speed.patch`, applied by `engine/finish.cmake` at each configure). The submodule stays as it came (D4). If an engine update no longer fits, the build warns and goes on without the patch. Only changes that keep the results are in it: rotary positions computed on whole rows; one token for the "no picture" pass; no padding for Metal; F16 keys and values on Vulkan with sums still in F32 (`--fa-fast` also lowers the sums, which the engine's authors found harmful, so it is not used); deformable convolution and simplifying on all processor cores; the small decoder's 3D convolution as 2D ones on Apple. |
| D17 | **mesh.local is an extra name**, announced by `meshkiln-name`; the computer keeps its own. A name already taken on the network is not fought over. The IPv6 address is announced although the server listens on IPv4 only: a Mac otherwise waits 5 s for it, and turns to IPv4 at once when it gets one. |
| D18 | **Full speed stays within the maker's limits**: the performance setting, and 54 W on a Ryzen AI 9 300, AMD's maximum. What root runs is root's own copy. GPU memory is a limit: all but 5 GB (asked for), never lowered, set for the next restart. A limit in the kernel's start line would win over ours, so it is left and named. Four models at once only from 25 GB on. |
| D19 | **Changing the type is allowed from any computer that may change settings**, though `engine.models` stays "local": `POST /api/weights` takes a type, never a path, and only finds `models-TYPE` or `models` beside the folder in use, with the needed files at their published sizes. |
| D20 | **Other AI models are extras beside TRELLIS.2, which stays the default.** Only ones the engine already runs and whose license allows use here: Direct3D-V3 and Pixal3D (weights MIT; Direct3D-V3's picture reader is DINOv3, Meta's license). Stored once in `models-extra`, hard links in each type's folder. `--only`, `--no-weights` and `--no-extras` leave them out. Requests they cannot serve are refused in words before they wait in line. |
| D21 | **Pictures from words run in stable-diffusion.cpp, another child process** (MIT, GGML, a submodule left unmodified), not in Python. Four models, all downloaded, one on at a time for the whole server: Qwen-Image 2.1 Turbo by default (chosen after E18; asked for: "the most faithful, but give the option to change"), the full Qwen-Image 2.1, FLUX.3 klein, FLUX.2 klein. Qwen-Image and FLUX.3 are not for commercial use, which fits this home server; the installer says so, and `--no-pictures` leaves them out. MeshKiln adds no filter to words or pictures and ships the makers' own models only. |
| D22 | **"Online" means tried.** The model in use stays in memory between pictures (`draw.keep`, `src/Keeper.cpp`) and leaves for each 3D model, since both do not fit; choosing another loads it and draws a small test, and the panel shows each step as it happens. |
| D23 | **A picture and a 3D model never share the graphics chip.** A picture goes before the waiting 3D models, after those being made. |
| D24 | **Cutting is a program of its own, after the model is finished** (`splitter/`, C++17, Manifold as a submodule). The parts come from colours the picture model paints on four views, together with the shape; without it, from the shape alone. Joints are loose pins with a snapping ridge, not pegs on a piece: both sides stay flat for printing, and a broken pin costs nothing. Every piece must slide out in a straight line; one that cannot stays joined, and one too thin for a pin is glued. A failed cut never costs the model. Off by default. |
| D25 | **What is sent is chosen at once**, and the finished model replaces it only if nobody has looked at something else meanwhile. A request's picture is given to its sender and the settings holder only. |
| D26 | **The cuts follow a fixed legend of parts**: head, upper body, legs, cape or tail or hair, things held, stand; arms apart with "Many". Asked for "every separate part", the picture model colours knee pads and belts too, and the cuts then chop limbs. Drawing each part as its own picture was considered instead: see E23. |
| D27 | **A pin clicks by bending, not by force**: two prongs per end, a gentle slope in, a steep side out. The room is the printer's own, so a test block with five gaps comes with every cut model. |
| D28 | **The cut-out is our own step before the engine**, since the engine skips its own for any picture with clear pixels and keeps side figures. |
| D29 | **The chip's memory is counted as a total**, what the BIOS set aside plus what it borrows, since that is what a model sees. `--memory` shows or changes only that. By itself the installer never lowers it; a number asked for may be lower, may leave Linux 3 GB instead of 5, and is moved out of GRUB's settings so that there is one place. A card with its own memory borrows nothing. Two models at once, not four, if Linux has less than 24 GB. |
| D30 | **A piece too thin for a hole carries the pin itself.** Loose pins come first, since they print lying down, which is the strong way. A stud grows on the smaller piece, which is then laid with it up or sideways. Studs under 2.1 mm are not made: they would hold nothing. |

## 1. Requirements

| # | Requirement | State |
|---|---|---|
| R1 | Picture to STL locally | done, E1 |
| R2 | Page with parameters, newest model and finished models | done, E4 |
| R3 | `CONVERTED` in the running directory, or set by INI | done |
| R4 | Shared queue with position and expected time | done, E2 |
| R5 | Every parameter managed graphically, in sections, with an explanation | done, E4 |
| R9 | Pictures from words and from other pictures, models switched with one click | done, E18 |
| R10 | Models in pieces to print and paint apart | works on file, E20, E22; not printed yet: P12 |
| R7 | Several requests at once, number set by INI | done, E2, E6 |
| R8 | Links to the model files and an explanation of the types | done, E4 |
| R6 | Runs on a Linux server for the network | built and run on Ubuntu with an AMD chip, E9, E10; the services there: P1 |

## 2. Parts

| Where | Holds |
|---|---|
| `src/Params.cpp` | every parameter |
| `src/Web.cpp`, `src/main.cpp` | requests and rights; start-up |
| `src/Queue.cpp` | the line, the child processes, progress and time estimates |
| `src/Draw.cpp` | pictures from words: models, their line, the switch and its test |
| `src/Keeper.cpp` | the picture model that stays in memory |
| `splitter/` | the program that cuts a model into pieces |
| `src/Weights.cpp` | the AI model's files, types and links |
| `src/Library.cpp`, `src/Mesh.cpp` | finished models; STL, GLB, size, base, checks, thumbnails |
| `engine/` | the finishing program: closing, solid remesh, simplifying |
| `web/` | the page and the WebGL viewer, compiled into the program |
| `tests/` | checks, and `fake-engine.sh`, a stand-in for the engine |
| `install_linux.sh`, `deploy/`, `tools/get-models.sh` | Linux installer; its service and guide; weights |
| `external/` | trellis.cpp, stable-diffusion.cpp, Manifold and INIx |

## 3. Evidence

E1 to E8 on macOS, Apple M2, 16 GB; all 2026-12-24.

| # | What | How |
|---|---|---|
| E1 | Real picture to STL | the engine's own test picture, 512, 12 steps, no color: 937 s, 5.6 GB at most |
| E2 | Queue: turns, limits, cancel, restart, color path, failures | `test_queue`, 61 checks, stand-in engine |
| E3 | Solid: 67.9 cm3 instead of 9.9 at 100 mm, one piece, no open or bad edges, filled cross-sections | measured on the E1 model; `test_mesh`, 31 checks for the file and mesh code |
| E4 | Page and settings | by hand, stand-in engine: 1440, 1200 and 375 px, light and dark |
| E5 | Whole path with color, sent through the page | the same picture, 512, 12 steps: 1257 s; STL in one piece, 188,258 triangles, no open or bad edges, 76.1 cm3 at 100 mm; colored GLB shown in the viewer |
| E6 | Three at the same time, two waiting, with expected times | page, by hand, stand-in engine |
| E7 | The installer: f16 on, all types, missing files, a broken download, shared files once, second run, uninstall, card detection | `test_install`, 48 checks on macOS with stand-ins for apt, systemd, git, make and curl |
| E8 | Speed on the M2, same picture and seed, with color | 1,083 s before; 779 s with the changes to the networks only. Since then the cut-out went from 166 to 15.7 s and the small decoder from 33.3 to 2.4 s, measured alone; the whole run was not repeated. One pass differs from the old engine by under 0.03% |
| E9 | Ubuntu 25.10, Ryzen AI 9 HX 370 with Radeon 890M, Vulkan, q4, 512, 12 steps, no color, same picture and seed | 229 s with the first version of the patch, 154 s now (cut-out 23 to 9.4 s, networks 155 to 123 s, simplifying 32 to 4.6 s). 8 steps: 120 s. q8, 12 steps: 163 s. With color, 12 steps: 198 s. All one piece, no open or bad edges. Seen side by side q4 looks as clean as q8, but it left out a small flame that q8 and f16 show (E12). One picture only. Four at the same time, 12 steps: all done after 561 s, the first after 517 s, using 6.2 GB together; one after another they would take about 616 s |
| E10 | Ubuntu 24.04 on GitHub, no graphics card | installer, build, all tests, one weight file, service and uninstall pass (before D17 and D18) |
| E11 | Two pictures at once through the page on the machine of E9, 8 steps | both finished after 216 s, one piece and closed, with thumbnails; `--update`'s check found all ten q4 files up to date |
| E12 | f16 on the machine of E9, same picture and seed, no color, 23 threads | 12 steps: 190 s; 8 steps: 145 s; 2.7 GB of graphics memory. One piece, closed. Shape almost as with q8, and as clean at 8 steps, though the flames differ. The installer keeps 12 steps for it |
| E13 | What limits a Ryzen 9 6900HX with Radeon 680M (32 GB LPDDR5-6400, 1 GB of it set aside for the chip), f16, 512 | One step of the rough form takes 63 s, on a chip that is 100% busy at 2.4 GHz, 35 W and under 50 degrees; 2 or 14 threads make no difference. 87% of the time is matrix products with the weights, at about 350 GFLOPS. Alone, the same products reach 2,080 with weights in the chip's own 1 GB and 274 in system memory, which it reads at 4.6 GB/s instead of 80. q4 and q8: 38 s for that step. Measured after the chip had been reset once by the driver (25 December, 00:35) |
| E14 | The same machine after a restart, with 16 GB now set aside in the BIOS (UMA frame buffer) and 15 GB left for Linux, same picture and seed | Rough form, f16: 14.8 s a step, was 63. The chip's own memory reads at 81 GB/s and system memory at 78, was 4.6. Both changed in one go, so this does not tell which one cured it; system memory being fast again points at the restart |
| E15 | Direct3D-V3 against TRELLIS.2, 512, f16, a doll cut from a photo-like picture, same finisher, on the machine of E14 | TRELLIS.2 5 min 41 s; Direct3D-V3 10 min 49 s on top of its shape. Direct3D-V3 shows buttons, buckle, folds and separate fingers that TRELLIS.2 leaves out; TRELLIS.2's face is smoother, Direct3D-V3 adds waves on the forehead and creases by the mouth. Its raw surface has 0 open edges and 1 piece (TRELLIS.2's: 53,750 and 1,597). With the closed surface kept, 200,000 faces leave facets, 500,000 hardly any; both 0 open edges, 1 piece |
| E16 | The same with a pen drawing of an armoured dragon (338x552), and Pixal3D | Seed 891524746: TRELLIS.2 made a flat plate, and Direct3D-V3 refined the plate. Seed 1: a full body from both, on a wide slab nobody drew. Direct3D-V3 has by far the most detail (eye, nostril, straps, scales), with visible voxel steps. Pixal3D: 6 min 22 s with finishing, one seed, right pose, no slab, sharp shapes, but ragged patches at the neck and a cape-like sheet by the tail. TRELLIS.2 5 min 26 s, Direct3D-V3 8 min 34 s more. None shows the emblem on the shield. All closed: 0 open edges |
| E17 | Direct3D-V3 at 1024 with the doll of E15, same coarse shape and seed | 36 min 41 s on top of TRELLIS.2's shape, against 10 min 49 s at 512. Skin smooth instead of streaked, separate strands of hair, seams, eyelets and lashes clean; one piece, no open edge, at 500,000 and 1,000,000 triangles. The engine's limit of 20,000 blocks was reached (19,739), so the doll was shrunk in the grid: less than the full 1024. |
| E18 | The pen drawing of E16 turned "into a grey resin statue", 832x1216, seed 7, on the machine of E14 (Vulkan) | FLUX.2 klein 1 min 56 s, 5.9 GB; Qwen-Image 2.1 Turbo 4 min 37 s; FLUX.3 klein 9 min 31 s, 7.2 GB; Qwen-Image 2.1 with 20 steps 19 min 48 s, 14.9 GB of the 16 set aside. All four keep pose, sword, tail and the emblem on the shield, with none of the noise reported for another built-in AMD chip. Turbo is nearest to the drawing; FLUX.2 leaves out pattern and scales; FLUX.3 adds the most texture, and a base nobody asked for; Qwen-Image softens scales and changed a boot. One picture, one seed. Turning Turbo on, by the server with the real files: 15 s, every step shown. |
| E19 | Drawing to picture to STL, all sent to the server's API: Turbo's picture of E18, then Direct3D-V3, 512, f16, seed 1, 500,000 triangles | 4 min 37 s and 13 min 41 s. One piece, watertight, no bad edges, 33 cm3 at 100 mm. Whole figure without the slab of E16, sword, tail and, for the first time, the emblem in relief. Best way found for a flat drawing: a grey statue first, then 3D. |
| E20 | Pieces, 100 mm models: the dragon of E19 (491,646 triangles) with a Turbo map at 6, 10 and 16, the doll of E17 at 10, two older models by shape alone | 6, 10 and 16 pieces as asked; doll: hair in one, face, scarf, jacket, bag, trousers, base. Pieces cut into each other by at most 0.43 mm3 while sliding out, seated pins by 0.000. 95 to 98% of the volume is in the pieces, the rest holes and room. 20 to 40 s for the cut, 2.5 to 5 min for the map. A second figure standing beside the first is cut on its own. Before shells inside shells were joined first, one model lost 18% of its volume. By shape alone long hair is cut in several pieces |
| E21 | Turbo kept by `sd-server` on the machine of E14 | 11.9 GB held, 13.1 at most with 512x512. 4 steps: first picture 29.9 s, second 22.9, nothing loaded again. A full 832x1216 picture took 188 s through the page, against 195 before: drawing takes nearly all of it, so staying in memory saves the 3 to 8 s of loading, more when Linux no longer has the files in its cache |
| E22 | A picture drawn from words, made into a model in pieces through the live page | Before `settleAlpha`: a wall as large as the picture behind a 43 mm figure. After: 36 x 35 x 100 mm, one body, watertight. 582 s in all: model 277, painting the parts 296, cutting 9. The subject step on six pictures (`--subject`): dog, knight and dragon whole; a sheet with a large doll and three small ones: only the large one kept. |
| E23 | The knight (190,772 triangles), the doll of E17 and the dragon of E19 with the legend of D26, `--verify on` | Knight: helmet, upper body with arms, legs, cape, shield, sword, stand; 5 of 7 pinned or the body itself, shield and sword glued (too thin for a pin at 100 mm). Doll: hair, face, jacket with arms, trousers, bag, stand, all pinned. Dragon knight of E19: head, upper body with arms, belt, legs, tail, shield, sword; only the sword glued. 95.7 % of the volume; pieces touch by at most 0.30 mm3 while sliding out. Seated pins press on nothing, and pulled 0.6 mm every clicking pin meets the neck of its hole. |
| E24 | A whole run live with all of it, from the picture of E22, beside a second model | 853 s: subject 40, model about 500 (two shared the chip), pieces 308. 7 whole parts: helmet, upper body, legs, cape, shield, sword, stand; 3 with pins, cape, shield and sword to be glued. |
| E25 | Each part drawn apart instead ("use the image generator to create image in a separate and coherent way"): one picture of the knight as a kit of five parts, then one model of it | The picture is coherent, but the arms are in another pose and nothing in it fits together. In 3D the parts run into each other, one body of 153 cm3, and the detail is gone, since five things share the resolution of one. Cutting the finished model stays (D26). |
| E26 | 25 GB on the machine of E14 (16 from the BIOS, 9 borrowed, `ttm.pages_limit=2359296`), after a restart | The driver reports 16384 and 9216 MB; the service, the page and the picture model came back by themselves. `--memory` there: now 25, automatic 25, most 27. Setting a number is tried with stand-ins only (`test_install`); no model has been timed at other amounts. |
| E27 | Pins built in: both knights, the doll and the dragon again, `--verify on` | At 100 mm every piece but the sword clicks (before: shield and sword of one, cape, shield and sword of the other glued, stands on plain pegs). No stud presses at rest, all hold when pulled, at most 0.23 mm3 touching on the way out besides the click itself. The swords, about 2 mm thick, stay glued, also with the knights at 150 mm. For the first knight, the doll and the dragon the colours were taken from their earlier cut. Not printed. |

## 4. Open

| # | Point |
|---|---|
| P1 | The mesh.local, power and GPU memory services have run with stand-ins only. GitHub's run tests the first two once pushed. Package names for openSUSE were not looked up. NVIDIA has not been tried. |
| P2 | Detail 1024 ran with Direct3D-V3 only (E17). 1024 with the other two, 1536, and several sides have not been run with the real engine; only their commands were checked. |
| P3 | Creases of a solid model are slightly rough when seen very close. A light smoothing after the remesh may help. |
| P4 | A base is a second piece overlapping the model, so "Pieces" says 2. Slicers join them; a real union would be cleaner. |
| P5 | No encryption and no accounts. For trusted networks only. |
| P6 | No automatic builds or releases yet. |
| P7 | Several models at once share one graphics card, the one in `engine.gpu`; so four at once make only about a tenth more per hour, and each waits longer (E9). Not measured with color or above 512. |
| P8 | The three types were compared on one picture only, f16 not with color, above 512 or several at once. The sizes in `src/Weights.cpp` are those published on 2026-12-24. |
| P9 | Direct3D-V3 and Pixal3D ran from the command line only, at 512 (E15, E16), Direct3D-V3 also at 1024 (E17); Direct3D-V3 also went through the server at 512 (E19), Pixal3D not yet. The shares of the progress bar for Direct3D-V3 are estimates. |
| P10 | Why the 680M read system memory at 5 GB/s before the restart (E13, E14). Suspected: the driver's reset of the chip on 25 December. Not proven. If steps become slow again, look for `GPU reset` in `journalctl -k` and restart. Open: whether 16 GB set aside is needed at all, or a smaller share would leave Linux more. |
| P12 | No piece has been printed yet: how firmly the pins snap, and whether 0.12 mm of room suits the printer, is not known. The snap test is there to find out. |
| P11 | The installer with the picture models ran with stand-ins only. On this computer the same `make painter` and downloads were run by hand. |
