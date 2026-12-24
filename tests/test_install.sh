#!/bin/sh
# Runs install_linux.sh against stand-ins for the system: no packages, no compiling, no downloads,
# no real service. bin/meshkiln is the real one. Usage: tests/test_install.sh (after make)
# SPDX-License-Identifier: MIT
set -u
repo=$(cd "$(dirname "$0")/.." && pwd); t=$(mktemp -d); t=$(cd "$t" && pwd -P); trap 'rm -rf "$t"' EXIT
n=0; bad=0
ok() { n=$((n+1)); if ! eval "$2"; then bad=$((bad+1)); echo "  FAIL: $1"; tail -n 5 "$t/out" | sed 's/^/        /'; fi; }

mkdir -p "$t/s" "$t/units" "$t/dri"
stub() { printf '#!/bin/sh\necho "%s $*" >> "%s/calls"\n%s\n' "$1" "$t" "$2" > "$t/s/$1"; chmod +x "$t/s/$1"; }
stub uname 'echo Linux'
stub sudo 'exec "$@"'
stub id '[ "${1:-}" = -u ] && echo 1000 || echo tester'
stub env 'while :; do case "$1" in *=*) shift ;; *) break ;; esac; done; exec "$@"'
stub apt-get ''
stub systemctl ''
stub getent '[ "$2" = render ]'
stub nproc 'echo 4'
stub git ''
stub cmake ''
stub nvidia-smi 'case "$*" in *compute_cap*) echo 8.9 ;; *) [ -n "${FAKE_NVIDIA:-}" ] && echo "GPU 0: stand-in" ;; esac'
stub make 'mkdir -p build/engine; for f in trellis-cli meshkiln-finish; do printf "#!/bin/sh\n" > build/engine/$f; chmod +x build/engine/$f; done'
# curl: headers without a checksum, a small file, or the page's answer.
stub curl 'while [ $# -gt 0 ]; do [ "$1" = -o ] && [ "$2" != /dev/null ] && echo weights > "$2"; shift; done'
fresh() {
  rm -rf "$t/kiln" "$t/calls" "$t/units"; mkdir -p "$t/kiln/src" "$t/kiln/external/INIx" "$t/kiln/external/trellis.cpp" "$t/units"; : > "$t/calls"
  cp "$repo/install_linux.sh" "$t/kiln/"; cp -R "$repo/deploy" "$repo/tools" "$repo/bin" "$t/kiln/"
  : > "$t/kiln/src/Params.cpp"; : > "$t/kiln/external/INIx/Makefile"; : > "$t/kiln/external/trellis.cpp/CMakeLists.txt"
}
run() { (cd "$t" && PATH="$t/s:$PATH" MESHKILN_UNIT_DIR="$t/units" MESHKILN_DRI="$t/dri" bash "$t/kiln/install_linux.sh" "$@" > "$t/out" 2>&1 < /dev/null); rc=$?; }
get() { (cd "$t/kiln" && ./bin/meshkiln --get "$1"); }
calls() { grep -q -- "$1" "$t/calls"; }

fresh; run; ok "asks first, and changes nothing without an answer" '[ "$rc" -ne 0 ] && [ ! -e "$t/kiln/meshkiln.ini" ] && ! calls apt-get'
: > "$t/dri/renderD128"
run --yes; ok "installs" '[ "$rc" -eq 0 ]'
ok "q4 is turned on" '[ "$(get engine.models)" = models-q4 ]'
ok "both types are complete" '[ "$(ls "$t/kiln/models-q4"/*.gguf | wc -l)" -eq 10 ] && [ "$(ls "$t/kiln/models-q8"/*.gguf | wc -l)" -eq 10 ]'
ok "the shared files are stored once" '[ "$t/kiln/models-q4/birefnet.gguf" -ef "$t/kiln/models-q8/birefnet.gguf" ] && ! [ "$t/kiln/models-q4/ss_flow.gguf" -ef "$t/kiln/models-q8/ss_flow.gguf" ]'
ok "each type comes from its own place" 'calls "main/q4/ss_flow.gguf" && calls "main/q8/ss_flow.gguf"'
ok "Vulkan for a card without CUDA" 'calls "GGML_VULKAN=ON" && calls "libvulkan-dev glslc spirv-headers"'
ok "open to the network" '[ "$(get server.host)" = 0.0.0.0 ] && [ "$(get server.port)" = 8080 ]'
u=$t/units/meshkiln.service
ok "the service is filled in" '[ -f "$u" ] && ! grep -v "^#" "$u" | grep -q @ && grep -qx "ReadWritePaths=$t/kiln" "$u" && grep -qx "User=tester" "$u" && grep -qx "SupplementaryGroups=render" "$u"'
ok "the service is started" 'calls "systemctl enable meshkiln" && calls "systemctl restart meshkiln"'

(cd "$t/kiln" && ./bin/meshkiln --set engine.models=models-q8 --set server.host=127.0.0.1 --set server.port=8123)
: > "$t/calls"; run --yes; ok "a second run keeps later choices" '[ "$rc" -eq 0 ] && [ "$(get engine.models)" = models-q8 ] && [ "$(get server.host)" = 127.0.0.1 ] && [ "$(get server.port)" = 8123 ]'
ok "and downloads nothing again" '! calls "gguf"'
run --yes --use q4 --port 8090; ok "--use and --port win" '[ "$(get engine.models)" = models-q4 ] && [ "$(get server.port)" = 8090 ]'
run --uninstall; ok "--uninstall removes only the service" '[ "$rc" -eq 0 ] && [ ! -e "$u" ] && [ -e "$t/kiln/meshkiln.ini" ] && [ -e "$t/kiln/models-q4/ss_flow.gguf" ]'

fresh; rm "$t/dri/renderD128"; run --yes --no-weights --no-service --this-computer
ok "no card: processor, said plainly" '[ "$rc" -eq 0 ] && [ "$(get engine.gpu)" = -1 ] && [ "$(get engine.require_gpu)" = off ] && grep -q "can take hours" "$t/out"'
ok "--no-weights, --no-service, --this-computer" '[ "$(get engine.models)" = models-q4 ] && [ "$(get server.host)" = 127.0.0.1 ] && [ ! -e "$t/units/meshkiln.service" ] && ! calls gguf'
FAKE_NVIDIA=1; export FAKE_NVIDIA
run --yes --no-weights --no-service; ok "NVIDIA without the toolkit: Vulkan, and the card is used again" 'calls "GGML_VULKAN=ON" && [ "$(get engine.gpu)" = 0 ] && [ "$(get engine.require_gpu)" = on ]'
stub nvcc ''; run --yes --only q8 --no-service; ok "NVIDIA with the toolkit: CUDA for this very card, only q8" 'calls "GGML_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=89" && [ "$(get engine.models)" = models-q8 ] && ! calls "main/q4/"'
run --yes --use q5; ok "a wrong type is refused" '[ "$rc" -ne 0 ]'
run --yes --use; ok "a missing value is refused" '[ "$rc" -ne 0 ]'
printf 'install          %d checks, %d failed\n' "$n" "$bad"
[ "$bad" -eq 0 ]
