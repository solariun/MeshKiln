# MeshKiln

Turns a picture into a solid, printable STL on your own machine. Nothing is sent anywhere. One
C++11 program serves the page, the API, a shared queue and a graphical settings editor; the
networks run in a GGML engine (the llama.cpp family) on Metal, CUDA, Vulkan or ROCm.

- **Left**: the picture (up to four sides) and every parameter of the model, surface and print.
- **Middle**: the newest model in 3D, with solid, triangle and overhang views, size and weight.
- **Right**: the finished models, plain STL files in `CONVERTED/`. Your own STLs can be added.
- **Queue**: anyone on the network can send requests, follow the line and see when theirs is due.
- **AI model**: one click changes the type; which types of weights there are, what each is for, links to every file, and what is
  installed.
- **Settings**: 61 parameters in panels, each with its own graphical control beside an explanation
  of what it does. Backed by a plain `meshkiln.ini`, with review before saving and earlier versions.

Picking the project up again, or starting a new session on it? Read [spec.md](spec.md), then
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). [docs/API.md](docs/API.md) has every request.

## Start on a Mac

Needs Xcode's command line tools, CMake (`brew install cmake`) and about 12 GB of free disk.

```bash
make engine all models
```

```bash
make run
```

Open http://localhost:8080/. The first command takes a while: it builds the engine and downloads
9.4 GB of weights, checking each file.

## Install on Linux

On Ubuntu 24.04 or Debian 12 and later, Fedora, Arch or openSUSE, with about 40 GB of free disk:

```bash
git clone --recursive https://github.com/solariun/MeshKiln && cd MeshKiln && ./install_linux.sh
```

It installs what is needed, builds for your graphics card, downloads the q4, q8 and f16 weights, turns
on **f16**, the most exact, tunes the machine for speed, and starts a service that everyone on your network can open
at **http://mesh.local:8080** (`--port 80` makes it just http://mesh.local/). Later, `./install_linux.sh --update` gets the newest code and weights,
and `--force` goes back to the default settings. Switch types with one click on the AI model page, or with `--use q4`. Running it
again downloads any weight file that is missing. Options, uninstalling and trouble:
[deploy/README.md](deploy/README.md).

## Good pictures

One subject, whole, on a plain background, seen slightly from the front. Hidden sides are guessed;
"More sides" lets you add right, back and left pictures. Thin parts print better after "Change size
or base", which needs no new run.

## What to expect

At detail 512 with 12 steps, one picture took 2 minutes 34 seconds on a Ryzen AI 9 HX 370 with its
built-in graphics and q4 weights, 3 minutes 18 with color, and 2 minutes with 8 steps. With f16, the installer's choice,
it took 3 minutes 10. An M2 with
16 GB takes roughly 10 minutes. Several at a time share the graphics chip: four together took 9 minutes. Detail 1024 and 1536 are meant for a strong graphics card. An STL
has no color; with Color on, a colored GLB is kept beside it.

## Settings

`meshkiln.ini` is made on the first start, with every parameter explained. Change it on the page or
by hand; the page notices. The most asked for:

| Setting | Default |
|---|---|
| `[folders] converted` | `CONVERTED`, relative to where the server was started |
| `[queue] concurrent` | 1: how many models are made at the same time, up to 8. Each needs about 6 GB at detail 512 |
| `[server] port` | 8080, or the variable `MESHKILN_PORT` |
| `[server] host` | who can reach it: this computer or the network. Also `MESHKILN_HOST` |
| `[access] password` | none: anyone who can open the page may change most settings |

`bin/meshkiln -c OTHER.ini` uses another file. `bin/meshkiln --check` lists problems and stops;
`--get KEY` and `--set KEY=VALUE` read and change the file from a script.

There is no encryption and there are no accounts. Keep it on a network you trust.

## Make

| Command | Does |
|---|---|
| `make` | the server |
| `make engine` | the engine and the finishing program; `ENGINE_FLAGS=-DGGML_CUDA=ON` on Linux |
| `make models WEIGHTS=q8` | weights; `q4` is smaller, `f16` larger; see the AI model page |
| `make test` | 150 checks, with a stand-in engine |

Submodules update by themselves; `UPDATE=0` leaves them alone.

## Made with

- [trellis.cpp](https://github.com/pwilkin/trellis.cpp) (MIT) running Microsoft's
  [TRELLIS.2-4B](https://huggingface.co/microsoft/TRELLIS.2-4B) (MIT), from the
  [GGUF weights](https://huggingface.co/ilintar/trellis2-gguf).
- The weights include DINOv3 (Meta) and BiRefNet, which have their own terms. Read DINOv3's before
  using results commercially.
- [INIx](external/INIx), the INI library and editor made for this project, in its own repository.

MIT, see [LICENSE](LICENSE).
