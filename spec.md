# MeshKiln - specification (spec-driven development)

What this repository is, what was decided, what is proven and what is open. Updated with every
change. How it works inside: `docs/ARCHITECTURE.md`.

### Changelog

| Date | Change |
|---|---|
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
| D15 | **The Linux installer gets q4 and q8 and turns on q4**; a second run keeps a later choice. It builds as the normal user and uses root only for packages and the service. NVIDIA uses CUDA if its toolkit is there, else Vulkan. It never touches the firewall. The default elsewhere stays q8. |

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
| R6 | Runs on a Linux server for the network | installer written, tested with stand-ins (E7): P1 |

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

All on macOS, Apple M2, 16 GB, 2026-12-24.

| # | What | How |
|---|---|---|
| E1 | Real picture to STL | the engine's own test picture, 512, 12 steps, no color: 937 s, 5.6 GB at most |
| E2 | Queue: turns, limits, cancel, restart, color path, failures | `test_queue`, 61 checks, stand-in engine |
| E3 | Solid: 67.9 cm3 instead of 9.9 at 100 mm, one piece, no open or bad edges, filled cross-sections | measured on the E1 model; `test_mesh`, 31 checks for the file and mesh code |
| E4 | Page and settings | by hand, stand-in engine: 1440, 1200 and 375 px, light and dark |
| E5 | Whole path with color, sent through the page | the same picture, 512, 12 steps: 1257 s; STL in one piece, 188,258 triangles, no open or bad edges, 76.1 cm3 at 100 mm; colored GLB shown in the viewer |
| E6 | Three at the same time, two waiting, with expected times | page, by hand, stand-in engine |
| E7 | The installer: q4 on, both types, shared files once, second run, uninstall, card detection | `test_install`, 20 checks on macOS with stand-ins for apt, systemd, git, make and curl |

## 4. Open

| # | Point |
|---|---|
| P1 | Never built or run on Linux yet. `.github/workflows/linux.yml` does it on Ubuntu 24.04 once pushed, without a graphics card and without making a model. Package names for Ubuntu, Debian, Fedora and Arch were looked up, those for openSUSE were not. |
| P2 | Detail 1024 and 1536, and several sides, have not been run with the real engine; only their commands were checked. |
| P3 | Creases of a solid model are slightly rough when seen very close. A light smoothing after the remesh may help. |
| P4 | A base is a second piece overlapping the model, so "Pieces" says 2. Slicers join them; a real union would be cleaner. |
| P5 | No encryption and no accounts. For trusted networks only. |
| P6 | No automatic builds or releases yet. |
| P7 | Several models at once have only run with the stand-in engine. Real speed and memory use are not measured, and all of them use the one card set in `engine.gpu`. |
| P8 | Only q8 weights have been run. What is said of q4 and f16 follows from their size and precision, not from a comparison. The sizes in `src/Weights.cpp` are those published on 2026-12-24. |
