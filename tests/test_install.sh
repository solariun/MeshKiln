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
stub nproc 'echo ${FAKE_CORES:-8}'
stub lscpu 'echo "# CORE,SOCKET"; i=0; while [ $i -lt ${FAKE_CORES:-8} ]; do echo "$((i / 2)),0"; i=$((i + 1)); done'
stub git ''
stub df 'echo header; echo "disk 0 0 ${FAKE_FREE:-209715200} 0% /"'   # KB free: the test's own folder may be small
stub cmake ''
stub avahi-publish ''
stub update-initramfs ''
stub update-grub ''
stub ryzenadj ''
stub ss '[ -z "${FAKE_TAKEN:-}" ] || echo "LISTEN 0 128 0.0.0.0:80 0.0.0.0:* users:((\"$FAKE_TAKEN\",pid=1,fd=3))"'
stub ufw '[ "$1" != status ] || [ -z "${FAKE_UFW:-}" ] || { echo "Status: active"; [ "${2:-}" != numbered ] || printf "[ 1] 22/tcp ALLOW IN Anywhere\n[ 2] 8080/tcp ALLOW IN 10.0.0.0/8 # MeshKiln\n[ 3] 224.0.0.251 5353/udp ALLOW IN Anywhere # MeshKiln\n"; }'
# A computer with a built-in AMD chip: GB of memory in all, GB the chip may use.
amd() {
  d=$t/sys/class/drm/card0/device; mkdir -p "$d" "$t/mod" "$t/sys/devices/system/cpu/cpu0/cpufreq"
  echo 0x1002 > "$d/vendor"; echo 536870912 > "$d/mem_info_vram_total"; echo $(($2 * 1073741824)) > "$d/mem_info_gtt_total"
  echo "MemTotal: $(($1 * 1048576)) kB" > "$t/meminfo"; echo "model name : AMD Ryzen AI 9 HX 370 w/ Radeon 890M" > "$t/cpuinfo"
  echo powersave > "$t/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"
}
stub nvidia-smi 'case "$*" in *compute_cap*) echo 8.9 ;; *) [ -n "${FAKE_NVIDIA:-}" ] && echo "GPU 0: stand-in" ;; esac'
stub make 'mkdir -p build/engine; for f in trellis-cli meshkiln-finish; do printf "#!/bin/sh\n" > build/engine/$f; chmod +x build/engine/$f; done'
# curl: headers (with a checksum if FAKE_SUM is set), a small file, or the page's answer. What is published as
# safetensors only is a real one, of one table of four numbers, for bin/meshkiln to write as the engine reads it.
j='{"w":{"dtype":"F32","shape":[2,2],"data_offsets":[0,16]}}'
{ printf "\\$(printf %03o ${#j})\\0\\0\\0\\0\\0\\0\\0%s" "$j"; printf '\0\0\200\077\0\0\0\100\0\0\100\100\0\0\200\100'; } > "$t/tiny.safetensors"
stub curl 'case "$*" in *sSI*) [ -z "${FAKE_SUM:-}" ] || echo "x-linked-etag: \"$FAKE_SUM\"" ;; esac; while [ $# -gt 0 ]; do [ "$1" = -o ] && [ "$2" != /dev/null ] && case "$2" in *_mv.safetensors.part) cp "'"$t"'/tiny.safetensors" "$2" ;; *) echo weights > "$2" ;; esac; shift; done'
fresh() {
  rm -rf "$t/kiln" "$t/calls" "$t/units"; mkdir -p "$t/kiln/src" "$t/kiln/external/INIx" "$t/kiln/external/trellis.cpp" "$t/kiln/external/stable-diffusion.cpp" "$t/kiln/external/manifold" "$t/units"; : > "$t/calls"
  cp "$repo/install_linux.sh" "$t/kiln/"; cp -R "$repo/deploy" "$repo/tools" "$repo/bin" "$t/kiln/"
  : > "$t/kiln/src/Params.cpp"; : > "$t/kiln/external/INIx/Makefile"; : > "$t/kiln/external/trellis.cpp/CMakeLists.txt"; : > "$t/kiln/external/stable-diffusion.cpp/CMakeLists.txt"; : > "$t/kiln/external/manifold/CMakeLists.txt"
}
run() { (cd "$t" && PATH="$t/s:$PATH" MESHKILN_UNIT_DIR="$t/units" MESHKILN_DRI="$t/dri" MESHKILN_LIB_DIR="$t/lib" MESHKILN_MODPROBE_DIR="$t/mod" MESHKILN_SYS="$t/sys" MESHKILN_CPUINFO="$t/cpuinfo" MESHKILN_MEMINFO="$t/meminfo" MESHKILN_CMDLINE="$t/cmdline" MESHKILN_GRUB="$t/grub" bash "$t/kiln/install_linux.sh" "$@" > "$t/out" 2>&1 < /dev/null); rc=$?; }
get() { (cd "$t/kiln" && ./bin/meshkiln --get "$1"); }
calls() { grep -q -- "$1" "$t/calls"; }

fresh; run; ok "asks first, and changes nothing without an answer" '[ "$rc" -ne 0 ] && [ ! -e "$t/kiln/meshkiln.ini" ] && ! calls apt-get'
: > "$t/dri/renderD128"
run --yes; ok "installs" '[ "$rc" -eq 0 ]'
ok "f16 is turned on" '[ "$(get engine.models)" = models-f16 ]'
ok "f16 starts with the usual 12 steps" '[ "$(get shape.steps)" = 12 ]'
ok "the threads of all cores but one" '[ "$(get engine.threads)" = 6 ]'
ok "all three types are complete" '[ "$(ls "$t/kiln/models-f16"/*.gguf | wc -l)" -eq 24 ] && [ "$(ls "$t/kiln/models-q4"/*.gguf | wc -l)" -eq 24 ] && [ "$(ls "$t/kiln/models-q8"/*.gguf | wc -l)" -eq 24 ]'
ok "the other AI models, for every Detail, from their own places and stored once" 'calls "direct3d-v3-gguf/resolve/main/d3dv3_1536.gguf" && calls "vegax87/Pixal3D/resolve/main/pixal3d_naf.gguf" && calls "trellis2-gguf/resolve/main/shape_enc.gguf" && [ "$(ls "$t/kiln/models-extra"/*.gguf | wc -l)" -eq 14 ] && [ "$t/kiln/models-extra/d3dv3_512.gguf" -ef "$t/kiln/models-q4/d3dv3_512.gguf" ] && [ "$(grep -c "curl -fL.*d3dv3_512" "$t/calls")" -eq 1 ]'
ok "Look-alike from several pictures: its makers' files, written as the engine reads them by MeshKiln itself, and not kept" 'calls "TencentARC/Pixal3D/resolve/main/ckpts/ss_flow_img_dit_1_3B_64_bf16_mv.safetensors" && calls "ckpts/slat_flow_imgshape2tex_dit_1_3B_1024_bf16_mv.json" && [ "$(head -c 4 "$t/kiln/models-extra/pixal3d_mv_ss_flow.gguf")" = GGUF ] && [ "$(tail -c 32 "$t/kiln/models-extra/pixal3d_mv_tex_flow_1024.gguf" | od -An -tx1 | tr -d " \n" | cut -c1-16)" = 003c004000420044 ] && [ "$t/kiln/models-extra/pixal3d_mv_shape_flow_512.gguf" -ef "$t/kiln/models-f16/pixal3d_mv_shape_flow_512.gguf" ] && [ -z "$(ls "$t/kiln/models-extra" | grep -v "gguf")" ]'
ok "every picture model, and the program that draws, for this card" '[ "$(ls "$t/kiln/models-image" | wc -l)" -eq 10 ] && calls "Qwen-Image-2.1-Turbo-GGUF" && calls "leejet/Qwen-Image-2.1-GGUF/resolve/main/qwen_image_2.1-Q8_0.gguf" && calls "flux-3-image-klein-GGUF" && calls "make UPDATE=0 painter .*PAINTER_FLAGS=-DSD_VULKAN=ON" && [ "$(get draw.model)" = turbo ]'
ok "the program that cuts, and the one that keeps the picture model" 'calls "make UPDATE=0 splitter"'
ok "the shared files are stored once" '[ "$t/kiln/models-q4/birefnet.gguf" -ef "$t/kiln/models-q8/birefnet.gguf" ] && [ "$t/kiln/models-q4/ss_dec.gguf" -ef "$t/kiln/models-f16/ss_dec.gguf" ] && ! [ "$t/kiln/models-q4/ss_flow.gguf" -ef "$t/kiln/models-q8/ss_flow.gguf" ]'
ok "each type comes from its own place" 'calls "main/q4/ss_flow.gguf" && calls "main/q8/ss_flow.gguf" && calls "main/ss_flow.gguf"'
ok "Vulkan for a card without CUDA" 'calls "GGML_VULKAN=ON" && calls "libvulkan-dev glslc spirv-headers"'
ok "open to the network" '[ "$(get server.host)" = 0.0.0.0 ] && [ "$(get server.port)" = 8080 ]'
u=$t/units/meshkiln.service
ok "the service is filled in" '[ -f "$u" ] && ! grep -v "^#" "$u" | grep -q @ && grep -qx "ReadWritePaths=$t/kiln" "$u" && grep -qx "User=tester" "$u" && grep -qx "SupplementaryGroups=render" "$u"'
ok "the service is started" 'calls "systemctl enable meshkiln" && calls "systemctl restart meshkiln"'

(cd "$t/kiln" && ./bin/meshkiln --set engine.models=models-q8 --set server.host=127.0.0.1 --set server.port=8123)
: > "$t/calls"; run --yes; ok "a second run keeps later choices" '[ "$rc" -eq 0 ] && [ "$(get engine.models)" = models-q8 ] && [ "$(get server.host)" = 127.0.0.1 ] && [ "$(get server.port)" = 8123 ]'
ok "and downloads nothing again" '! calls "gguf" && ! calls safetensors'
rm -r "$t/kiln/models-f16" "$t/kiln/models-q8/dinov3.gguf"; : > "$t/kiln/models-q4/tex_dec.gguf"; : > "$t/calls"; run --yes
ok "files that are missing or empty come on any run, and only those" '[ "$rc" -eq 0 ] && [ "$(ls "$t/kiln/models-f16"/*.gguf | wc -l)" -eq 24 ] && [ -s "$t/kiln/models-q8/dinov3.gguf" ] && [ -s "$t/kiln/models-q4/tex_dec.gguf" ] && [ "$(grep -c "curl -fL" "$t/calls")" -eq 10 ] && [ "$(get engine.models)" = models-q8 ]'
run --yes --use q16 --no-service; ok "q16 means f16" '[ "$rc" -eq 0 ] && [ "$(get engine.models)" = models-f16 ]'
run --yes --use q4 --port 8090; ok "--use and --port win" '[ "$(get engine.models)" = models-q4 ] && [ "$(get server.port)" = 8090 ]'
run --uninstall; ok "--uninstall removes only the service" '[ "$rc" -eq 0 ] && [ ! -e "$u" ] && [ -e "$t/kiln/meshkiln.ini" ] && [ -e "$t/kiln/models-q4/ss_flow.gguf" ]'
run --uninstall; ok "a second --uninstall finds nothing to do, and says so" '[ "$rc" -eq 0 ] && grep -q "was not installed" "$t/out" && [ -e "$t/kiln/models-q4/ss_flow.gguf" ]'
run --yes --no-weights; mkdir -p "$t/kiln/converted" "$t/kiln/work/pictures"; echo solid > "$t/kiln/converted/mine.stl"; echo png > "$t/kiln/work/pictures/mine.png"
run --uninstall-all; ok "--uninstall-all asks first, and changes nothing without an answer" '[ "$rc" -ne 0 ] && [ -e "$u" ] && [ -e "$t/kiln/models-q4/ss_flow.gguf" ] && grep -q "models-extra" "$t/out"'
: > "$t/calls"; FAKE_UFW=1; export FAKE_UFW; run --uninstall-all --yes; unset FAKE_UFW
ok "--uninstall-all removes the service and deletes the downloaded AI models" '[ "$rc" -eq 0 ] && [ ! -e "$u" ] && [ -z "$(ls -d "$t/kiln"/models-* 2>/dev/null)" ]'
ok "and keeps the settings, the finished models, the pictures and the program" '[ -e "$t/kiln/meshkiln.ini" ] && [ -e "$t/kiln/converted/mine.stl" ] && [ -e "$t/kiln/work/pictures/mine.png" ] && [ -x "$t/kiln/bin/meshkiln" ]'
ok "what the firewall let in for MeshKiln is taken back, the last first, and nothing else" 'grep -n "ufw --force delete" "$t/calls" | tr "\n" " " | grep -q "delete 3 .*delete 2 " && ! calls "ufw --force delete 1"'
run --uninstall-all --yes; ok "a second --uninstall-all is harmless" '[ "$rc" -eq 0 ] && grep -q "no AI models to delete" "$t/out" && [ -e "$t/kiln/converted/mine.stl" ]'
run --uninstall-all --yes --dir "$t/nowhere"; ok "--uninstall-all still means this copy, whatever --dir says" '[ "$rc" -eq 0 ]'

fresh; rm "$t/dri/renderD128"; run --yes --no-weights --no-service --this-computer
ok "no card: processor, said plainly" '[ "$rc" -eq 0 ] && [ "$(get engine.gpu)" = -1 ] && [ "$(get engine.require_gpu)" = off ] && grep -q "can take hours" "$t/out"'
ok "--no-weights, --no-service, --this-computer" '[ "$(get engine.models)" = models-f16 ] && [ "$(get server.host)" = 127.0.0.1 ] && [ ! -e "$t/units/meshkiln.service" ] && ! calls gguf'
FAKE_NVIDIA=1; export FAKE_NVIDIA
run --yes --no-weights --no-service; ok "NVIDIA without the toolkit: Vulkan, and the card is used again" 'calls "GGML_VULKAN=ON" && [ "$(get engine.gpu)" = 0 ] && [ "$(get engine.require_gpu)" = on ]'
stub nvcc ''; run --yes --only q8 --no-service; ok "NVIDIA with the toolkit: CUDA for this very card, only q8" 'calls "GGML_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=89" && [ "$(get engine.models)" = models-q8 ] && ! calls "main/q4/" && ! calls d3dv3'
unset FAKE_NVIDIA; rm "$t/s/nvcc"; : > "$t/dri/renderD128"
fresh; mkdir -p "$t/mod"; amd 64 58; run --yes --no-weights
ok "a chip that may use enough already is left alone; four at once, and the picture model stays beside them" '[ "$rc" -eq 0 ] && [ ! -e "$t/mod/meshkiln-gpu.conf" ] && ! calls update-initramfs && [ "$(get queue.concurrent)" = 4 ] && [ "$(get draw.beside)" = on ]'
fresh; amd 48 23; run --yes --no-weights
ok "all memory but 5 GB for the graphics chip, after a restart" 'grep -qx "options ttm pages_limit=11272192" "$t/mod/meshkiln-gpu.conf" && calls update-initramfs && grep -q "RESTART THIS COMPUTER" "$t/out" && [ "$(get queue.concurrent)" = 4 ] && [ "$(get draw.beside)" = on ]'
ok "mesh.local is announced" 'grep -q "name.sh mesh\$" "$t/units/meshkiln-name.service" && calls "enable avahi-daemon meshkiln-name" && calls avahi-utils && grep -q "http://mesh.local:8080/" "$t/out"'
ok "full speed, by a copy that is not in the service user's folder" 'cmp -s "$t/lib/power.sh" "$repo/deploy/power.sh" && grep -qx "ExecStart=/bin/sh $t/lib/power.sh $t/s/ryzenadj" "$t/units/meshkiln-power.service" && calls "enable --now meshkiln-power.timer"'
(PATH="$t/s:$PATH" MESHKILN_SYS="$t/sys" MESHKILN_CPUINFO="$t/cpuinfo" sh "$repo/deploy/power.sh" "$t/s/ryzenadj")
ok "54 W and the performance setting" 'calls "ryzenadj --stapm-limit=54000" && [ "$(cat "$t/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor")" = performance ]'
echo "model name : another" > "$t/cpuinfo"; : > "$t/calls"; (PATH="$t/s:$PATH" MESHKILN_SYS="$t/sys" MESHKILN_CPUINFO="$t/cpuinfo" sh "$repo/deploy/power.sh" "$t/s/ryzenadj")
ok "no power limit is set on another processor" '! calls ryzenadj'
run --yes --no-weights --no-name --no-power --together 2; ok "--no-name, --no-power, --together" '[ ! -e "$t/units/meshkiln-name.service" ] && [ ! -e "$t/units/meshkiln-power.timer" ] && [ "$(get queue.concurrent)" = 2 ]'
run --uninstall; ok "--uninstall takes the GPU setting along" '[ "$rc" -eq 0 ] && [ ! -e "$t/mod/meshkiln-gpu.conf" ] && [ -z "$(ls "$t/units")" ]'
fresh; amd 48 23; echo "ro ttm.pages_limit=6029312" > "$t/cmdline"; run --yes --no-weights; rm "$t/cmdline"
ok "a limit in the kernel's start line is kept, and said" '[ "$rc" -eq 0 ] && [ ! -e "$t/mod/meshkiln-gpu.conf" ] && grep -q "23 GB of memory, set in the kernel" "$t/out"'
fresh; amd 64 58; run --yes --no-extras --no-service; ok "standard precision by itself, on a large chip too" '[ "$rc" -eq 0 ] && ! calls "turbo-F16" && [ "$(ls "$t/kiln/models-image" | wc -l)" -eq 10 ] && [ "$(get draw.precision)" = standard ] && [ "$(get draw.beside)" = on ]'
fresh; amd 64 58; run --yes --no-extras --no-service --full-pictures; ok "--full-pictures gets the picture models at full precision and turns that on" '[ "$rc" -eq 0 ] && calls "unsloth/Qwen-Image-2.1-GGUF/resolve/main/qwen-image-2.1-F16.gguf" && calls "Qwen-Image-2.1-Turbo-GGUF/resolve/main/qwen-image-2.1-turbo-F16.gguf" && calls "Qwen3VL-8B-Instruct-Q8_0.gguf" && [ "$(ls "$t/kiln/models-image" | wc -l)" -eq 13 ] && [ "$(get draw.precision)" = full ] && [ "$(get draw.beside)" = on ]'
run --yes --no-extras --no-service; ok "a later run without it keeps full precision" '[ "$(get draw.precision)" = full ]'
(cd "$t/kiln" && ./bin/meshkiln --set draw.precision=standard); run --yes --no-extras --no-service; ok "a later choice of precision stays" '[ "$(get draw.precision)" = standard ]'
fresh; amd 64 58; run --yes --no-extras --no-service --standard-pictures; ok "--standard-pictures leaves them out" '[ "$rc" -eq 0 ] && ! calls "turbo-F16" && [ "$(ls "$t/kiln/models-image" | wc -l)" -eq 10 ] && [ "$(get draw.precision)" = standard ]'
fresh; amd 48 23; run --yes --no-extras --no-service --full-pictures; ok "--full-pictures gets them on a smaller chip too" 'calls "turbo-F16" && [ "$(get draw.precision)" = full ] && [ "$(get draw.beside)" = off ]'
fresh; amd 48 23; run --yes --no-weights --gpu-memory 30; ok "--gpu-memory wins" 'grep -qx "options ttm pages_limit=7864320" "$t/mod/meshkiln-gpu.conf"'
fresh; rm "$t/mod/meshkiln-gpu.conf"; amd 16 7; run --yes --no-weights; ok "16 GB: 11 for the graphics chip, one at a time, and the picture model makes room" 'grep -qx "options ttm pages_limit=2883584" "$t/mod/meshkiln-gpu.conf" && [ "$(get queue.concurrent)" = 1 ] && [ "$(get draw.beside)" = off ]'
fresh; rm "$t/mod/meshkiln-gpu.conf"; amd 30 15; run --yes --no-weights; ok "32 GB: 25 for the graphics chip, and the picture model stays beside the 3D models that fit" 'grep -qx "options ttm pages_limit=6553600" "$t/mod/meshkiln-gpu.conf" && [ "$(get queue.concurrent)" = 4 ] && [ "$(get draw.beside)" = on ] && [ "$(get draw.precision)" = standard ]'
fresh; rm "$t/mod/meshkiln-gpu.conf"; amd 30 15; run --yes --no-weights --gpu-memory 27; ok "32 GB with --gpu-memory 27" 'grep -qx "options ttm pages_limit=7077888" "$t/mod/meshkiln-gpu.conf" && [ "$(get draw.beside)" = on ]'
rm "$t/mod/meshkiln-gpu.conf"; fresh; amd 16 7; FAKE_CORES=1; export FAKE_CORES; run --yes --no-weights --gpu-memory 14; unset FAKE_CORES; ok "never fewer than one thread" '[ "$(get engine.threads)" = 1 ]'
 ok "too little memory: left alone, and said" '[ "$rc" -eq 0 ] && [ ! -e "$t/mod/meshkiln-gpu.conf" ] && grep -q "too little to give" "$t/out" && [ "$(get queue.concurrent)" = 1 ]'

# A large share from the BIOS: 16 GB for the chip, 15 GB left for Linux.
bios() { amd 15 "$1"; echo 17179869184 > "$t/sys/class/drm/card0/device/mem_info_vram_total"; echo "model name : AMD Ryzen 9 6900HX with Radeon Graphics" > "$t/cpuinfo"; }
fresh; rm -f "$t/mod/meshkiln-gpu.conf"; bios 7; run --yes --no-weights
ok "a share from the BIOS counts: 16 and 10 borrowed, two at once" 'grep -qx "options ttm pages_limit=2621440" "$t/mod/meshkiln-gpu.conf" && grep -q "may use 26 GB of memory instead of 23" "$t/out" && [ "$(get queue.concurrent)" = 2 ]'
fresh; rm "$t/mod/meshkiln-gpu.conf"; bios 7; echo "model name : AMD Ryzen 9 7950X" > "$t/cpuinfo"; run --yes --no-weights
ok "a card with its own memory borrows nothing" '[ "$rc" -eq 0 ] && [ ! -e "$t/mod/meshkiln-gpu.conf" ]'
fresh; bios 9; run --memory
ok "--memory shows, and changes nothing" '[ "$rc" -eq 0 ] && grep -q "now       25 GB: 16 set aside" "$t/out" && grep -q "the most  28 GB" "$t/out" && [ ! -e "$t/mod/meshkiln-gpu.conf" ] && ! calls sudo && [ ! -e "$t/kiln/meshkiln.ini" ]'
run --memory 27; ok "--memory asks first" '[ "$rc" -ne 0 ] && [ ! -e "$t/mod/meshkiln-gpu.conf" ]'
echo 'GRUB_CMDLINE_LINUX_DEFAULT="quiet ttm.pages_limit=2359296 splash"' > "$t/grub"; echo "ro quiet ttm.pages_limit=2359296 splash" > "$t/cmdline"
run --yes --memory 27; ok "--memory sets only the memory, out of GRUB's settings, with a copy" '[ "$rc" -eq 0 ] && grep -qx "options ttm pages_limit=2883584" "$t/mod/meshkiln-gpu.conf" && grep -qx "GRUB_CMDLINE_LINUX_DEFAULT=\"quiet splash\"" "$t/grub" && grep -q pages_limit "$t/grub.before-meshkiln" && calls update-grub && calls update-initramfs && grep -q "RESTART THIS" "$t/out" && ! calls make && [ ! -e "$t/kiln/meshkiln.ini" ]'
run --memory; ok "what waits for a restart is said" 'grep -q "next      27 GB, after a restart" "$t/out"'
run --yes --memory 20; ok "less than it has, before the restart" '[ "$rc" -eq 0 ] && grep -qx "options ttm pages_limit=1048576" "$t/mod/meshkiln-gpu.conf"'
run --yes --memory 25; ok "back to what it has: no restart" 'grep -qx "options ttm pages_limit=2359296" "$t/mod/meshkiln-gpu.conf" && ! grep -q "RESTART THIS" "$t/out"'
run --yes --memory auto; ok "--memory auto" 'grep -qx "options ttm pages_limit=2621440" "$t/mod/meshkiln-gpu.conf"'
run --yes --memory 20; run --yes --no-weights; ok "a number tried stays on later runs" 'grep -qx "options ttm pages_limit=1048576" "$t/mod/meshkiln-gpu.conf" && grep -q "gets its 20 GB" "$t/out"'
run --yes --memory 29; ok "too much is refused" '[ "$rc" -ne 0 ] && grep -q "the most is 28" "$t/out" && grep -q "=1048576" "$t/mod/meshkiln-gpu.conf"'
run --yes --memory 12; ok "less than the BIOS set aside is refused" '[ "$rc" -ne 0 ] && grep -q "BIOS already sets 16" "$t/out"'
run --yes --memory x; ok "--memory takes a number" '[ "$rc" -ne 0 ] && grep -q "or auto" "$t/out"'
rm "$t/mod/meshkiln-gpu.conf" "$t/grub"; run --yes --memory 27; ok "a limit from another start menu is left, and named" '[ "$rc" -ne 0 ] && grep -q "change it there" "$t/out" && [ ! -e "$t/mod/meshkiln-gpu.conf" ]'
rm "$t/cmdline"

fresh; run --yes --no-extras --no-service; ok "--no-extras" '[ "$rc" -eq 0 ] && ! calls d3dv3 && [ ! -e "$t/kiln/models-extra" ] && calls "main/q8/ss_flow.gguf"'
mv "$t/s/curl" "$t/s/curl.whole"; stub curl 'case "$*" in *sSI*) ;; *) [ -e "'"$t"'/broke" ] && exec "'"$t"'/s/curl.whole" "$@"; : > "'"$t"'/broke"; exit 56 ;; esac'
(PATH="$t/s:$PATH" PAUSE=0 sh "$repo/tools/get-models.sh" q4 "$t/again" ss_dec > "$t/out" 2>&1); mv "$t/s/curl.whole" "$t/s/curl"
ok "a broken download goes on by itself" '[ -s "$t/again/ss_dec.gguf" ] && grep -q "the connection broke; going on (try 2)" "$t/out"'
fresh; mkdir "$t/kiln/.git"; run --yes --only q4 --no-service; (cd "$t/kiln" && ./bin/meshkiln --set shape.steps=20 --set engine.threads=2)
FAKE_SUM=$(sha256sum "$t/kiln/models-q4/ss_flow.gguf" 2>/dev/null || shasum -a 256 "$t/kiln/models-q4/ss_flow.gguf"); FAKE_SUM=${FAKE_SUM%% *}; export FAKE_SUM
echo old > "$t/kiln/models-q4/ss_flow.gguf"; : > "$t/calls"; run --yes --update --only q4 --no-service
ok "--update gets the code, once" '[ "$rc" -eq 0 ] && [ "$(grep -c "^git pull --ff-only" "$t/calls")" -eq 1 ]'
ok "--update renews only the weights that changed; --only is kept to" '[ "$(cat "$t/kiln/models-q4/ss_flow.gguf")" = weights ] && [ "$(grep -c "curl -fL" "$t/calls")" -eq 1 ] && [ ! -e "$t/kiln/models-q8" ]'
ok "--update keeps the settings" '[ "$(get shape.steps)" = 20 ] && [ "$(get engine.threads)" = 2 ]'
(cd "$t/kiln" && ./bin/meshkiln --set engine.threads=0); run --yes --only q4 --no-service
ok "threads nobody has set are worked out on any run" '[ "$(get engine.threads)" = 6 ] && [ "$(get shape.steps)" = 20 ]'
unset FAKE_SUM; run --yes --force --no-service --no-weights
ok "--force goes back to the defaults and keeps a copy" '[ "$rc" -eq 0 ] && [ "$(get engine.threads)" = 6 ] && [ "$(get shape.steps)" != 20 ] && [ "$(get engine.models)" = models-f16 ] && grep -q "steps *= *20" "$t"/kiln/meshkiln.ini.2*'
fresh; run --yes --no-weights --port 80; u=$t/units/meshkiln.service
ok "port 80: that one right, no root, and an address without a number" '[ "$rc" -eq 0 ] && grep -qx "AmbientCapabilities=CAP_NET_BIND_SERVICE" "$u" && grep -qx "CapabilityBoundingSet=CAP_NET_BIND_SERVICE" "$u" && grep -qx "User=tester" "$u" && grep -q "http://mesh.local/$" "$t/out" && ! calls "ufw allow"'
FAKE_UFW=1; export FAKE_UFW; run --yes --no-weights --port 8080; unset FAKE_UFW
ok "another port: the right is gone; a firewall lets only the local network in" '! grep -q "^Ambient\|^Capab" "$u" && calls "ufw allow from 192.168.0.0/16 to any port 8080" && ! calls "ufw allow 8080"'
FAKE_TAKEN=other; export FAKE_TAKEN; : > "$t/calls"; run --yes --no-weights --port 80; unset FAKE_TAKEN
ok "a port in use is named, and nothing is started" '[ "$rc" -ne 0 ] && grep -q "port 80 is used by other" "$t/out" && ! calls "restart meshkiln"'
stub avahi-publish 'echo "$@" >> "$T/published"; exec sleep 30'; stub ip 'case "$*" in *"-6"*) echo "2: en0 inet6 fe80::1:2/64 scope link" ;; *) echo "1.1.1.1 via 10.0.0.1 dev en0 src 10.0.0.9 uid 1" ;; esac'
(T=$t PATH="$t/s:$PATH" sh "$repo/deploy/name.sh" kiln > /dev/null 2>&1 & p=$!; sleep 2; kill $p; wait $p 2>/dev/null)
ok "both kinds of address are announced, so no Mac has to wait" 'grep -q "kiln.local 10.0.0.9$" "$t/published" && grep -q "kiln.local fe80::1:2$" "$t/published"'
fresh; run --yes --no-pictures --no-service; ok "--no-pictures" '[ "$rc" -eq 0 ] && ! calls painter && [ ! -e "$t/kiln/models-image" ] && calls d3dv3'
fresh; FAKE_FREE=41943040; export FAKE_FREE; run --yes --no-service; ok "40 GB are too little for everything, and it says so before a download" '[ "$rc" -ne 0 ] && grep -q "GB of free disk are needed" "$t/out" && ! calls gguf'
run --yes --no-extras --no-pictures --no-service; unset FAKE_FREE; ok "but enough without the other models and pictures" '[ "$rc" -eq 0 ]'
run --yes --name "a b"; ok "a wrong name is refused" '[ "$rc" -ne 0 ]'
run --yes --use q5; ok "a wrong type is refused" '[ "$rc" -ne 0 ]'
run --yes --use; ok "a missing value is refused" '[ "$rc" -ne 0 ]'
printf 'install          %d checks, %d failed\n' "$n" "$bad"
[ "$bad" -eq 0 ]
