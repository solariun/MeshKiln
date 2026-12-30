#!/usr/bin/env bash
# Installs MeshKiln on a Linux machine: builds it, downloads the q4, q8 and f16 weights, the other
# AI models (Direct3D-V3, Pixal3D) for every Detail and the models that draw pictures from words,
# turns on f16, and starts it as a service for the local network. Run it again to update or to continue:
# weight files that are missing are downloaded on every run.
#
#   ./install_linux.sh            asks before it starts
#   ./install_linux.sh --help     every option
#
# SPDX-License-Identifier: MIT
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: ./install_linux.sh [options]

  --use q4|q8|f16      weights to turn on (default: f16, the most exact)
  --only q4|q8|f16     download only this type, and turn it on; q16 also means f16
  --no-extras          leave out the other AI models, Direct3D-V3 and Pixal3D (34 GB)
  --no-pictures        leave out drawing pictures from words: its program, and the models
                       Qwen-Image 2.1 Turbo (the default) and full, FLUX.2 klein and FLUX.3 klein (42 GB)
  --full-pictures      also get Qwen-Image and its Turbo at full precision (37 GB more), and turn that on:
                       cleaner faces, for a graphics chip with 48 GB or more. Without it the pictures are
                       drawn at standard precision on every machine (--standard-pictures says the same)
  --no-weights         download no weights
  --backend NAME       cuda, vulkan or cpu (default: chosen for this machine)
  --update             get the newest MeshKiln, and check every weight file against what is
                       published now, downloading those that changed
  --force              start again from the default settings; the old meshkiln.ini is kept as a copy
  --together N         models made at the same time, 1 to 8
  --name NAME          reach it as http://NAME.local (default: mesh); --no-name for none
  --gpu-memory GB      memory a built-in AMD graphics chip may use in all, with what the BIOS set
                       aside (default: all but 5, kept for Linux and the server); 0 leaves it alone
  --memory [GB|auto]   only that, nothing else: shows it, or with a number sets it, to try another
  --no-power           leave the processor's speed and power settings alone
  --port N             port of the page (default: 8080, or what is set already); with 80 the address
                       needs no number: http://mesh.local/
  --this-computer      do not open the page to the network
  --no-service         build and set up only; start it yourself with: make run
  --no-packages        do not install system packages
  --dir FOLDER         where to clone to, when this script stands alone (/opt/meshkiln)
  --uninstall          stop and remove the services, the firewall's opening and the GPU memory
                       setting; the program, your settings, the AI models and finished models stay
  --uninstall-all      that, and delete the downloaded AI models too (models-q4, -q8, -f16, -extra
                       and -image); your settings, finished models and pictures stay. Asks first
  -y, --yes            do not ask
EOF
}

say()  { printf '\n==> %s\n' "$*"; }
note() { printf '    %s\n' "$*"; }
warn() { printf 'warning: %s\n' "$*" >&2; }
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

REPO=https://github.com/solariun/MeshKiln
UNIT=${MESHKILN_UNIT_DIR:-/etc/systemd/system}/meshkiln.service
USE=""; KINDS="q4 q8 f16"; EXTRAS="direct3d pixal3d pixal3d-views"; PAINT="qwen-image qwen-turbo flux2-klein flux3-klein"; PAINTER=1; FULL=""; BACKEND=""; PORT=""; HOST=0.0.0.0; HOST_GIVEN=0; SERVICE=1; PACKAGES=1; DIR=""; YES=0; UNINSTALL=0
UPDATE=0; FORCE=0; TOGETHER=""; NAME=mesh; GPU_GB=""; POWER=1; ARGS=("$@")
UNITS=$(dirname "$UNIT"); LIB=${MESHKILN_LIB_DIR:-/usr/local/lib/meshkiln}; MODCONF=${MESHKILN_MODPROBE_DIR:-/etc/modprobe.d}/meshkiln-gpu.conf
SYS=${MESHKILN_SYS:-/sys}; CPUINFO=${MESHKILN_CPUINFO:-/proc/cpuinfo}; MEMINFO=${MESHKILN_MEMINFO:-/proc/meminfo}; CMDLINE=${MESHKILN_CMDLINE:-/proc/cmdline}
GRUB=${MESHKILN_GRUB:-/etc/default/grub}; MEMORY=0; MEMORY_SHOW=0
KEEP=5   # GB of memory left to Linux and the server
LEAST=3  # the same, when a number is asked for
value() { [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"; }
kind()  { case "$2" in q4|q8|f16) KIND=$2 ;; q16) KIND=f16 ;; *) die "$1 takes q4, q8 or f16, not $2" ;; esac; }
while [ $# -gt 0 ]; do
  case "$1" in
    --use)           value "$@"; kind "$@"; USE=$KIND; shift ;;
    --only)          value "$@"; kind "$@"; USE=$KIND; KINDS=$KIND; EXTRAS=""; PAINT=""; PAINTER=0; shift ;;
    --no-weights)    KINDS=""; EXTRAS=""; PAINT="" ;;
    --no-extras)     EXTRAS="" ;;
    --no-pictures)   PAINT=""; PAINTER=0 ;;
    --full-pictures)     FULL=1 ;;
    --standard-pictures) FULL=0 ;;
    --update)        UPDATE=1 ;;
    --force)         FORCE=1 ;;
    --together)      value "$@"; TOGETHER=$2; shift ;;
    --name)          value "$@"; NAME=$2; shift ;;
    --no-name)       NAME="" ;;
    --gpu-memory)    value "$@"; GPU_GB=$2; shift ;;
    --memory)        MEMORY=1; case "${2:-}" in ""|-*) MEMORY_SHOW=1; GPU_GB=auto ;; *) GPU_GB=$2; shift ;; esac ;;
    --no-power)      POWER=0 ;;
    --backend)       value "$@"; BACKEND=$2; shift ;;
    --port)          value "$@"; PORT=$2; shift ;;
    --this-computer) HOST=127.0.0.1; HOST_GIVEN=1 ;;
    --no-service)    SERVICE=0 ;;
    --no-packages)   PACKAGES=0 ;;
    --dir)           value "$@"; DIR=$2; shift ;;
    --uninstall)     UNINSTALL=1 ;;
    --uninstall-all) UNINSTALL=2 ;;
    -y|--yes)        YES=1 ;;
    -h|--help)       usage; exit 0 ;;
    *)               usage >&2; die "unknown option $1" ;;
  esac
  shift
done
case "$BACKEND" in ""|cuda|vulkan|cpu) ;; *) die "--backend takes cuda, vulkan or cpu, not $BACKEND" ;; esac
case "$PORT" in *[!0-9]*) die "--port takes a number" ;; esac
case "$TOGETHER" in ""|[1-8]) ;; *) die "--together takes 1 to 8, not $TOGETHER" ;; esac
case "$GPU_GB" in auto) ;; *[!0-9]*) die "the graphics chip's memory is a number of GB, or auto" ;; esac
NAME=${NAME%.local}
case "$NAME" in -*|*-|*[!A-Za-z0-9-]*) die "--name takes letters, digits and dashes, such as mesh" ;; esac
[ "$(uname -s)" = Linux ] || die "this installer is for Linux. On a Mac see README.md."

# Everything is built and owned by a normal user; only packages and the service need root.
if [ "$(id -u)" -eq 0 ]; then
  [ -z "${SUDO_USER:-}" ] || die "run it without sudo, as $SUDO_USER. It asks for the password when it needs it."
  SUDO=""; OWNER=meshkiln
else
  SUDO=sudo; OWNER=$(id -un)
fi

# The module's limit is read when the graphics driver starts, which can be before the disk is there.
boot_image() {
  if have update-initramfs; then $SUDO update-initramfs -u
  elif have dracut; then $SUDO dracut -f
  elif have mkinitcpio; then $SUDO mkinitcpio -P
  else warn "could not renew the start-up image; the GPU memory setting may not take effect"; fi
}

if [ "$UNINSTALL" != 0 ]; then
  # Where it is installed: the service says so, else this copy, else --dir.
  AT=$({ sed -n 's/^WorkingDirectory=//p' "$UNIT" 2>/dev/null || true; } | head -n 1)
  HERE=$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)
  if [ -z "$AT" ]; then if [ -f "$HERE/src/Params.cpp" ]; then AT=$HERE; else AT=${DIR:-/opt/meshkiln}; fi; fi
  GONE=""
  if [ "$UNINSTALL" = 2 ]; then
    [ -f "$AT/src/Params.cpp" ] || die "there is no MeshKiln in $AT; name its folder with --dir"
    for m in models-q4 models-q8 models-f16 models-extra models-image; do [ ! -d "$AT/$m" ] || GONE="$GONE $m"; done
    if [ -n "$GONE" ] && [ "$YES" != 1 ]; then
      echo "This removes the service and deletes the downloaded AI models in $AT:"
      note "$GONE, $(cd "$AT" && du -shc $GONE 2>/dev/null | tail -n 1 | cut -f1) in all"
      echo "Your settings, finished models and pictures stay. The AI models are a long download to get again."
      [ -t 0 ] || die "nobody is here to answer; add --yes"
      printf '\nDelete them? [y/N] '
      read -r answer
      case "$answer" in [yY]*) ;; *) echo "Nothing was changed."; exit 0 ;; esac
    fi
  fi
  if [ -e "$UNIT" ] || [ -e "$MODCONF" ] || [ -d "$LIB" ]; then
    if [ -e "$UNIT" ]; then $SUDO systemctl disable --now meshkiln; fi
    for u in meshkiln-name.service meshkiln-power.timer; do
      if [ -e "$UNITS/$u" ]; then $SUDO systemctl disable --now "$u"; fi
    done
    $SUDO rm -f "$UNIT" "$UNITS/meshkiln-name.service" "$UNITS/meshkiln-power.service" "$UNITS/meshkiln-power.timer" "$LIB/power.sh" "$LIB/ryzenadj"
    if [ -d "$LIB" ]; then $SUDO rmdir "$LIB" 2>/dev/null || true; fi
    # What the firewall was told to let in carries our name; the highest number first, as the others move up.
    if have ufw; then
      for r in $($SUDO ufw status numbered 2>/dev/null | sed -n 's/^\[ *\([0-9]*\)\].*# MeshKiln.*/\1/p' | sort -rn); do $SUDO ufw --force delete "$r" > /dev/null; done
    fi
    if [ -e "$MODCONF" ]; then $SUDO rm -f "$MODCONF"; boot_image; echo "The GPU memory setting goes back at the next restart."; fi
    $SUDO systemctl daemon-reload
    echo "The service is gone."
  else
    echo "The service was not installed."
  fi
  if [ -n "$GONE" ]; then
    for m in $GONE; do rm -rf "${AT:?}/$m" || die "$AT/$m could not be deleted; it belongs to another user"; done
    echo "The AI models are deleted:$GONE. ./install_linux.sh downloads them again."
    echo "The program, your settings, finished models and pictures are where they were."
  elif [ "$UNINSTALL" = 2 ]; then
    echo "There were no AI models to delete. The program, your settings, finished models and pictures are where they were."
  else
    echo "The program, settings, weights and finished models are where they were."
  fi
  exit 0
fi

# --- what this machine has -------------------------------------------------------------------
HERE=$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)
if [ -f "$HERE/src/Params.cpp" ]; then
  [ -z "$DIR" ] || [ "$DIR" = "$HERE" ] || die "--dir is for the script on its own; this copy installs in $HERE"
  DIR=$HERE; CLONE=0
else
  DIR=${DIR:-/opt/meshkiln}; CLONE=1
fi
case "$DIR" in /*) ;; *) die "--dir needs a full path, starting with /" ;; esac
case "$DIR" in *[!A-Za-z0-9/._-]*) die "the folder $DIR has a space or a special character in its name; make and systemd need a plain one" ;; esac

nvidia() { have nvidia-smi && nvidia-smi -L 2>/dev/null | grep -qi gpu; }
if ! have nvcc && [ -x /usr/local/cuda/bin/nvcc ]; then PATH=$PATH:/usr/local/cuda/bin; export PATH; fi
if [ -z "$BACKEND" ]; then
  # CUDA needs its toolkit, several GB; without it NVIDIA cards run on Vulkan, which their driver has.
  if nvidia && have nvcc; then BACKEND=cuda
  elif nvidia || ls "${MESHKILN_DRI:-/dev/dri}"/renderD* >/dev/null 2>&1; then BACKEND=vulkan
  else BACKEND=cpu; fi
fi
[ "$BACKEND" != cuda ] || have nvcc || die "CUDA needs NVIDIA's CUDA toolkit (nvcc). Install it, or use --backend vulkan."

FLAGS=""; PAINT_FLAGS=""
case "$BACKEND" in
  cuda)
    FLAGS="-DGGML_CUDA=ON"
    # The engine's own default covers the RTX 30, 40 and 50 series only.
    CAP=$(nvidia-smi --query-gpu=compute_cap --format=csv,noheader 2>/dev/null | head -n 1 | tr -cd '0-9' || true)
    PAINT_FLAGS="-DSD_CUDA=ON"
    [ -z "$CAP" ] || { FLAGS="$FLAGS -DCMAKE_CUDA_ARCHITECTURES=$CAP"; PAINT_FLAGS="$PAINT_FLAGS -DCMAKE_CUDA_ARCHITECTURES=$CAP"; } ;;
  vulkan) FLAGS="-DGGML_VULKAN=ON"; PAINT_FLAGS="-DSD_VULKAN=ON" ;;
esac

# A built-in AMD chip has what the BIOS set aside for it (BIOS), and borrows from the computer's memory
# up to a limit read when the driver starts (GPU_HAS). GPU_GB is both together.
GPU_DEV=""; GPU_HAS=0; GPU_PAGES=""; GPU_FIXED=0; BIOS=0; AMD=0; BIG=""
LIMIT='(ttm\.pages_limit|amdgpu\.gttsize)=[0-9-]*'
if [ "$BACKEND" = vulkan ]; then
  for d in "$SYS"/class/drm/card[0-9]*/device; do
    [ "$(cat "$d/vendor" 2>/dev/null)" = 0x1002 ] && [ -r "$d/mem_info_gtt_total" ] || continue
    AMD=$((AMD + 1))
    if [ "$(cat "$d/mem_info_vram_total" 2>/dev/null || echo 0)" -lt 4294967296 ]; then GPU_DEV=${GPU_DEV:-$d}; else BIG=${BIG:-$d}; fi
  done
  # 4 GB or more of its own: a built-in chip with a large share from the BIOS, or a card, which should not borrow.
  if [ -z "$GPU_DEV" ] && [ -n "$BIG" ] && { [ -n "$GPU_GB" ] || { [ "$AMD" = 1 ] && grep -q '^model name.*Radeon' "$CPUINFO" 2>/dev/null; }; }; then GPU_DEV=$BIG; fi
fi
if [ -n "$GPU_DEV" ]; then
  GPU_HAS=$(($(cat "$GPU_DEV/mem_info_gtt_total") / 1073741824)); BIOS=$(($(cat "$GPU_DEV/mem_info_vram_total" 2>/dev/null || echo 0) / 1073741824))
  RAM=$(awk '/^MemTotal/ { print int($2 / 1048576) }' "$MEMINFO"); AUTO=$((RAM > KEEP ? BIOS + RAM - KEEP : BIOS + GPU_HAS)); MOST=$((RAM > LEAST ? BIOS + RAM - LEAST : BIOS + GPU_HAS))
  GRUBS=$(grep -lE "$LIMIT" "$GRUB" "$GRUB".d/*.cfg 2>/dev/null || true)
  # In the kernel's start line the limit wins over our file. In GRUB's settings we can move it, when asked for a
  # number; once it is out of there, only a restart is missing.
  if grep -qE "(^| )$LIMIT" "$CMDLINE" 2>/dev/null && [ -z "$GRUBS" ] && ! { [ -f "$GRUB" ] && [ -f "$MODCONF" ]; }; then GPU_FIXED=1; fi
  if [ "$GPU_GB" = 0 ]; then :
  elif [ -n "$GPU_GB" ]; then   # asked for: also less than it has
    [ "$GPU_GB" != auto ] || GPU_GB=$AUTO
    if [ "$GPU_FIXED" = 1 ]; then :
    elif [ "$GPU_GB" -le "$BIOS" ]; then warn "the BIOS already sets $BIOS GB aside for the graphics chip; ask for more than that, or lower it in the BIOS"
    elif [ "$GPU_GB" -gt "$MOST" ]; then warn "Linux has $RAM GB of memory, too little to give the graphics chip $GPU_GB; the most is $MOST. Left at $((BIOS + GPU_HAS))"
    else GPU_PAGES=$(((GPU_GB - BIOS) * 262144)); fi
  else
    GPU_GB=$AUTO; SET=$(sed -n 's/^options ttm pages_limit=//p' "$MODCONF" 2>/dev/null || true)
    if [ -n "$SET" ] && [ -z "$GRUBS" ] && [ "$GPU_FIXED" = 0 ]; then   # a number set before stays; it may still wait for the restart
      GPU_GB=$((BIOS + SET / 262144)); [ $((SET / 262144)) = "$GPU_HAS" ] || GPU_PAGES=$SET
    elif [ $((BIOS + GPU_HAS + 1)) -ge "$GPU_GB" ]; then :   # never less than it has, and no restart for a single GB
    elif [ -n "$GRUBS" ] || [ "$GPU_FIXED" = 1 ]; then GPU_FIXED=1
    else GPU_PAGES=$(((GPU_GB - BIOS) * 262144)); fi
  fi
fi
# What the chip will have. The picture model is stored at standard precision; at full precision only when asked
# for (--full-pictures), which is meant for 48 GB and more (spec.md, D54). From 22 GB on it keeps its
# place in memory while 3D models are made: 14 GB at rest, 21 GB while it draws. The server then makes beside it what
# fits, and lets it go for a model that does not (spec.md, D53): so a machine with 32 GB of memory holds both.
CHIP=$((BIOS + GPU_HAS)); [ -z "$GPU_PAGES" ] || CHIP=$GPU_GB
ROOMY=0; if [ -n "$GPU_DEV" ] && [ "$CHIP" -ge 48 ]; then ROOMY=1; fi
FULL_ASKED=$FULL; [ -n "$FULL" ] || FULL=0
[ -n "$PAINT" ] || FULL=0
# Writes the limit, and takes an older one out of GRUB's settings, where it would win. RESTART=1 if one is needed.
set_memory() {
  if [ -n "$GRUBS" ]; then
    for g in $GRUBS; do
      [ -e "$GRUB.before-meshkiln" ] || $SUDO cp -p "$GRUB" "$GRUB.before-meshkiln"
      $SUDO sed -i -E "s/ ?$LIMIT//g" "$g"
    done
    note "the limit moved from GRUB's settings to $MODCONF; the old ones are in $GRUB.before-meshkiln"
    if have update-grub; then $SUDO update-grub
    elif have grub2-mkconfig; then $SUDO grub2-mkconfig -o /boot/grub2/grub.cfg
    else warn "GRUB's menu could not be renewed; the old limit may stay"; fi
  fi
  LINE="options ttm pages_limit=$GPU_PAGES"
  if [ "$(cat "$MODCONF" 2>/dev/null || true)" != "$LINE" ]; then
    printf '%s\n' "$LINE" | $SUDO tee "$MODCONF" > /dev/null
    boot_image
  fi
  [ $((BIOS + GPU_HAS)) = "$GPU_GB" ] || RESTART=1
}
if [ "$MEMORY" = 1 ]; then
  [ -n "$GPU_DEV" ] || die "no built-in AMD graphics chip was found; other cards have their own memory"
  echo "Memory of the graphics chip"
  note "now       $((BIOS + GPU_HAS)) GB: $BIOS set aside in the BIOS, and up to $GPU_HAS borrowed from the $RAM GB that Linux has"
  NEXT=$(sed -n 's/^options ttm pages_limit=//p' "$MODCONF" 2>/dev/null || true)
  [ -z "$NEXT" ] || [ $((NEXT / 262144)) = "$GPU_HAS" ] || note "next      $((BIOS + NEXT / 262144)) GB, after a restart"
  if [ -z "$GPU_GB" ] || [ "$MEMORY_SHOW" = 1 ]; then
    note "automatic $AUTO GB, which keeps $KEEP for Linux:  ./install_linux.sh --memory auto"
    note "the most  $MOST GB, which keeps $LEAST for Linux:  ./install_linux.sh --memory $MOST"
    note "Any number from $((BIOS + 1)) to $MOST can be tried. It is a limit, not a reservation: what the chip does not use stays free."
    exit 0
  fi
  [ "$GPU_FIXED" = 0 ] || die "the limit is in the kernel's start line, and not in $GRUB; change it there"
  [ -n "$GPU_PAGES" ] || exit 1
  note "new       $GPU_GB GB, which keeps $((BIOS + RAM - GPU_GB)) for Linux. Nothing else is changed."
  [ $((BIOS + RAM - GPU_GB)) -ge "$KEEP" ] || warn "with less than $KEEP GB for Linux, several models at the same time can run out of memory"
  if [ "$YES" != 1 ]; then
    printf '\nGo ahead? [y/N] '; read -r A < /dev/tty 2>/dev/null || A=""
    case "$A" in y|Y|yes) ;; *) die "stopped; nothing was changed (add --yes to skip this question)" ;; esac
  fi
  set_memory
  if [ "${RESTART:-0}" = 1 ]; then note "RESTART THIS COMPUTER for it: sudo reboot. Then look with: ./install_linux.sh --memory"; else note "it has that already; no restart is needed"; fi
  exit 0
fi
RYZEN=0; ! grep -qE 'Ryzen AI 9 (HX )?3[67][05]' "$CPUINFO" 2>/dev/null || RYZEN=1
RYZENADJ=$(command -v ryzenadj || true)

PM=""
if [ "$PACKAGES" = 1 ]; then
  for p in apt-get dnf pacman zypper; do if have "$p"; then PM=$p; break; fi; done
  [ -n "$PM" ] || die "no known package manager (apt, dnf, pacman, zypper). Install the tools listed in deploy/README.md and add --no-packages."
fi
if [ "$SERVICE" = 1 ] && ! have systemctl; then warn "there is no systemd here, so no service is set up"; SERVICE=0; fi

echo "MeshKiln for Linux"
note "folder    $DIR$([ "$CLONE" = 0 ] || echo ", cloned from $REPO")"
note "graphics  $BACKEND"
note "weights   ${KINDS:-none}$([ -z "$KINDS" ] || echo " (q4 6.5 GB, q8 10 GB, f16 16.5 GB; all together 31 GB; only what is missing)")"
[ -z "$EXTRAS" ] || note "models    also Direct3D-V3 (11.5 GB) and Pixal3D (11 GB, and 11 GB more to build from several pictures), for Detail 512, 1024 and 1536"
[ -z "$PAINT" ] || note "pictures  drawn from words by Qwen-Image 2.1 (14.5 GB) and its Turbo (7.5 GB), FLUX.2 klein (9 GB) and FLUX.3 klein (10.5 GB);"
[ -z "$PAINT" ] || note "          Qwen-Image and FLUX.3 are not for commercial use; read their licences, or use --no-pictures"
[ "$FULL" = 0 ] || note "          Qwen-Image and its Turbo also at full precision (37 GB more), as asked"
note "turned on ${USE:-f16, unless you chose another before}"
[ "$UPDATE" = 0 ] || note "update    the newest code, and weights that changed"
[ "$FORCE" = 0 ] || [ ! -f "$DIR/meshkiln.ini" ] || note "settings  back to the defaults, also the password; a copy of the old file stays"
if [ "$SERVICE" = 1 ]; then
  [ -z "$NAME" ] || [ "$HOST" = 127.0.0.1 ] || note "name      $NAME.local, for the whole network"
  [ "$POWER" = 0 ] || note "power     full speed for the processor$([ "$RYZEN" = 0 ] || echo ", and AMD's highest limit, 54 W")"
  if [ -n "$GPU_PAGES" ]; then note "GPU       may use $GPU_GB GB of memory$([ $((BIOS + GPU_HAS)) = "$GPU_GB" ] && echo " already" || echo " instead of $((BIOS + GPU_HAS)), after a restart")"
  elif [ -n "$GPU_DEV" ]; then note "GPU       may use $((BIOS + GPU_HAS)) GB of memory$([ "$GPU_FIXED" = 0 ] && echo " already" || echo ", set in the kernel's start line; change it there")"; fi
fi
note "service   $([ "$SERVICE" = 1 ] && echo "yes, running as $OWNER" || echo no)"
{ [ -f "$DIR/meshkiln.ini" ] && [ "$HOST_GIVEN" = 0 ]; } || [ "$HOST" != 0.0.0.0 ] || note "network   open to everyone on it, without a password until you set one"
[ "$BACKEND" != cpu ] || warn "no graphics card was found. On the processor a model can take hours."
if [ "$YES" != 1 ]; then
  [ -t 0 ] || die "nobody is here to answer; add --yes"
  printf '\nGo ahead? [y/N] '
  read -r answer
  case "$answer" in [yY]*) ;; *) echo "Nothing was changed."; exit 0 ;; esac
fi

# --- packages --------------------------------------------------------------------------------
if [ "$PACKAGES" = 1 ]; then
  say "System packages"
  case "$PM" in
    apt-get)
      set -- build-essential cmake git curl ca-certificates
      [ "$BACKEND" != vulkan ] || set -- "$@" libvulkan-dev glslc spirv-headers mesa-vulkan-drivers
      [ "$SERVICE" = 0 ] || [ -z "$NAME" ] || set -- "$@" avahi-daemon avahi-utils
      [ "$SERVICE$POWER$RYZEN" != 111 ] || [ -n "$RYZENADJ" ] || set -- "$@" libpci-dev
      $SUDO apt-get update
      $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y "$@" ||
        die "a package could not be installed. If it is glslc: Ubuntu has it from 24.04, Debian from 12. On older ones install the Vulkan SDK from vulkan.lunarg.com and add --no-packages." ;;
    dnf)
      set -- gcc gcc-c++ make cmake git curl
      [ "$BACKEND" != vulkan ] || set -- "$@" vulkan-headers vulkan-loader-devel glslc spirv-headers-devel mesa-vulkan-drivers
      [ "$SERVICE" = 0 ] || [ -z "$NAME" ] || set -- "$@" avahi avahi-tools
      [ "$SERVICE$POWER$RYZEN" != 111 ] || [ -n "$RYZENADJ" ] || set -- "$@" pciutils-devel
      $SUDO dnf install -y "$@" ;;
    pacman)
      set -- base-devel cmake git curl
      [ "$BACKEND" != vulkan ] || set -- "$@" vulkan-headers vulkan-icd-loader shaderc spirv-headers
      [ "$SERVICE" = 0 ] || [ -z "$NAME" ] || set -- "$@" avahi
      [ "$SERVICE$POWER$RYZEN" != 111 ] || [ -n "$RYZENADJ" ] || set -- "$@" pciutils
      $SUDO pacman -S --needed --noconfirm "$@" ;;
    zypper)
      set -- gcc gcc-c++ make cmake git curl
      [ "$BACKEND" != vulkan ] || set -- "$@" vulkan-devel shaderc spirv-headers Mesa-vulkan-drivers
      [ "$SERVICE" = 0 ] || [ -z "$NAME" ] || set -- "$@" avahi avahi-utils
      [ "$SERVICE$POWER$RYZEN" != 111 ] || [ -n "$RYZENADJ" ] || set -- "$@" pciutils-devel
      $SUDO zypper --non-interactive install "$@" ;;
  esac
fi
for t in git curl make cmake c++; do have "$t" || die "$t is missing"; done

# As root, the folder belongs to the service's user from the second run on; git must accept that.
[ -n "$SUDO" ] || export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=safe.directory GIT_CONFIG_VALUE_0='*'

# --- the program -----------------------------------------------------------------------------
if [ "$CLONE" = 1 ] && [ ! -f "$DIR/src/Params.cpp" ]; then
  say "Getting MeshKiln"
  if [ -e "$DIR" ] && [ -n "$(ls -A "$DIR")" ]; then die "$DIR exists and holds something else"; fi
  $SUDO mkdir -p "$DIR"
  [ -z "$SUDO" ] || $SUDO chown "$OWNER" "$DIR"
  git clone "$REPO" "$DIR"
elif { [ "$CLONE" = 1 ] || [ "$UPDATE" = 1 ]; } && [ -z "${MESHKILN_UPDATED:-}" ]; then
  say "Updating MeshKiln"
  [ -e "$DIR/.git" ] || die "$DIR is not a git clone, so it cannot be updated"
  (cd "$DIR" && git pull --ff-only) || die "the update did not go through. Changes made in $DIR stand in its way; see: git -C $DIR status"
  # Go on with the installer that belongs to the new version.
  MESHKILN_UPDATED=1 exec bash "$DIR/install_linux.sh" ${ARGS[@]+"${ARGS[@]}"} --yes
fi
cd "$DIR"
if [ -e .git ]; then git submodule update --init --recursive; fi
[ -f external/INIx/Makefile ] && [ -f external/trellis.cpp/CMakeLists.txt ] && [ -f external/manifold/CMakeLists.txt ] && { [ "$PAINTER" = 0 ] || [ -f external/stable-diffusion.cpp/CMakeLists.txt ]; } || die "the submodules are missing. Clone with: git clone --recursive $REPO"

NEED=4   # and for each type, its share of files that are not here
for k in $KINDS; do
  case $k in q4) GB=7 ;; q8) GB=10 ;; *) GB=17 ;; esac
  HAS=$({ find "models-$k" -name '*.gguf' -size +0 2>/dev/null || true; } | wc -l)
  [ "$HAS" -ge 10 ] || NEED=$((NEED + (GB * (10 - HAS) + 9) / 10))
done
if [ -n "$EXTRAS" ]; then
  HAS=$({ find models-extra -name '*.gguf' -size +0 2>/dev/null || true; } | wc -l)
  # 14 files, 34 GB; those for several pictures are downloaded twice as large, one at a time, and written smaller
  [ "$HAS" -ge 14 ] || NEED=$((NEED + (34 * (14 - HAS) + 13) / 14 + 6))
fi
if [ -n "$PAINT" ]; then   # 10 files, 42 GB
  HAS=$({ find models-image -type f ! -name '*.part' -size +0 2>/dev/null || true; } | wc -l)
  [ "$HAS" -ge 10 ] || NEED=$((NEED + (42 * (10 - HAS) + 9) / 10))
fi
if [ "$FULL" = 1 ]; then   # 3 files, 37 GB
  HAS=0; for f in qwen-image-2.1-turbo-F16.gguf qwen-image-2.1-F16.gguf Qwen3VL-8B-Instruct-Q8_0.gguf; do [ ! -s "models-image/$f" ] || HAS=$((HAS + 1)); done
  NEED=$((NEED + (37 * (3 - HAS) + 2) / 3))
fi
FREE=$(df -Pk . | awk 'NR == 2 { print int($4 / 1048576) }')
[ "$FREE" -ge "$NEED" ] || die "about $NEED GB of free disk are needed in $DIR, and there are $FREE"

# Compiling takes about 1.5 GB of memory for each file at a time.
JOBS=$(nproc 2>/dev/null || echo 2)
MEM=$(awk '/^MemTotal/ { print int($2 / 1572864) }' /proc/meminfo 2>/dev/null || echo "")
if [ -n "$MEM" ] && [ "$MEM" -lt "$JOBS" ]; then JOBS=$((MEM > 0 ? MEM : 1)); fi

say "Building the server"
make UPDATE=0 -j"$JOBS" all
say "Building the engine for $BACKEND (this takes a while)"
make UPDATE=0 engine JOBS="$JOBS" ENGINE_FLAGS="$FLAGS"
say "Building the program that cuts models into pieces"
make UPDATE=0 splitter JOBS="$JOBS"
if [ "$PAINTER" = 1 ]; then
  say "Building the program that draws pictures for $BACKEND (this takes a while)"
  make UPDATE=0 painter JOBS="$JOBS" PAINTER_FLAGS="$PAINT_FLAGS"
fi

# --- weights ---------------------------------------------------------------------------------
for k in $KINDS; do
  say "Weights: $k"
  mkdir -p "models-$k"
  # These two are the same file in every type.
  for f in birefnet ss_dec; do for o in q4 q8 f16; do
    if [ ! -e "models-$k/$f.gguf" ] && [ -s "models-$o/$f.gguf" ]; then ln "models-$o/$f.gguf" "models-$k/$f.gguf"; fi
  done; done
  CHECK=$UPDATE sh tools/get-models.sh "$k" "models-$k"
done

# The other AI models are the same for every type: stored once, and linked into each type's folder,
# where the engine looks for them.
for x in $EXTRAS; do
  say "AI model: $x"
  CHECK=$UPDATE sh tools/get-models.sh "$x" models-extra
done
if [ -n "$EXTRAS" ]; then
  for k in $KINDS; do for f in models-extra/*.gguf; do
    to=models-$k/${f##*/}
    [ "$f" -ef "$to" ] || ln -f "$f" "$to"
  done; done
fi

# Pictures from words. Every model is here, so the page can switch with one click.
for x in $PAINT; do
  say "Picture model: $x"
  CHECK=$UPDATE sh tools/get-models.sh "$x" models-image
done

if [ "$FULL" = 1 ]; then
  for x in qwen-turbo-full qwen-image-full; do
    say "Picture model at full precision: $x"
    CHECK=$UPDATE sh tools/get-models.sh "$x" models-image
  done
fi

# --- settings --------------------------------------------------------------------------------
say "Settings"
if [ "$FORCE" = 1 ] && [ -f meshkiln.ini ]; then
  OLD=meshkiln.ini.$(date +%Y%m%d-%H%M%S)
  mv meshkiln.ini "$OLD"; note "the old settings are in $DIR/$OLD"
fi
NEW=1; [ ! -f meshkiln.ini ] || NEW=0
# A built-in chip with 25 GB has room for four models at Detail 512; two where the BIOS took that much from Linux.
if [ "$NEW" = 1 ] && [ -z "$TOGETHER" ] && [ -n "$GPU_DEV" ] && { [ $((BIOS + GPU_HAS)) -ge 25 ] || { [ -n "$GPU_PAGES" ] && [ "$GPU_GB" -ge 25 ]; }; }; then TOGETHER=4; [ "$RAM" -ge 24 ] || TOGETHER=2; fi
# On a first run, and when asked for; a choice made later on the page stays.
BESIDE=0; if [ "$NEW" = 1 ] && [ "$PAINTER" = 1 ] && [ -n "$GPU_DEV" ] && { [ "$ROOMY" = 1 ] || { [ "$FULL" != 1 ] && [ "$CHIP" -ge 22 ]; }; }; then BESIDE=1; fi
PRECISE=0; if [ "$FULL" = 1 ] && { [ "$NEW" = 1 ] || [ "$FULL_ASKED" = 1 ]; }; then PRECISE=1; fi
NOW=$(./bin/meshkiln --get engine.models)
if [ -z "$USE" ]; then
  case "$NOW" in models-q4|models-q8|models-f16|*/models-q4|*/models-q8|*/models-f16) note "kept your choice of weights: $NOW" ;; *) USE=f16 ;; esac
fi
set --
[ -z "$USE" ] || set -- "$@" --set "engine.models=models-$USE"
[ -z "$PORT" ] || set -- "$@" --set "server.port=$PORT"
# With q4, chosen for speed, 8 steps look about like 12 and take a fifth less time (spec.md, E9). The page can change it.
if [ "$NEW" = 1 ] && [ "$USE" = q4 ]; then set -- "$@" --set shape.steps=8; fi
# The threads of all cores but one, so the page and the system stay quick. On a first run, with
# --force, and whenever nobody has set a number (0); a number set by hand stays.
if [ "$NEW" = 1 ] || [ "$(./bin/meshkiln --get engine.threads)" = 0 ]; then
  ALL=$(nproc 2>/dev/null || echo 1)
  CORE=$({ LC_ALL=C lscpu -p=CORE,SOCKET 2>/dev/null || true; } | awk '!/^#/ && NF { if (++n[$0] > m) m = n[$0] } END { print m + 0 }')   # threads of one core
  [ "$CORE" -ge 1 ] || CORE=1
  THREADS=$((ALL - CORE)); [ "$THREADS" -ge 1 ] || THREADS=1
  note "processor threads: $THREADS of $ALL, one core stays free"
  set -- "$@" --set "engine.threads=$THREADS"
fi
[ -z "$TOGETHER" ] || set -- "$@" --set "queue.concurrent=$TOGETHER"
[ "$BESIDE" = 0 ] || { set -- "$@" --set draw.beside=on; note "the picture model stays in memory beside the 3D models: the graphics chip has $CHIP GB"; }
[ "$PRECISE" = 0 ] || { set -- "$@" --set draw.precision=full; note "pictures are drawn at full precision"; }
if [ "$NEW" = 1 ] || [ "$HOST_GIVEN" = 1 ]; then set -- "$@" --set "server.host=$HOST"; fi
if [ "$BACKEND" = cpu ]; then set -- "$@" --set engine.gpu=-1 --set engine.require_gpu=off
elif [ "$(./bin/meshkiln --get engine.gpu)" = -1 ]; then set -- "$@" --set engine.gpu=0 --set engine.require_gpu=on; fi
[ $# -eq 0 ] || ./bin/meshkiln "$@"
[ -z "$USE" ] || note "turned on: $USE"
if ! ./bin/meshkiln --check; then
  [ -z "$KINDS" ] || die "the check above found a problem"
  warn "it cannot make models until the weights are here"
fi
PORT=$(./bin/meshkiln --get server.port); HOST=$(./bin/meshkiln --get server.host)

# --- service ---------------------------------------------------------------------------------
if [ "$SERVICE" = 1 ]; then
  say "Service"
  if [ -z "$SUDO" ]; then
    id "$OWNER" >/dev/null 2>&1 || useradd --system --home-dir "$DIR" --shell /usr/sbin/nologin "$OWNER"
    chown -R "$OWNER" "$DIR"
  fi
  # The groups that may use the graphics card, as far as this distribution has them.
  GROUPS_LINE=""
  for g in video render; do if getent group "$g" >/dev/null; then GROUPS_LINE="$GROUPS_LINE $g"; fi; done
  # Ports below 1024 are for root only, unless the service is given just that one right.
  PORTS_LINE=""
  if [ "$PORT" -lt 1024 ]; then PORTS_LINE="AmbientCapabilities=CAP_NET_BIND_SERVICE\\nCapabilityBoundingSet=CAP_NET_BIND_SERVICE"; fi
  unit() {   # a template from deploy/, filled in
    TMP=$(mktemp)
    sed -e "s|@DIR@|$DIR|g" -e "s|@USER@|$OWNER|g" -e "s|@GROUPS@|${GROUPS_LINE# }|g" -e "s|@NAME@|$NAME|g" -e "s|@LIB@|$LIB|g" -e "s|@TOOL@|$RYZENADJ|g" -e "s|^@PORTS@$|$PORTS_LINE|" "deploy/$1" > "$TMP"
    $SUDO install -m 644 "$TMP" "$UNITS/$1"
    rm -f "$TMP"
  }
  unit meshkiln.service
  $SUDO systemctl daemon-reload
  # Another program on this port would make the page look installed while it answers instead.
  if have ss; then
    TAKEN=$($SUDO ss -ltnpH "sport = :$PORT" 2>/dev/null | sed -n 's/.*users:(("\([^"]*\)".*/\1/p' | head -n 1)
    [ -z "$TAKEN" ] || [ "$TAKEN" = meshkiln ] || die "port $PORT is used by $TAKEN. Stop that program, or choose another port with --port"
  fi
  $SUDO systemctl enable meshkiln
  $SUDO systemctl restart meshkiln
  for i in 1 2 3 4 5 6 7 8 9 10; do
    if curl -fs -o /dev/null "http://127.0.0.1:$PORT/api/info"; then break; fi
    [ "$i" != 10 ] || die "the service does not answer. See: sudo journalctl -u meshkiln -n 50"
    sleep 1
  done

  # A firewall that is on would keep the network out. Only local addresses are let in.
  if [ "$HOST" != 127.0.0.1 ]; then
    if have ufw && $SUDO ufw status 2>/dev/null | grep -q '^Status: active'; then
      say "Firewall: port $PORT for the local network"
      for net in 10.0.0.0/8 172.16.0.0/12 192.168.0.0/16; do $SUDO ufw allow from "$net" to any port "$PORT" proto tcp comment MeshKiln; done
      [ -z "$NAME" ] || $SUDO ufw allow in proto udp to 224.0.0.251 port 5353 comment MeshKiln
    elif have firewall-cmd && $SUDO firewall-cmd --state >/dev/null 2>&1; then
      warn "firewalld is on. Let the network in: sudo firewall-cmd --permanent --add-port=$PORT/tcp --add-service=mdns && sudo firewall-cmd --reload"
    fi
  fi

  [ "$HOST" != 127.0.0.1 ] || NAME=""
  if [ -n "$NAME" ] && ! have avahi-publish; then warn "avahi-publish is missing, so there is no $NAME.local"; NAME=""; fi
  if [ -n "$NAME" ]; then
    say "Name: $NAME.local"
    unit meshkiln-name.service
    $SUDO systemctl daemon-reload
    $SUDO systemctl enable avahi-daemon meshkiln-name
    $SUDO systemctl start avahi-daemon
    $SUDO systemctl restart meshkiln-name
  elif [ -e "$UNITS/meshkiln-name.service" ]; then
    $SUDO systemctl disable --now meshkiln-name
    $SUDO rm -f "$UNITS/meshkiln-name.service"
  fi

  if [ "$POWER" = 1 ]; then
    say "Full speed"
    if [ "$RYZEN" = 1 ] && [ -z "$RYZENADJ" ] && have cmake; then
      # Sets the power limit. No distribution package has it, so this exact version is built here.
      R=build/RyzenAdj
      if { [ -d "$R/.git" ] || git clone -q https://github.com/FlyGoat/RyzenAdj "$R"; } &&
         git -C "$R" checkout -q 5775fc3e6dbb25c7030ee2d100a1bdd6e8bf2d0a &&
         cmake -S "$R" -B "$R/build" -DCMAKE_BUILD_TYPE=Release > /dev/null && cmake --build "$R/build" > /dev/null; then
        $SUDO install -d -m 755 "$LIB"; $SUDO install -m 755 "$R/build/ryzenadj" "$LIB/ryzenadj"; RYZENADJ=$LIB/ryzenadj
      else warn "RyzenAdj could not be built; the power limit stays as it is"; fi
    fi
    # Root runs this, so it is a copy only root can change.
    $SUDO install -d -m 755 "$LIB"
    $SUDO install -m 755 deploy/power.sh "$LIB/power.sh"
    unit meshkiln-power.service; unit meshkiln-power.timer
    $SUDO systemctl daemon-reload
    $SUDO systemctl enable --now meshkiln-power.timer
    $SUDO systemctl start meshkiln-power.service || warn "full speed could not be set. See: journalctl -u meshkiln-power"
  elif [ -e "$UNITS/meshkiln-power.timer" ]; then
    $SUDO systemctl disable --now meshkiln-power.timer
    $SUDO rm -f "$UNITS/meshkiln-power.timer" "$UNITS/meshkiln-power.service"
  fi

  if [ -n "$GPU_PAGES" ]; then
    say "GPU memory: $GPU_GB GB"
    set_memory
  fi
fi

say "Done"
[ "${RESTART:-0}" = 0 ] || note "RESTART THIS COMPUTER once, so the graphics chip gets its $GPU_GB GB: sudo reboot"
[ "$SERVICE" = 1 ] || note "start it with: cd $DIR && make run"
AT=":$PORT"; [ "$PORT" != 80 ] || AT=""
note "this computer   http://localhost$AT/"
if [ "$HOST" != 127.0.0.1 ]; then
  [ "$SERVICE" = 0 ] || [ -z "$NAME" ] || note "the network     http://$NAME.local$AT/"
  ADDRESS=$(hostname -I 2>/dev/null | awk '{ print $1 }' || true)
  [ -z "$ADDRESS" ] || note "the network     http://$ADDRESS$AT/"
  note "Anyone there can use it and change most settings. A password: Settings, Access."
fi
note "update          ./install_linux.sh --update"
note "switch weights  ./install_linux.sh --use q8, or f16   (or Settings, Engine, Weights folder)"
