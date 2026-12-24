#!/usr/bin/env bash
# Installs MeshKiln on a Linux machine: builds it, downloads the q4 and q8 weights, turns on q4,
# and starts it as a service for the local network. Run it again to update or to continue.
#
#   ./install_linux.sh            asks before it starts
#   ./install_linux.sh --help     every option
#
# SPDX-License-Identifier: MIT
set -euo pipefail

usage() {
  cat <<'EOF'
Usage: ./install_linux.sh [options]

  --use q4|q8          weights to turn on (default: q4)
  --only q4|q8         download only this type, and turn it on
  --no-weights         download no weights
  --backend NAME       cuda, vulkan or cpu (default: chosen for this machine)
  --port N             port of the page (default: 8080, or what is set already)
  --this-computer      do not open the page to the network
  --no-service         build and set up only; start it yourself with: make run
  --no-packages        do not install system packages
  --dir FOLDER         where to clone to, when this script stands alone (/opt/meshkiln)
  --uninstall          stop and remove the service; files and models stay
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
USE=""; KINDS="q4 q8"; BACKEND=""; PORT=""; HOST=0.0.0.0; HOST_GIVEN=0; SERVICE=1; PACKAGES=1; DIR=""; YES=0; UNINSTALL=0
value() { [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"; }
kind()  { case "$2" in q4|q8) ;; *) die "$1 takes q4 or q8, not $2" ;; esac; }
while [ $# -gt 0 ]; do
  case "$1" in
    --use)           value "$@"; kind "$@"; USE=$2; shift ;;
    --only)          value "$@"; kind "$@"; USE=$2; KINDS=$2; shift ;;
    --no-weights)    KINDS="" ;;
    --backend)       value "$@"; BACKEND=$2; shift ;;
    --port)          value "$@"; PORT=$2; shift ;;
    --this-computer) HOST=127.0.0.1; HOST_GIVEN=1 ;;
    --no-service)    SERVICE=0 ;;
    --no-packages)   PACKAGES=0 ;;
    --dir)           value "$@"; DIR=$2; shift ;;
    --uninstall)     UNINSTALL=1 ;;
    -y|--yes)        YES=1 ;;
    -h|--help)       usage; exit 0 ;;
    *)               usage >&2; die "unknown option $1" ;;
  esac
  shift
done
case "$BACKEND" in ""|cuda|vulkan|cpu) ;; *) die "--backend takes cuda, vulkan or cpu, not $BACKEND" ;; esac
case "$PORT" in *[!0-9]*) die "--port takes a number" ;; esac
[ "$(uname -s)" = Linux ] || die "this installer is for Linux. On a Mac see README.md."

# Everything is built and owned by a normal user; only packages and the service need root.
if [ "$(id -u)" -eq 0 ]; then
  [ -z "${SUDO_USER:-}" ] || die "run it without sudo, as $SUDO_USER. It asks for the password when it needs it."
  SUDO=""; OWNER=meshkiln
else
  SUDO=sudo; OWNER=$(id -un)
fi

if [ "$UNINSTALL" = 1 ]; then
  [ -e "$UNIT" ] || die "the service is not installed"
  $SUDO systemctl disable --now meshkiln
  $SUDO rm -f "$UNIT"
  $SUDO systemctl daemon-reload
  echo "The service is gone. The program, settings, weights and finished models are where they were."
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

FLAGS=""
case "$BACKEND" in
  cuda)
    FLAGS="-DGGML_CUDA=ON"
    # The engine's own default covers the RTX 30, 40 and 50 series only.
    CAP=$(nvidia-smi --query-gpu=compute_cap --format=csv,noheader 2>/dev/null | head -n 1 | tr -cd '0-9' || true)
    [ -z "$CAP" ] || FLAGS="$FLAGS -DCMAKE_CUDA_ARCHITECTURES=$CAP" ;;
  vulkan) FLAGS="-DGGML_VULKAN=ON" ;;
esac

PM=""
if [ "$PACKAGES" = 1 ]; then
  for p in apt-get dnf pacman zypper; do if have "$p"; then PM=$p; break; fi; done
  [ -n "$PM" ] || die "no known package manager (apt, dnf, pacman, zypper). Install the tools listed in deploy/README.md and add --no-packages."
fi
if [ "$SERVICE" = 1 ] && ! have systemctl; then warn "there is no systemd here, so no service is set up"; SERVICE=0; fi

echo "MeshKiln for Linux"
note "folder    $DIR$([ "$CLONE" = 0 ] || echo ", cloned from $REPO")"
note "graphics  $BACKEND"
note "weights   ${KINDS:-none}$([ -z "$KINDS" ] || echo " (q4 6.5 GB, q8 10 GB; both together 15.5 GB)")"
note "turned on ${USE:-q4, unless you chose another before}"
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
      $SUDO apt-get update
      $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y "$@" ||
        die "a package could not be installed. If it is glslc: Ubuntu has it from 24.04, Debian from 12. On older ones install the Vulkan SDK from vulkan.lunarg.com and add --no-packages." ;;
    dnf)
      set -- gcc gcc-c++ make cmake git curl
      [ "$BACKEND" != vulkan ] || set -- "$@" vulkan-headers vulkan-loader-devel glslc spirv-headers-devel mesa-vulkan-drivers
      $SUDO dnf install -y "$@" ;;
    pacman)
      set -- base-devel cmake git curl
      [ "$BACKEND" != vulkan ] || set -- "$@" vulkan-headers vulkan-icd-loader shaderc spirv-headers
      $SUDO pacman -S --needed --noconfirm "$@" ;;
    zypper)
      set -- gcc gcc-c++ make cmake git curl
      [ "$BACKEND" != vulkan ] || set -- "$@" vulkan-devel shaderc spirv-headers Mesa-vulkan-drivers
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
elif [ "$CLONE" = 1 ]; then
  say "Updating MeshKiln"
  (cd "$DIR" && git pull --ff-only)
fi
cd "$DIR"
if [ -e .git ]; then git submodule update --init --recursive; fi
[ -f external/INIx/Makefile ] && [ -f external/trellis.cpp/CMakeLists.txt ] || die "the submodules are missing. Clone with: git clone --recursive $REPO"

NEED=4; for k in $KINDS; do [ -f "models-$k/.complete" ] || NEED=$((NEED + 9)); done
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

# --- weights ---------------------------------------------------------------------------------
for k in $KINDS; do
  say "Weights: $k"
  mkdir -p "models-$k"
  # These two are the same file in both types.
  for f in birefnet ss_dec; do for o in q4 q8; do
    if [ ! -e "models-$k/$f.gguf" ] && [ -s "models-$o/$f.gguf" ]; then ln "models-$o/$f.gguf" "models-$k/$f.gguf"; fi
  done; done
  sh tools/get-models.sh "$k" "models-$k"
  touch "models-$k/.complete"
done

# --- settings --------------------------------------------------------------------------------
say "Settings"
NEW=1; [ ! -f meshkiln.ini ] || NEW=0
NOW=$(./bin/meshkiln --get engine.models)
if [ -z "$USE" ]; then
  case "$NOW" in models-q4|models-q8|*/models-q4|*/models-q8) note "kept your choice of weights: $NOW" ;; *) USE=q4 ;; esac
fi
set --
[ -z "$USE" ] || set -- "$@" --set "engine.models=models-$USE"
[ -z "$PORT" ] || set -- "$@" --set "server.port=$PORT"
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
  TMP=$(mktemp)
  sed -e "s|@DIR@|$DIR|g" -e "s|@USER@|$OWNER|g" -e "s|@GROUPS@|${GROUPS_LINE# }|g" deploy/meshkiln.service > "$TMP"
  $SUDO install -m 644 "$TMP" "$UNIT"
  rm -f "$TMP"
  $SUDO systemctl daemon-reload
  $SUDO systemctl enable meshkiln
  $SUDO systemctl restart meshkiln
  for i in 1 2 3 4 5 6 7 8 9 10; do
    if curl -fs -o /dev/null "http://127.0.0.1:$PORT/api/info"; then break; fi
    [ "$i" != 10 ] || die "the service does not answer. See: sudo journalctl -u meshkiln -n 50"
    sleep 1
  done
fi

say "Done"
[ "$SERVICE" = 1 ] || note "start it with: cd $DIR && make run"
note "this computer   http://localhost:$PORT/"
if [ "$HOST" != 127.0.0.1 ]; then
  ADDRESS=$(hostname -I 2>/dev/null | awk '{ print $1 }' || true)
  [ -z "$ADDRESS" ] || note "the network     http://$ADDRESS:$PORT/"
  note "If a firewall is on, let port $PORT in from your own network only."
  note "Anyone there can use it and change most settings. A password: Settings, Access."
fi
note "switch weights  ./install_linux.sh --use q8   (or Settings, Engine, Weights folder)"
