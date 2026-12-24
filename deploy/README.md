# On a Linux server, for the whole network

Not tried on Linux yet (spec.md, P1). The steps below come from the engine's and systemd's
documentation; correct them here when you have run them.

1. Tools. NVIDIA needs the CUDA toolkit, AMD and Intel can use Vulkan.

   ```bash
   sudo apt install build-essential cmake git curl libvulkan-dev glslc
   ```

2. Get it, with its submodules. INIx is looked for next to this repository (`../INIx`).

   ```bash
   sudo git clone --recursive YOUR-REPOSITORY-URL /opt/meshkiln
   ```

3. Build, in `/opt/meshkiln`. Pick the line for your card.

   ```bash
   make engine ENGINE_FLAGS=-DGGML_CUDA=ON
   ```

   ```bash
   make engine ENGINE_FLAGS=-DGGML_VULKAN=ON
   ```

   ```bash
   make all models
   ```

4. The service.

   ```bash
   sudo useradd --system --home /opt/meshkiln meshkiln && sudo chown -R meshkiln: /opt/meshkiln
   ```

   ```bash
   sudo cp deploy/meshkiln.service /etc/systemd/system/ && sudo systemctl enable --now meshkiln
   ```

5. Open `http://SERVER-ADDRESS:8080/`. If a firewall is on, let port 8080 in from your own network
   only.

## Who may do what

Everybody who can reach the page may add requests and change most settings, as asked for. There
is no encryption, so keep it off the internet. To keep the settings to yourself, set a password
under Settings, Access (or `MESHKILN_PASSWORD`). Program paths, folders, the address and the port
change only from the server itself, or by editing `meshkiln.ini`; a changed file is read again
without a restart, except for the address and port.

A name other than an IP address, a plain host name, or one ending in `.local`, `.lan` or `.home`
must be listed under Settings, Access, Extra host names. That check stops web pages elsewhere from
using a visitor's browser to reach this server.

## Trouble

- `sudo journalctl -u meshkiln` shows the server; each request's engine log is on the Queue page.
- `bin/meshkiln --check` names wrong settings, missing programs and missing weights.
- "Not enough memory is the usual cause": use Detail 512, lower "Models at the same time", or `make models WEIGHTS=q4` into an
  empty folder.
