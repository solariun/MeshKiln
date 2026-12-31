# MeshKiln

Turns a picture into a solid, printable STL on your own machine. Nothing is sent anywhere. One
C++11 program serves the page, the API, a shared queue and a graphical settings editor; the
networks run in a GGML engine (the llama.cpp family) on Metal, CUDA, Vulkan or ROCm.

- **Left**: a picture, how fine it is made (Detail, 1K to 16K), its size and sharpness, and one button. The picture
  becomes a statue first, grey or in color; you say "Looks good" or "Try again", and only then the 3D model is made.
  Everything else is under Advanced: more sides, who makes the model, pieces, and every parameter.
- **Top right**: how full the graphics chip and the memory are. With the mouse over it, or a tap, it shows who holds what: each picture model, each 3D model being made, other programs, what is free, and "Reserved for work": what the pictures and 3D models allowed at the same time would take, measured from the models made, with a warning when it does not fit. On Linux; the chip's part needs an AMD chip.
- **What does not fit cannot be chosen**: on Linux with an AMD chip the server knows the chip's memory and the computer's. Detail choices and the picture precision that do not fit this machine are greyed, with the reason beside them, and open again when color, the AI model or the settings change. However many models "at the same time" allows, no more are started than fit. A machine with 32 GB of memory holds the picture model and 3D models together: `./install_linux.sh` gives the chip 25 GB there, `--gpu-memory 27` gives it 27.
- **Pieces**: a page of its own for an STL from anywhere. Drop it, set the height, and it comes apart into pieces with pins, to print and paint one by one.
- **Images**: a page of its own for drawing pictures only, from words, from up to four pictures, or both.
- **Middle**: what you chose, in 3D, with solid, triangle, overhang and pieces views, size, weight and settings, and the original picture in the corner to compare with (click it to see it large); or, while
  it is made, its gauge and time, with Stop and Delete.
- **Right**: what is on its way, your pictures, and the finished models, plain STL files in `CONVERTED/`. Your own
  STLs can be added. Drag the edges of both panels to make them wider; the slider sets the size of the cards.
- **Solid inside**: the model is filled, not a shell, also where the engine's skin is open: an arm or a body cut off at the
  edge of the picture gets a lid. A cup stays a cup.
- **Virtual supports**: the overhang view paints every steep underside red and draws an arrow from it down to the bed (blue) or to the
  part of the model it would stand on (orange). Only for looking at; they are not in the STL.
- **Pieces to print and paint apart**: a model can be cut where its parts end (head, clothes, shield, tail), each laid
  flat for printing, with pins that click in and hold them. Made with the model, or later from a finished one.
- **Pictures from words**: describe a picture, or say what to change in up to four of yours, and use the
  result for 3D. The picture model stays in memory while no 3D model is made, and beside them where the
  graphics chip has 22 GB or more: a 3D model that does not fit beside it is made without it, and it comes back afterwards. It is stored at standard precision; full precision, which draws cleaner faces and needs a graphics chip with 48 GB or more, comes with `./install_linux.sh --full-pictures`. Several pictures can be drawn
  at the same time, as many as fit in the chip's memory with a copy of the model each. Four to switch
  between with one click on the AI models page, while a panel shows the new one loading.
- **Queue**: anyone on the network can send requests, follow the line and see when theirs is due.
- **Three ways to make a model**, picked by one click: Everyday (TRELLIS.2), Look-alike (Pixal3D, closer to
  the picture) and Sharpest (Direct3D-V3, finer surface, slowest).
- **Look-alike builds from several pictures too**: front and back, or all four sides, drawn by "Back" and "All sides" or given under "More sides". It follows the drawn sides more closely than Everyday and was faster in every comparison here. It uses Pixal3D's own networks for several pictures, which the installer downloads from their makers and writes as the engine reads them (11 GB more); without them, or with an engine built without `engine/views.patch`, Look-alike takes the front picture as before.
- **Look-alike stands straight**: it builds a model through the camera that took the picture, and is now told that camera's lens ("Lens of the picture" under Advanced, 20°, right for the statues drawn here; a phone photo from close by is 50 to 70). Before, every picture counted as a close-up, and models leaned back with a slanted underside. A model that still leans is turned until what it stands on lies level; "Stand upright" under Advanced switches that off, and an added STL is left as it came.
- **Sharpness**: one gauge from smooth to sharp, before or after a model is made. After, it takes seconds under the model ("Sharpness and size"), and **Save as new** keeps the first one too; that is open to everyone, also where only the owner may change or delete models. **Duplicate** copies a model as it is.
- **A bin on every model** in the list, top right, deletes it after one question; it moves to the `.trash` folder. Pictures and statues in the list have the same bin; they are deleted for good, and the 3D models made from them stay. What is still on the way has a stop sign and a bin in the same corner. Where "Anyone may delete and rename models" is off, the bin offers to switch it on, for everyone, and says so; with a settings password it leads to the Settings page first.
- **AI models page**: the same choice, and who draws the pictures. Sizes, downloads, files and licenses are
  under Advanced.
- **Settings**: 82 parameters in panels, each with its own graphical control beside an explanation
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

On Ubuntu 24.04 or Debian 12 and later, Fedora, Arch or openSUSE, with about 125 GB of free disk (80 with `--no-pictures`, 40 with `--no-extras` too; 37 more with `--full-pictures`, for the picture models at full precision):

```bash
git clone --recursive https://github.com/solariun/MeshKiln && cd MeshKiln && ./install_linux.sh
```

It installs what is needed, builds for your graphics card, downloads the q4, q8 and f16 weights, the two other AI models (one of them also for several pictures) and the four that draw pictures, turns
on **f16**, the most exact, tunes the machine for speed, and starts a service that everyone on your network can open
at **http://mesh.local:8080** (`--port 80` makes it just http://mesh.local/). Later, `./install_linux.sh --update` gets the newest code and weights,
and `--force` goes back to the default settings. Switch types under Advanced on the AI models page, or with `--use q4`. Running it
again downloads any weight file that is missing. `--uninstall` removes the service and leaves every file; `--uninstall-all` also deletes the
downloaded AI models, after asking, and keeps your settings, finished models and pictures. Options and trouble:
[deploy/README.md](deploy/README.md).

## Good pictures

One subject, whole, on a plain background, seen slightly from the front. Hidden sides are guessed;
"More sides" lets you add right, back and left pictures. Thin parts print better after "Change size
or base", which needs no new run.

A photo or a flat drawing is drawn as a grey statue first, which makes a much better model. Look at the face, the
hands and the number of legs before you say "Looks good"; "Try again" draws it anew, with what you want changed.
With "Make a colored copy" on, the statue is painted in the colors of your picture instead, so that the copy has colors.

**Detail** is one choice of five. Each sets three things that stay settings of their own under Advanced, and every
gauge and number there follows it:

| Detail | Grid of the surface | Triangles | Color image |
|---|---|---|---|
| 1K | 512 | 100,000 | 1K |
| 2K | 512 | 200,000 | 2K |
| 4K | 1024 | 500,000 | 4K |
| 8K | 1024 | 1,000,000 | 8K |
| 16K | 1536 | 2,000,000 | 8K, the largest the engine makes |

The grid decides the time: 512 takes a few minutes, 1024 several times as long, and 1536 has not been run here yet.
"Triangles (details)" is a gauge from 100,000 to 2,000,000; an STL of 2,000,000 is a file of 100 MB.
A statue that was already made 3D keeps "Make it 3D again", which uses it as it is. "Use for new 3D" reuses only the picture: it
goes to the Create page, the statue is put away, and you choose the settings for it anew, other sides and a base included.

**Draw as a statue first**, under the picture, is one choice: **None** makes the 3D model straight from your picture, **As is** draws
it as a statue first, **Back** also draws the back, **All sides** right, back and left. You see them all before the
3D starts. They are made up, and each one takes as long as the front. With two people close together choose Back.
A back is asked for as the sculpture seen from behind: left and right swapped, who stood in front now behind the
others, no writing that faces the front. If the picture model gives the front once more instead, the server sees it,
draws that side one more time, and if it is the front again it says so and hands over nothing wrong: choose As is then.
A pile of figures that hide each other is hard to turn around: the made-up back is often wrong there, and As is does better.
A statue that runs out of its picture (a shoulder or a branch cut at the edge) would become a model with a side sliced off:
the server sees it and draws the statue once more, a little smaller and whole, and keeps the one of the two that touches the edge
less, unless the second left figures out.
**Make a colored copy** is the switch right below it: a colored GLB beside the STL, and a painted statue instead of a grey one.
**Stand on a base** puts a flat round base under the statue.
"Skip the statue" uses the picture as it is, for example when it already shows a statue.

One picture may hold several views of the same thing, side by side: front, side, back. The page finds them, names them
and uses all of them. Look at the names; "Change" puts a wrong one right.

## Pieces to paint apart

Under "Print and paint in pieces" choose Few (up to 6), Normal (10) or Many (16, the arms apart too). When the model
is done, the picture model marks its parts from four sides, as a model kit would have them (head, upper body, legs, cape
or tail, what is held, stand), and the cuts follow, which takes about 5 minutes more on a built-in AMD chip; turn "Find
the parts by colour" off, under Joints, to go by shape alone in seconds. "Download pieces" gives a ZIP: the pieces,
numbered in the order they go together, the pins, one more of each size than needed, and a list of what goes where.
What the map shows in a colour of its own is a piece of its own however thin: a spear, a horn, a staff. With "Few" the
smallest of them go back into what they touch; "Normal" and "Many" keep more of them apart.

**You say what the pieces are.** On the Pieces page and under "Cut into pieces" on a model, "The pieces" lists them, one
colour each, in plain words: change a line ("the long spear held in the hand"), take one out, or add one ("the spears on
the back"). "Show me the parts first" has the picture model paint the model in those colours, which takes a few minutes;
you see it from four sides beside the list and choose "Cut it like this", "Change the pieces" or "Paint it again". The
cut then takes seconds, because it follows the picture you saw. "Cut at once" skips the look. Up to seven pieces can be
named; the server needs a picture model for this. Painting again keeps the earlier pictures, the last four: they show
below the list, and a click picks the one the cut follows. A long thin thing held in a hand, such as a spear, stays one
piece: the hand gets a hole and the spear slides through it.

Each pin has two prongs with a bulge at both ends: they close on the way in and open in a chamber inside the hole, which
holds the piece. A piece too thin for a hole, such as a shield,
a cape or a stand, has its pins built in, and they click into the thicker piece. The Pieces view opens a little apart and
shows them all, the loose ones in white. What is too thin even for that, such as a sword of 2 mm, says "glue it on". **Print the snap test first**: five holes with 0.05, 0.10, 0.15, 0.20 and 0.28 mm of
room, marked with 1 to 5 dots, and two pins. Put the tightest that clicks and holds into "Room in the joints" and press
"Cut it again". How firmly they hold depends on printer and material, and has not been tried yet.

## What to expect

At detail 512 with 12 steps, one picture took 2 minutes 34 seconds on a Ryzen AI 9 HX 370 with its
built-in graphics and q4 weights, 3 minutes 18 with color, and 2 minutes with 8 steps. With f16, the installer's choice,
it took 3 minutes 10. An M2 with
16 GB takes roughly 10 minutes. Several at a time share the graphics chip: four together took 9 minutes. Detail 1024 and 1536 are meant for a strong graphics card. An STL
has no color; with Color on, a colored GLB is kept beside it, and the statue is then drawn in color. More views take longer: four at
Detail 1024 about an hour.

## Settings

`meshkiln.ini` is made on the first start, with every parameter explained. Change it on the page or
by hand; the page notices. The most asked for:

| Setting | Default |
|---|---|
| `[folders] converted` | `CONVERTED`, relative to where the server was started |
| `[queue] concurrent` | 1: how many models are made at the same time, up to 8. Each needs about 6 GB at detail 512 |
| `[queue] overlap` | on: the next model starts while the processor finishes the last one |
| `[draw] concurrent` | 1: pictures drawn at the same time, up to 4; each further one loads the picture model into memory once more |
| `[shape] rough_steps` | 6: steps for the rough form, which settles sooner than the detail; 0 gives it as many as `steps` |
| `[image] turns` | on: with all four views, front and back guide one step and the two sides the next |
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
| `make painter` | the program that draws pictures; `PAINTER_FLAGS=-DSD_VULKAN=ON` or `-DSD_CUDA=ON` on Linux |
| `make splitter` | the program that cuts a model into pieces |
| `make models WEIGHTS=q8` | weights; `q4` is smaller, `f16` larger; see Advanced on the AI models page |
| `make test` | 392 checks, with a stand-in engine |

Submodules update by themselves; `UPDATE=0` leaves them alone.

## Made with

- [trellis.cpp](https://github.com/pwilkin/trellis.cpp) (MIT) running Microsoft's
  [TRELLIS.2-4B](https://huggingface.co/microsoft/TRELLIS.2-4B) (MIT), from the
  [GGUF weights](https://huggingface.co/ilintar/trellis2-gguf).
- [Direct3D-V3](https://huggingface.co/wushuang98/Direct3D-V3-1.1) and
  [Pixal3D](https://huggingface.co/TencentARC/Pixal3D) (both MIT), optional.
- [stable-diffusion.cpp](https://github.com/leejet/stable-diffusion.cpp) (MIT) running
  [Qwen-Image 2.1 Turbo](https://huggingface.co/Qwen/Qwen-Image-2.1-Turbo) (the default), the full
  [Qwen-Image 2.1](https://huggingface.co/Qwen/Qwen-Image-2.1),
  [FLUX.2 klein 4B](https://huggingface.co/black-forest-labs/FLUX.2-klein-4B) (Apache 2.0) and
  [FLUX.3 klein](https://huggingface.co/black-forest-labs/flux-3-image-klein). **Qwen-Image and FLUX.3 have
  licences of their own that are not for commercial use; read them first.** `--no-pictures` leaves all of them out.
  At full precision the files are [unsloth's](https://huggingface.co/unsloth/Qwen-Image-2.1-Turbo-GGUF) and the larger
  [Qwen3-VL 8B](https://huggingface.co/Qwen/Qwen3-VL-8B-Instruct-GGUF) reads the words and pictures.
- [Manifold](https://github.com/elalish/manifold) (Apache 2.0), which does the cutting.
- The weights include DINOv3 (Meta) and BiRefNet, which have their own terms. Read DINOv3's before
  using results commercially.
- [INIx](external/INIx), the INI library and editor made for this project, in its own repository.

MIT, see [LICENSE](LICENSE).
