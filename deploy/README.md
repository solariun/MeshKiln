# On a Linux server, for the whole network

```bash
./install_linux.sh
```

Run it as your normal user, in a clone of this repository. It shows what it will do and asks
first; `sudo` is used for packages, services and system settings only. Running it again continues
where a download stopped and keeps your settings. `./install_linux.sh --update` gets the newest
version and any weights that changed.

| Option | |
|---|---|
| `--use q4`, `--use q8` | turn on another type than f16; all are downloaded anyway. `q16` also means f16 |
| `--update` | newest code, rebuilt, and every weight file compared with what is published now |
| `--force` | back to the default settings, also the password; the old file stays as `meshkiln.ini.DATE` |
| `--together 4` | models made at the same time, 1 to 8 |
| `--name mesh`, `--no-name` | the name on the network, or none |
| `--gpu-memory 25` | GB a built-in AMD chip may use in all, with what the BIOS set aside, instead of all but 5; 0 leaves it alone |
| `--memory`, `--memory 27`, `--memory auto` | only the chip's memory, nothing else: show it, try another number, go back |
| `--no-power` | leave the processor's speed and power settings alone |
| `--only q4` | download one type only, and no other AI models |
| `--no-extras` | leave out Direct3D-V3 and Pixal3D, 34 GB |
| `--no-pictures` | leave out drawing pictures from words: its program and four models, 42 GB |
| `--full-pictures`, `--standard-pictures` | Qwen-Image and its Turbo at full precision too, 37 GB more, and turned on: cleaner faces, about 18 GB in memory instead of 12. By itself where the graphics chip has 48 GB or more; the second leaves it out there |
| `--backend cuda`, `vulkan`, `cpu` | instead of what was found |
| `--port 80`, `--this-computer` | another port; not open to the network. With 80 the address is just http://mesh.local/ |
| `--no-service`, `--no-weights`, `--no-packages` | leave that part out |
| `--uninstall` | removes the services, what the firewall was told to let in and the GPU setting; the program, your settings, the AI models and finished models stay. Run twice, it finds nothing to do |
| `--uninstall-all` | that, and deletes the downloaded AI models: `models-q4`, `models-q8`, `models-f16`, `models-extra` and `models-image`. It names them with their size and asks first (`--yes` does not ask). Your settings, finished models, pictures and the built program stay; running the installer again downloads the models again |

## What it does

1. Packages: compiler, CMake, git, curl, and for Vulkan its headers, `glslc` and Mesa's drivers.
   Your graphics driver itself is up to you.
2. Builds the server, then the engine for CUDA (NVIDIA card and CUDA toolkit found), Vulkan (any
   other card, also NVIDIA) or, with a warning, the processor, and the program that cuts models into pieces.
3. Downloads q4, q8 and f16 to `models-q4`, `models-q8` and `models-f16`, checked against their
   checksums. Files that are the same in all are stored once: 31 GB in all. Every run downloads what
   is missing; `--update` also replaces what was published anew.
   Direct3D-V3 (Detail 512, 1024 and 1536) and Pixal3D go to `models-extra`, 34 GB more, and are
   linked into each type's folder. Of that, 11 GB let Pixal3D build from several pictures: its makers publish
   those four networks as safetensors only, so each is downloaded (5.5 GB), written as the engine reads it by
   `bin/meshkiln --weights`, and deleted; `NAME.gguf.from` keeps its checksum for `--update`. The four picture models go to `models-image`, 42 GB, and their
   program is built like the engine. Where the graphics chip has 48 GB or more, Qwen-Image and its Turbo
   are also stored at full precision, 37 GB more.
4. Sets `[engine] models = models-f16` unless you chose a type before, and on a new installation
   `[server] host = 0.0.0.0`, the threads of all processor cores but one, 8 steps if q4 was asked for, and four models at once where a built-in AMD chip may use 25 GB or more (two if Linux itself has less than 24 GB). Where the chip has 48 GB or more, pictures are drawn at full precision and the picture model stays in memory while 3D models are made (`[draw] precision = full`, `beside = on`); a choice made later on the page stays.
5. Fills in `deploy/meshkiln.service`, starts it, and waits for the page to answer. For a port below
   1024, such as 80, the service gets that one right (`CAP_NET_BIND_SERVICE`); it never runs as root.
   Changing the port to such a number later? Run the installer with `--port`, not only the page.
6. `meshkiln-name` announces **http://mesh.local:8080** through avahi (`deploy/name.sh`) and follows
   a changed address. It announces the IPv6 one too, or a Mac waits 5 seconds each time. The computer's own name stays.
7. `meshkiln-power` keeps the processor on its performance setting, and a Ryzen AI 9 300 at 54 W,
   the most AMD specifies (`deploy/power.sh`, once a minute, because the firmware resets it). That
   costs some electricity at rest. The power limit needs RyzenAdj, which is built here if missing.
   The graphics chip needs nothing: it goes to its full clock by itself.
8. A built-in AMD chip may use only about half of the memory by itself.
   `/etc/modprobe.d/meshkiln-gpu.conf` raises that to all but 5 GB, kept for Linux and the server, **from the next restart**. It is a limit, not a
   reservation: unused memory stays free for everything else. A higher one is
   not lowered by itself, and one set in the kernel's start line (`ttm.pages_limit`) is left as it is.

## Trying another amount of memory for the graphics chip

```bash
./install_linux.sh --memory
```

shows what the chip has, the automatic amount and the most. `--memory 27` sets another, `--memory auto` goes back;
each asks first, changes nothing else and needs a restart. The number is the total: what the BIOS set aside plus what is
borrowed from Linux. Linux keeps at least 3 GB; with less than 5 there is a warning. A number set this
way stays on later runs of the installer. If the limit was in GRUB's settings, where it would win, it is taken out of
there, and the old file is kept as `/etc/default/grub.before-meshkiln`.

The number of threads is worked out on the first run, with `--force`, and whenever it is 0. Your own stays:
`bin/meshkiln --set engine.threads=N`; 0 and another run of the installer make it automatic again.

By hand, the same without the script: `make engine ENGINE_FLAGS=-DGGML_VULKAN=ON`, `make all`,
`sh tools/get-models.sh f16 models-f16`, `bin/meshkiln --set engine.models=models-f16`, `make run`.

## Who may do what

Everybody who can reach the page may add requests and change most settings, as asked for. There
is no encryption, so keep it off the internet. To keep the settings to yourself, set a password
under Settings, Access. Program paths, folders, the address and the port change only from the
server itself, or by editing `meshkiln.ini`; a changed file is read again without a restart, except
for the address and port. If the firewall `ufw` is on, the installer lets the port in from local
addresses only; for `firewalld` it prints the command.

A name other than an IP address, a plain host name, or one ending in `.local`, `.lan` or `.home`
must be listed under Settings, Access, Extra host names. That check stops web pages elsewhere from
using a visitor's browser to reach this server.

## Trouble

- `sudo journalctl -u meshkiln` shows the server; each request's engine log is on the Queue page.
- `bin/meshkiln --check` names wrong settings, missing programs and missing weights.
- "Not enough memory is the usual cause": use Detail 512, lower "Models at the same time", and
  stay on q4.
- `glslc` not found: Ubuntu has it from 24.04, Debian from 12. On older ones install the Vulkan SDK
  from vulkan.lunarg.com and add `--no-packages`.
