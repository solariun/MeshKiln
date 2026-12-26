#!/bin/sh
# Stands in for trellis-cli, meshkiln-finish and sd-cli (which draws) in tests: same output lines, a cube at once.
# MESHKILN_FAKE_SLEEP slows it down; a picture side named by --view is echoed to the log.
echo "args: $*"
dir=$(dirname "$0")
s=${MESHKILN_FAKE_SLEEP:-0}
case "$1" in
  --image)
    while [ $# -gt 0 ]; do [ "$1" = --output ] && out=$2; [ "$1" = --seed ] && seed=$2; [ "$1" = --steps ] && steps=$2; [ "$1" = --model ] && model=$2; shift; done
    [ "$seed" = 13 ] && { echo "[trellis] failed: out of memory on MTL0" >&2; exit 1; }
    [ "$seed" = 14 ] && kill -SEGV $$
    if [ "${model:-}" = direct3d ]; then   # writes no PLY
      echo "[d3d 1/4] preprocess"; echo "[d3d 2/4] generate Stage-1"; echo "      [flow] [####] 12/12  1.0s"; echo "[d3d 3/4] cascade"
      i=1; while [ $i -le 10 ]; do echo "      [d3d 512] step  $i/10  t=0.5  1.0s"; sleep "$s"; i=$((i+1)); done
      echo "[d3d 4/4] write clay mesh"; cp "$MESHKILN_FAKE_GLB" "$out"; exit 0
    fi
    echo "[1/6] preprocess"; echo "[2/6] DINOv3 conditioning"; echo "[3/6] sparse-structure flow + decode"
    i=0; while [ $i -le 12 ]; do echo "      [flow] [####] $i/12  1.0s"; sleep "$s"; i=$((i+1)); done
    echo "[4/7] shape SLAT flow (512)"; echo "[5/7] FlexiDualGrid"; echo "[7/7] write"
    echo x > "${out%.glb}.ply"; cp "$MESHKILN_FAKE_GLB" "$out"
    if [ -n "$MESHKILN_FAKE_TEX" ]; then cp "$MESHKILN_FAKE_TEX" "${out%.glb}_base.png"; fi ;;
  --diffusion-model)
    while [ $# -gt 0 ]; do [ "$1" = -o ] && out=$2; [ "$1" = -p ] && prompt=$2; [ "$1" = --steps ] && steps=$2; shift; done
    echo "  |####| 5/10 - 2.00GB/s"
    [ "${prompt:-}" = "break it" ] && { echo "[ERROR] out of memory"; exit 1; }
    echo "[INFO ] sampling started: method=euler, steps=$steps"
    echo "  |####| 5/10 - 2.00GB/s"
    i=1; while [ $i -le "$steps" ]; do echo "  |===>  | $i/$steps - 1.00s/it"; sleep "$s"; i=$((i+1)); done
    cp "$MESHKILN_FAKE_PNG" "$out" ;;
  *) echo "[finish 1/4]"; cp "$MESHKILN_FAKE_GLB" "$2" ;;
esac
