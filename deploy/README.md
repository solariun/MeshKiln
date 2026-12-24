# On a Linux server, for the whole network

```bash
./install_linux.sh
```

Run it as your normal user, in a clone of this repository. It shows what it will do and asks
first; `sudo` is used only for packages and the service. Running it again after `git pull`
updates, or continues where a download stopped, and keeps your settings.

Not yet run on a real Linux machine with a graphics card (spec.md, P1).

| Option | |
|---|---|
| `--use q8` | turn on q8 instead of q4; both are downloaded anyway |
| `--only q4` | download one type only |
| `--backend cuda`, `vulkan`, `cpu` | instead of what was found |
| `--port 8090`, `--this-computer` | another port; not open to the network |
| `--no-service`, `--no-weights`, `--no-packages` | leave that part out |
| `--uninstall` | removes the service; files and models stay |

## What it does

1. Packages: compiler, CMake, git, curl, and for Vulkan its headers, `glslc` and Mesa's drivers.
   Your graphics driver itself is up to you.
2. Builds the server, then the engine for CUDA (NVIDIA card and CUDA toolkit found), Vulkan (any
   other card, also NVIDIA) or, with a warning, the processor.
3. Downloads q4 to `models-q4` and q8 to `models-q8`, checked against their checksums. Files that
   are the same in both are stored once: 15.5 GB in all.
4. Sets `[engine] models = models-q4`, and on a new installation `[server] host = 0.0.0.0`.
5. Fills in `deploy/meshkiln.service`, starts it, and waits for the page to answer.

By hand, the same without the script: `make engine ENGINE_FLAGS=-DGGML_VULKAN=ON`, `make all`,
`sh tools/get-models.sh q4 models-q4`, `bin/meshkiln --set engine.models=models-q4`, `make run`.

## Who may do what

Everybody who can reach the page may add requests and change most settings, as asked for. There
is no encryption, so keep it off the internet. To keep the settings to yourself, set a password
under Settings, Access. Program paths, folders, the address and the port change only from the
server itself, or by editing `meshkiln.ini`; a changed file is read again without a restart, except
for the address and port. The installer leaves the firewall alone: if one is on, let the port in
from your own network only.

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
