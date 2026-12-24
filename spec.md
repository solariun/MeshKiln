# MeshKiln - specification (spec-driven development)

What this repository is, what was decided, what is proven and what is open. Updated with every
change. How it works inside: `docs/ARCHITECTURE.md`.

### Changelog

| Date | Change |
|---|---|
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

## 1. Requirements

| # | Requirement | State |
|---|---|---|
| R1 | Picture to STL locally | done, E1 |
| R2 | Page with parameters, newest model and finished models | done, E4 |
| R3 | `CONVERTED` in the running directory, or set by INI | done |
| R4 | Shared queue with position and expected time | done, E2 |
| R5 | Every parameter managed graphically, in sections, with an explanation | done, E4 |
| R7 | Several requests at once, number set by INI | done, E2, E6 |
| R8 | Links to the model files and an explanation of the types | done, E4 |
| R6 | Runs on a Linux server for the network | built and run on Ubuntu with an AMD chip, E9, E10; the services there: P1 |

## 2. Parts

| Where | Holds |
|---|---|
| `src/Params.cpp` | every parameter |
| `src/Web.cpp`, `src/main.cpp` | requests and rights; start-up |
| `src/Queue.cpp` | the line, the child processes, progress and time estimates |
| `src/Weights.cpp` | the AI model's files, types and links |
| `src/Library.cpp`, `src/Mesh.cpp` | finished models; STL, GLB, size, base, checks, thumbnails |
| `engine/` | the finishing program: closing, solid remesh, simplifying |
| `web/` | the page and the WebGL viewer, compiled into the program |
| `tests/` | checks, and `fake-engine.sh`, a stand-in for the engine |
| `install_linux.sh`, `deploy/`, `tools/get-models.sh` | Linux installer; its service and guide; weights |
| `external/` | trellis.cpp and INIx |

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

## 4. Open

| # | Point |
|---|---|
| P1 | The mesh.local, power and GPU memory services have run with stand-ins only. GitHub's run tests the first two once pushed. Package names for openSUSE were not looked up. NVIDIA has not been tried. |
| P2 | Detail 1024 and 1536, and several sides, have not been run with the real engine; only their commands were checked. |
| P3 | Creases of a solid model are slightly rough when seen very close. A light smoothing after the remesh may help. |
| P4 | A base is a second piece overlapping the model, so "Pieces" says 2. Slicers join them; a real union would be cleaner. |
| P5 | No encryption and no accounts. For trusted networks only. |
| P6 | No automatic builds or releases yet. |
| P7 | Several models at once share one graphics card, the one in `engine.gpu`; so four at once make only about a tenth more per hour, and each waits longer (E9). Not measured with color or above 512. |
| P8 | The three types were compared on one picture only, f16 not with color, above 512 or several at once. The sizes in `src/Weights.cpp` are those published on 2026-12-24. |
